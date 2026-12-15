#include "db.h"
#include <sqlite3.h>
#include <stdexcept>
#include <fstream>
#include <sstream>
#include <iostream>
#include <unordered_map>
#include <unordered_set>
#include <cstdint>
#include <ctime>

namespace {

// ---------------------------------------------------------------- sqlite helpers

// Runs SQL that returns no rows (BEGIN, COMMIT, ROLLBACK...). True on success.
bool exec_sql(sqlite3* db, const char* sql) {
    return sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

// Same, but on failure hands back sqlite's own error text in `err`.
bool exec_sql(sqlite3* db, const char* sql, std::string& err) {
    char* err_msg = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &err_msg) == SQLITE_OK) return true;
    err = err_msg ? err_msg : "unknown error";
    sqlite3_free(err_msg);
    return false;
}

// Returns nullptr if preparing fails (the reason is still in sqlite3_errmsg).
sqlite3_stmt* prepare(sqlite3* db, const char* sql) {
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK) return nullptr;
    return stmt;
}

// Prepares or throws "<name> prepare failed: <why>". in_txn = roll back first.
sqlite3_stmt* prepare_or_throw(sqlite3* db, const char* sql, const std::string& name,
                               bool in_txn = false) {
    sqlite3_stmt* stmt = prepare(db, sql);
    if (!stmt) {
        std::string err = sqlite3_errmsg(db);
        if (in_txn) exec_sql(db, "ROLLBACK;");
        throw std::runtime_error(name + " prepare failed: " + err);
    }
    return stmt;
}

// Steps a write statement once. If it fails: finalizes it, rolls back when in_txn,
// and throws "<name> failed: <why>". On success the caller still owns the statement.
void step_or_throw(sqlite3* db, sqlite3_stmt* stmt, const std::string& name,
                   bool in_txn = false) {
    if (sqlite3_step(stmt) == SQLITE_DONE) return;
    std::string err = sqlite3_errmsg(db);
    sqlite3_finalize(stmt);
    if (in_txn) exec_sql(db, "ROLLBACK;");
    throw std::runtime_error(name + " failed: " + err);
}

void begin_txn(sqlite3* db, const std::string& name) {
    if (!exec_sql(db, "BEGIN;")) {
        throw std::runtime_error(name + " begin failed: " + std::string(sqlite3_errmsg(db)));
    }
}

void commit_txn(sqlite3* db, const std::string& name) {
    if (!exec_sql(db, "COMMIT;")) {
        std::string err = sqlite3_errmsg(db);
        exec_sql(db, "ROLLBACK;");
        throw std::runtime_error(name + " commit failed: " + err);
    }
}

// ---------------------------------------------------------------- bind helpers

void bind_text(sqlite3_stmt* stmt, int idx, const std::string& s) {
    sqlite3_bind_text(stmt, idx, s.c_str(), -1, SQLITE_TRANSIENT);
}

// No time -> NULL.
void bind_time(sqlite3_stmt* stmt, int idx, const std::optional<TimePoint>& tp) {
    if (tp.has_value()) sqlite3_bind_int64(stmt, idx, to_epoch(*tp));
    else sqlite3_bind_null(stmt, idx);
}

// No estimate (<= 0) -> NULL.
void bind_hours(sqlite3_stmt* stmt, int idx, double hours) {
    if (hours > 0) sqlite3_bind_double(stmt, idx, hours);
    else sqlite3_bind_null(stmt, idx);
}

// Binds (task_id, frequency, pattern, anchor) to parameters 1-4.
void bind_recurrence(sqlite3_stmt* stmt, int task_id, const Recurrence& r) {
    sqlite3_bind_int(stmt, 1, task_id);
    sqlite3_bind_int(stmt, 2, r.frequency);
    sqlite3_bind_blob(stmt, 3, r.pattern.data(),
                      static_cast<int>(r.pattern.size()), SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 4, r.anchor);
}

// ---------------------------------------------------------------- column helpers

const char* column_text(sqlite3_stmt* stmt, int col) {
    return reinterpret_cast<const char*>(sqlite3_column_text(stmt, col));
}

std::optional<TimePoint> column_time(sqlite3_stmt* stmt, int col) {
    if (sqlite3_column_type(stmt, col) == SQLITE_NULL) return std::nullopt;
    return from_epoch(sqlite3_column_int64(stmt, col));
}

// Reads frequency, pattern and anchor from three consecutive columns starting at `col`.
Recurrence read_recurrence(sqlite3_stmt* stmt, int col) {
    Recurrence r;
    r.frequency = sqlite3_column_int(stmt, col);
    const auto* raw = static_cast<const uint8_t*>(sqlite3_column_blob(stmt, col + 1));
    int bytes = sqlite3_column_bytes(stmt, col + 1);
    if (raw && bytes > 0) r.pattern.assign(raw, raw + bytes);
    r.anchor = sqlite3_column_int(stmt, col + 2);
    return r;
}

// ---------------------------------------------------------------- shared SQL

// Column order here must match row_to_task.
const char* TASK_SELECT =
    "SELECT t.id, t.title, t.category, t.type, t.severity, t.status, "
    "t.start_time, t.end_time, t.total_hours, t.done_hours, t.created_at, "
    "r.frequency, r.pattern, r.anchor "
    "FROM tasks t LEFT JOIN repeating_tasks r ON r.task_id = t.id";

// Writes one repeating_tasks row (insert or upsert, depending on `sql`) inside the open
// transaction. The two names only differ in the error text.
void save_recurrence(sqlite3* db, const char* sql, int task_id, const Recurrence& r,
                     const std::string& prepare_name, const std::string& step_name) {
    sqlite3_stmt* stmt = prepare_or_throw(db, sql, prepare_name, true);
    bind_recurrence(stmt, task_id, r);
    step_or_throw(db, stmt, step_name, true);
    sqlite3_finalize(stmt);
}

} // namespace

// ---------------------------------------------------------------- Database

Database::Database(const std::string& path) {
    if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) {
        std::string err = sqlite3_errmsg(db_);
        sqlite3_close(db_);
        throw std::runtime_error("Failed to open DB: " + err);
    }
    std::string err;
    if (!exec_sql(db_, "PRAGMA foreign_keys = ON;", err)) {
        sqlite3_close(db_);
        throw std::runtime_error("Failed to enable foreign keys: " + err);
    }
}

Database::~Database() {
    if (db_) sqlite3_close(db_);
}

void Database::init_schema(const std::string& schema_sql_path) {
    std::ifstream f(schema_sql_path);
    if (!f) throw std::runtime_error("Cannot open schema file: " + schema_sql_path);
    std::ostringstream ss;
    ss << f.rdbuf();
    std::string schema = ss.str();

    std::string err;
    if (!exec_sql(db_, schema.c_str(), err)) {
        throw std::runtime_error("Schema init failed: " + err);
    }
}

int Database::add_task(const Task& t) {
    begin_txn(db_, "add_task");

    const char* sql =
        "INSERT INTO tasks (title, type, category, severity, status, start_time, end_time, total_hours, done_hours) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?);";
    sqlite3_stmt* stmt = prepare_or_throw(db_, sql, "add_task", true);

    bind_text(stmt, 1, t.title);
    sqlite3_bind_text(stmt, 2, to_cstr(t.type), -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 3, to_cstr(t.category), -1, SQLITE_STATIC);
    sqlite3_bind_int(stmt,  4, t.severity);
    bind_text(stmt, 5, t.status);
    bind_time(stmt, 6, t.start_time);
    bind_time(stmt, 7, t.end_time);
    bind_hours(stmt, 8, t.total_hours);
    sqlite3_bind_double(stmt, 9, t.done_hours);

    step_or_throw(db_, stmt, "add_task insert", true);
    sqlite3_finalize(stmt);

    int new_id = static_cast<int>(sqlite3_last_insert_rowid(db_));

    if (t.recurrence.has_value()) {
        save_recurrence(db_,
            "INSERT INTO repeating_tasks (task_id, frequency, pattern, anchor) VALUES (?, ?, ?, ?);",
            new_id, *t.recurrence, "add_task recurrence", "add_task recurrence insert");
    }

    commit_txn(db_, "add_task");

    return new_id;
}

Task Database::row_to_task(sqlite3_stmt* stmt) {
    Task t{};
    t.id    = sqlite3_column_int(stmt, 0);
    t.title = column_text(stmt, 1);

    const char* cat_str  = column_text(stmt, 2);
    const char* type_str = column_text(stmt, 3);
    t.category = parse_category(cat_str ? cat_str : "").value_or(Category::Life);
    t.type     = parse_type(type_str ? type_str : "").value_or(Type::Chill);

    t.severity = sqlite3_column_int(stmt, 4);
    t.status   = column_text(stmt, 5);

    t.start_time = column_time(stmt, 6);
    t.end_time   = column_time(stmt, 7);
    if (sqlite3_column_type(stmt, 8) != SQLITE_NULL) {
        t.total_hours = sqlite3_column_double(stmt, 8);
    }

    t.done_hours = sqlite3_column_double(stmt, 9);
    t.created_at = from_epoch(sqlite3_column_int64(stmt, 10));

    if (sqlite3_column_type(stmt, 11) != SQLITE_NULL) {
        t.recurrence = read_recurrence(stmt, 11);
    }

    return t;
}

std::optional<Task> Database::get_task(int id) {
    const std::string sql = std::string(TASK_SELECT) + " WHERE t.id = ?;";
    sqlite3_stmt* stmt = prepare_or_throw(db_, sql.c_str(), "get_task");
    sqlite3_bind_int(stmt, 1, id);

    std::optional<Task> result;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        result = row_to_task(stmt);
    }
    sqlite3_finalize(stmt);
    return result;
}

std::vector<Task> Database::list_tasks(const std::string& status_filter) {
    std::string sql = TASK_SELECT;

    bool filter = !status_filter.empty() && status_filter != "all";
    if (filter) {
        sql += " WHERE t.status = ?";
    }
    sql += ";";

    sqlite3_stmt* stmt = prepare_or_throw(db_, sql.c_str(), "list_tasks");

    if (filter) {
        bind_text(stmt, 1, status_filter);
    }

    std::vector<Task> tasks;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        tasks.push_back(row_to_task(stmt));
    }
    sqlite3_finalize(stmt);
    return tasks;
}

bool Database::delete_task(int id) {
    sqlite3_stmt* stmt = prepare_or_throw(db_, "DELETE FROM tasks WHERE id = ?;", "delete_task");
    sqlite3_bind_int(stmt, 1, id);

    step_or_throw(db_, stmt, "delete_task");
    sqlite3_finalize(stmt);
    return sqlite3_changes(db_) > 0;
}

bool Database::mark_done(int id) {
    sqlite3_stmt* stmt = prepare_or_throw(db_, "UPDATE tasks SET status = 'done' WHERE id = ?;", "mark_done");
    sqlite3_bind_int(stmt, 1, id);

    step_or_throw(db_, stmt, "mark_done");
    sqlite3_finalize(stmt);
    return sqlite3_changes(db_) > 0;
}

bool Database::log_work(int id, double hours) {
    sqlite3_stmt* stmt = prepare_or_throw(db_, "UPDATE tasks SET done_hours = done_hours + ? WHERE id = ?;", "log_work");
    sqlite3_bind_double(stmt, 1, hours);
    sqlite3_bind_int(stmt, 2, id);

    step_or_throw(db_, stmt, "log_work");
    sqlite3_finalize(stmt);
    return sqlite3_changes(db_) > 0;
}

bool Database::update_task(const Task& t) {
    begin_txn(db_, "update_task");

    const char* sql =
        "UPDATE tasks SET title = ?, category = ?, type = ?, severity = ?, status = ?, "
        "start_time = ?, end_time = ?, total_hours = ?, done_hours = ? WHERE id = ?;";
    sqlite3_stmt* stmt = prepare_or_throw(db_, sql, "update_task", true);

    bind_text(stmt, 1, t.title);
    sqlite3_bind_text(stmt, 2, to_cstr(t.category), -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 3, to_cstr(t.type), -1, SQLITE_STATIC);
    sqlite3_bind_int(stmt, 4, t.severity);
    bind_text(stmt, 5, t.status);
    bind_time(stmt, 6, t.start_time);
    bind_time(stmt, 7, t.end_time);
    bind_hours(stmt, 8, t.total_hours);
    sqlite3_bind_double(stmt, 9, t.done_hours);
    sqlite3_bind_int(stmt, 10, t.id);

    step_or_throw(db_, stmt, "update_task", true);
    sqlite3_finalize(stmt);

    bool updated = sqlite3_changes(db_) > 0;
    if (!updated) {
        exec_sql(db_, "COMMIT;");
        return false;
    }

    if (t.recurrence.has_value()) {
        save_recurrence(db_,
            "INSERT INTO repeating_tasks (task_id, frequency, pattern, anchor) VALUES (?, ?, ?, ?) "
            "ON CONFLICT(task_id) DO UPDATE SET "
            "frequency = excluded.frequency, pattern = excluded.pattern, anchor = excluded.anchor;",
            t.id, *t.recurrence, "update_task recurrence", "update_task recurrence upsert");
    } else {
        sqlite3_stmt* dstmt = prepare_or_throw(db_, "DELETE FROM repeating_tasks WHERE task_id = ?;",
                                               "update_task recurrence delete", true);
        sqlite3_bind_int(dstmt, 1, t.id);

        step_or_throw(db_, dstmt, "update_task recurrence delete", true);
        sqlite3_finalize(dstmt);
    }

    commit_txn(db_, "update_task");

    return updated;
}

std::vector<int> Database::get_prerequisites(int task_id) {
    std::vector<int> out;
    sqlite3_stmt* stmt = prepare(db_, "SELECT depends_on_id FROM dependencies WHERE task_id = ? ORDER BY depends_on_id;");
    if (!stmt) return out;

    sqlite3_bind_int(stmt, 1, task_id);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        out.push_back(sqlite3_column_int(stmt, 0));
    }
    sqlite3_finalize(stmt);
    return out;
}

std::vector<std::pair<int, int>> Database::get_all_deps() {
    std::vector<std::pair<int, int>> out;
    sqlite3_stmt* stmt = prepare(db_, "SELECT task_id, depends_on_id FROM dependencies;");
    if (!stmt) return out;

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        out.emplace_back(sqlite3_column_int(stmt, 0), sqlite3_column_int(stmt, 1));
    }
    sqlite3_finalize(stmt);
    return out;
}

bool Database::add_dep(int task_id, int depends_on_id) {
    if (task_id == depends_on_id) return false;
    if (!get_task(task_id) || !get_task(depends_on_id)) return false;

    // DFS from depends_on_id: if it reaches task_id then a cycle
    std::unordered_map<int, std::vector<int>> adj;
    for (auto [task, dep] : get_all_deps()) {
        if (task == task_id && dep == depends_on_id) return false; // task, dep alr exists
        adj[task].push_back(dep);
    }

    std::vector<int> stack = {depends_on_id};
    std::unordered_set<int> seen;
    while (!stack.empty()) {
        int cur = stack.back();
        stack.pop_back();
        if (cur == task_id) return false;
        if (!seen.insert(cur).second) continue;
        for (int p : adj[cur]) stack.push_back(p);
    }

    sqlite3_stmt* stmt = prepare(db_, "INSERT INTO dependencies (task_id, depends_on_id) VALUES (?, ?);");
    if (!stmt) return false;

    sqlite3_bind_int(stmt, 1, task_id);
    sqlite3_bind_int(stmt, 2, depends_on_id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

bool Database::remove_dep(int task_id, int depends_on_id) {
    sqlite3_stmt* stmt = prepare(db_, "DELETE FROM dependencies WHERE task_id = ? AND depends_on_id = ?;");
    if (!stmt) return false;

    sqlite3_bind_int(stmt, 1, task_id);
    sqlite3_bind_int(stmt, 2, depends_on_id);
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return sqlite3_changes(db_) > 0;
}

int Database::sync_recurring() {
    const int64_t now = static_cast<int64_t>(std::time(nullptr));
    const char* sel_sql =
        "SELECT t.id, t.start_time, t.end_time, r.frequency, r.pattern, r.anchor "
        "FROM tasks t "
        "JOIN repeating_tasks r ON r.task_id = t.id "
        "WHERE t.end_time IS NOT NULL AND t.end_time <= ?;";

    sqlite3_stmt* stmt = prepare_or_throw(db_, sel_sql, "sync_recurring");
    sqlite3_bind_int64(stmt, 1, now);

    struct RollItem {
        int id;
        bool has_start;
        int64_t new_start;
        int64_t new_end;
    };
    std::vector<RollItem> updates;

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        int id = sqlite3_column_int(stmt, 0);
        bool has_start = sqlite3_column_type(stmt, 1) != SQLITE_NULL;
        int64_t start_t = has_start ? sqlite3_column_int64(stmt, 1) : 0;
        int64_t end_t = sqlite3_column_int64(stmt, 2);
        int64_t duration = has_start ? (end_t - start_t) : 0;

        Recurrence r = read_recurrence(stmt, 3);

        if (r.frequency <= 0 || r.pattern.empty()) continue;

        do {
            end_t += 86400;
        } while (end_t <= now ||
                 !r.is_active_day(local_day_number(static_cast<std::time_t>(end_t)) - r.anchor));

        updates.push_back({id, has_start, end_t - duration, end_t});
    }
    sqlite3_finalize(stmt);

    if (updates.empty()) return 0;

    begin_txn(db_, "sync_recurring");

    const char* upd_sql =
        "UPDATE tasks SET start_time = ?, end_time = ?, status = 'pending', done_hours = 0 WHERE id = ?;";
    sqlite3_stmt* upd = prepare_or_throw(db_, upd_sql, "sync_recurring update", true);

    for (const auto& u : updates) {
        if (u.has_start) sqlite3_bind_int64(upd, 1, u.new_start);
        else sqlite3_bind_null(upd, 1);
        sqlite3_bind_int64(upd, 2, u.new_end);
        sqlite3_bind_int(upd, 3, u.id);

        step_or_throw(db_, upd, "sync_recurring update", true);
        sqlite3_reset(upd);
    }
    sqlite3_finalize(upd);

    commit_txn(db_, "sync_recurring");

    return static_cast<int>(updates.size());
}
