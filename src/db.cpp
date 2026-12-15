#include "db.h"
#include <sqlite3.h>
#include <stdexcept>
#include <fstream>
#include <sstream>
#include <iostream>
#include <unordered_map>
#include <unordered_set>

Database::Database(const std::string& path) {
    if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) {
        std::string err = sqlite3_errmsg(db_);
        sqlite3_close(db_);
        throw std::runtime_error("Failed to open DB: " + err);
    }
    char* err_msg = nullptr;
    if (sqlite3_exec(db_, "PRAGMA foreign_keys = ON;", nullptr, nullptr, &err_msg) != SQLITE_OK) {
        std::string err = err_msg ? err_msg : "unknown error";
        sqlite3_free(err_msg);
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

    char* err_msg = nullptr;
    if (sqlite3_exec(db_, schema.c_str(), nullptr, nullptr, &err_msg) != SQLITE_OK) {
        std::string err = err_msg ? err_msg : "unknown error";
        sqlite3_free(err_msg);
        throw std::runtime_error("Schema init failed: " + err);
    }
}

int Database::add_task(const Task& t) {
if (sqlite3_exec(db_, "BEGIN;", nullptr, nullptr, nullptr) != SQLITE_OK) {
        throw std::runtime_error("add_task begin failed: " + std::string(sqlite3_errmsg(db_)));
    }

    const char* sql =
        "INSERT INTO tasks (title, type, category, severity, status, start_time, end_time, total_hours, done_hours) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?);";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
        throw std::runtime_error("add_task prepare failed: " + std::string(sqlite3_errmsg(db_)));
    }

    sqlite3_bind_text(stmt, 1, t.title.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, to_cstr(t.type), -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 3, to_cstr(t.category), -1, SQLITE_STATIC);
    sqlite3_bind_int(stmt,  4, t.severity);
    sqlite3_bind_text(stmt, 5, t.status.c_str(), -1, SQLITE_TRANSIENT);
    if (t.start_time.has_value()) sqlite3_bind_int64(stmt, 6, to_epoch(*t.start_time));
    else sqlite3_bind_null(stmt, 6);
    if (t.end_time.has_value())   sqlite3_bind_int64(stmt, 7, to_epoch(*t.end_time));
    else sqlite3_bind_null(stmt, 7);
    if (t.total_hours > 0) sqlite3_bind_double(stmt, 8, t.total_hours);
    else sqlite3_bind_null(stmt, 8);
    sqlite3_bind_double(stmt, 9, t.done_hours);

    if (sqlite3_step(stmt) != SQLITE_DONE) {
        std::string err = sqlite3_errmsg(db_);
        sqlite3_finalize(stmt);
        sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
        throw std::runtime_error("add_task insert failed: " + err);
    }
    sqlite3_finalize(stmt);

    int new_id = static_cast<int>(sqlite3_last_insert_rowid(db_));

    if (t.recurrence.has_value()) {
        const char* rsql =
            "INSERT INTO repeating_tasks (task_id, frequency, pattern, anchor) VALUES (?, ?, ?, ?);";
        sqlite3_stmt* rstmt = nullptr;
        if (sqlite3_prepare_v2(db_, rsql, -1, &rstmt, nullptr) != SQLITE_OK) {
            std::string err = sqlite3_errmsg(db_);
            sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
            throw std::runtime_error("add_task recurrence prepare failed: " + err);
        }
        sqlite3_bind_int(rstmt, 1, new_id);
        sqlite3_bind_int(rstmt, 2, t.recurrence->frequency);
        sqlite3_bind_blob(rstmt, 3, t.recurrence->pattern.data(),
                          static_cast<int>(t.recurrence->pattern.size()), SQLITE_TRANSIENT);
        sqlite3_bind_int(rstmt, 4, t.recurrence->anchor);

        if (sqlite3_step(rstmt) != SQLITE_DONE) {
            std::string err = sqlite3_errmsg(db_);
            sqlite3_finalize(rstmt);
            sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
            throw std::runtime_error("add_task recurrence insert failed: " + err);
        }
        sqlite3_finalize(rstmt);
    }

    if (sqlite3_exec(db_, "COMMIT;", nullptr, nullptr, nullptr) != SQLITE_OK) {
        std::string err = sqlite3_errmsg(db_);
        sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
        throw std::runtime_error("add_task commit failed: " + err);
    }

    return new_id;
}

Task Database::row_to_task(sqlite3_stmt* stmt) {
    Task t{};
    t.id    = sqlite3_column_int(stmt, 0);
    t.title = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));

    const char* cat_str  = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
    const char* type_str = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 3));
    t.category = parse_category(cat_str ? cat_str : "").value_or(Category::Life);
    t.type     = parse_type(type_str ? type_str : "").value_or(Type::Chill);

    t.severity = sqlite3_column_int(stmt, 4);
    t.status   = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 5));

    if (sqlite3_column_type(stmt, 6) != SQLITE_NULL) {
        t.start_time = from_epoch(sqlite3_column_int64(stmt, 6));
    }
    if (sqlite3_column_type(stmt, 7) != SQLITE_NULL) {
        t.end_time = from_epoch(sqlite3_column_int64(stmt, 7));
    }
    if (sqlite3_column_type(stmt, 8) != SQLITE_NULL) {
        t.total_hours = sqlite3_column_double(stmt, 8);
    }

    t.done_hours = sqlite3_column_double(stmt, 9);
    t.created_at = from_epoch(sqlite3_column_int64(stmt, 10));

    if (sqlite3_column_type(stmt, 11) != SQLITE_NULL) {
        Recurrence rec;
        rec.frequency = sqlite3_column_int(stmt, 11);
        const auto* raw = static_cast<const uint8_t*>(sqlite3_column_blob(stmt, 12));
        int bytes = sqlite3_column_bytes(stmt, 12);
        if (raw && bytes > 0) rec.pattern.assign(raw, raw + bytes);
        rec.anchor = sqlite3_column_int(stmt, 13);
        t.recurrence = std::move(rec);
    }

    return t;
}

std::optional<Task> Database::get_task(int id) {
    const char* sql =
        "SELECT t.id, t.title, t.category, t.type, t.severity, t.status, "
        "t.start_time, t.end_time, t.total_hours, t.done_hours, t.created_at, "
        "r.frequency, r.pattern, r.anchor "
        "FROM tasks t LEFT JOIN repeating_tasks r ON r.task_id = t.id "
        "WHERE t.id = ?;";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        throw std::runtime_error("get_task prepare failed: " + std::string(sqlite3_errmsg(db_)));
    }
    sqlite3_bind_int(stmt, 1, id);

    std::optional<Task> result;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        result = row_to_task(stmt);
    }
    sqlite3_finalize(stmt);
    return result;
}

std::vector<Task> Database::list_tasks(const std::string& status_filter) {
    std::string sql =
        "SELECT t.id, t.title, t.category, t.type, t.severity, t.status, "
        "t.start_time, t.end_time, t.total_hours, t.done_hours, t.created_at, "
        "r.frequency, r.pattern, r.anchor "
        "FROM tasks t LEFT JOIN repeating_tasks r ON r.task_id = t.id";

    bool filter = !status_filter.empty() && status_filter != "all";
    if (filter) {
        sql += " WHERE t.status = ?";
    }
    sql += ";";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
        throw std::runtime_error("list_tasks prepare failed: " + std::string(sqlite3_errmsg(db_)));
    }

    if (filter) {
        sqlite3_bind_text(stmt, 1, status_filter.c_str(), -1, SQLITE_TRANSIENT);
    }

    std::vector<Task> tasks;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        tasks.push_back(row_to_task(stmt));
    }
    sqlite3_finalize(stmt);
    return tasks;
}

bool Database::delete_task(int id) {
    const char* sql = "DELETE FROM tasks WHERE id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        throw std::runtime_error("delete_task prepare failed: " + std::string(sqlite3_errmsg(db_)));
    }
    sqlite3_bind_int(stmt, 1, id);

    if (sqlite3_step(stmt) != SQLITE_DONE) {
        std::string err = sqlite3_errmsg(db_);
        sqlite3_finalize(stmt);
        throw std::runtime_error("delete_task failed: " + err);
    }
    sqlite3_finalize(stmt);
    return sqlite3_changes(db_) > 0;
}

bool Database::mark_done(int id) {
    const char* sql = "UPDATE tasks SET status = 'done' WHERE id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        throw std::runtime_error("mark_done prepare failed: " + std::string(sqlite3_errmsg(db_)));
    }
    sqlite3_bind_int(stmt, 1, id);

    if (sqlite3_step(stmt) != SQLITE_DONE) {
        std::string err = sqlite3_errmsg(db_);
        sqlite3_finalize(stmt);
        throw std::runtime_error("mark_done failed: " + err);
    }
    sqlite3_finalize(stmt);
    return sqlite3_changes(db_) > 0;
}

bool Database::log_work(int id, double hours) {
    const char* sql = "UPDATE tasks SET done_hours = done_hours + ? WHERE id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        throw std::runtime_error("log_work prepare failed: " + std::string(sqlite3_errmsg(db_)));
    }
    sqlite3_bind_double(stmt, 1, hours);
    sqlite3_bind_int(stmt, 2, id);

    if (sqlite3_step(stmt) != SQLITE_DONE) {
        std::string err = sqlite3_errmsg(db_);
        sqlite3_finalize(stmt);
        throw std::runtime_error("log_work failed: " + err);
    }
    sqlite3_finalize(stmt);
    return sqlite3_changes(db_) > 0;
}

bool Database::update_task(const Task& t) {
    if (sqlite3_exec(db_, "BEGIN;", nullptr, nullptr, nullptr) != SQLITE_OK) {
        throw std::runtime_error("update_task begin failed: " + std::string(sqlite3_errmsg(db_)));
    }

    const char* sql =
        "UPDATE tasks SET title = ?, category = ?, type = ?, severity = ?, status = ?, "
        "start_time = ?, end_time = ?, total_hours = ?, done_hours = ? WHERE id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
        throw std::runtime_error("update_task prepare failed: " + std::string(sqlite3_errmsg(db_)));
    }

    sqlite3_bind_text(stmt, 1, t.title.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, to_cstr(t.category), -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 3, to_cstr(t.type), -1, SQLITE_STATIC);
    sqlite3_bind_int(stmt, 4, t.severity);
    sqlite3_bind_text(stmt, 5, t.status.c_str(), -1, SQLITE_TRANSIENT);
    if (t.start_time) sqlite3_bind_int64(stmt, 6, to_epoch(*t.start_time));
    else sqlite3_bind_null(stmt, 6);
    if (t.end_time) sqlite3_bind_int64(stmt, 7, to_epoch(*t.end_time));
    else sqlite3_bind_null(stmt, 7);
    if (t.total_hours > 0) sqlite3_bind_double(stmt, 8, t.total_hours);
    else sqlite3_bind_null(stmt, 8);
    sqlite3_bind_double(stmt, 9, t.done_hours);
    sqlite3_bind_int(stmt, 10, t.id);

    if (sqlite3_step(stmt) != SQLITE_DONE) {
        std::string err = sqlite3_errmsg(db_);
        sqlite3_finalize(stmt);
        sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
        throw std::runtime_error("update_task failed: " + err);
    }
    sqlite3_finalize(stmt);

    bool updated = sqlite3_changes(db_) > 0;
    if (!updated) {
        sqlite3_exec(db_, "COMMIT;", nullptr, nullptr, nullptr);
        return false;
    }

    if (t.recurrence.has_value()) {
        const char* rsql =
            "INSERT INTO repeating_tasks (task_id, frequency, pattern, anchor) VALUES (?, ?, ?, ?) "
            "ON CONFLICT(task_id) DO UPDATE SET "
            "frequency = excluded.frequency, pattern = excluded.pattern, anchor = excluded.anchor;";
        sqlite3_stmt* rstmt = nullptr;
        if (sqlite3_prepare_v2(db_, rsql, -1, &rstmt, nullptr) != SQLITE_OK) {
            std::string err = sqlite3_errmsg(db_);
            sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
            throw std::runtime_error("update_task recurrence prepare failed: " + err);
        }
        sqlite3_bind_int(rstmt, 1, t.id);
        sqlite3_bind_int(rstmt, 2, t.recurrence->frequency);
        sqlite3_bind_blob(rstmt, 3, t.recurrence->pattern.data(),
                          static_cast<int>(t.recurrence->pattern.size()), SQLITE_TRANSIENT);
        sqlite3_bind_int(rstmt, 4, t.recurrence->anchor);

        if (sqlite3_step(rstmt) != SQLITE_DONE) {
            std::string err = sqlite3_errmsg(db_);
            sqlite3_finalize(rstmt);
            sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
            throw std::runtime_error("update_task recurrence upsert failed: " + err);
        }
        sqlite3_finalize(rstmt);
    } else {
        const char* dsql = "DELETE FROM repeating_tasks WHERE task_id = ?;";
        sqlite3_stmt* dstmt = nullptr;
        if (sqlite3_prepare_v2(db_, dsql, -1, &dstmt, nullptr) != SQLITE_OK) {
            std::string err = sqlite3_errmsg(db_);
            sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
            throw std::runtime_error("update_task recurrence delete prepare failed: " + err);
        }
        sqlite3_bind_int(dstmt, 1, t.id);

        if (sqlite3_step(dstmt) != SQLITE_DONE) {
            std::string err = sqlite3_errmsg(db_);
            sqlite3_finalize(dstmt);
            sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
            throw std::runtime_error("update_task recurrence delete failed: " + err);
        }
        sqlite3_finalize(dstmt);
    }

    if (sqlite3_exec(db_, "COMMIT;", nullptr, nullptr, nullptr) != SQLITE_OK) {
        std::string err = sqlite3_errmsg(db_);
        sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
        throw std::runtime_error("update_task commit failed: " + err);
    }

    return updated;
}

std::vector<int> Database::get_prerequisites(int task_id) {
    std::vector<int> out;
    const char* sql = "SELECT depends_on_id FROM dependencies WHERE task_id = ? ORDER BY depends_on_id;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return out;

    sqlite3_bind_int(stmt, 1, task_id);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        out.push_back(sqlite3_column_int(stmt, 0));
    }
    sqlite3_finalize(stmt);
    return out;
}

std::vector<std::pair<int, int>> Database::get_all_deps() {
    std::vector<std::pair<int, int>> out;
    const char* sql = "SELECT task_id, depends_on_id FROM dependencies;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return out;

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

    const char* sql = "INSERT INTO dependencies (task_id, depends_on_id) VALUES (?, ?);";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;

    sqlite3_bind_int(stmt, 1, task_id);
    sqlite3_bind_int(stmt, 2, depends_on_id);
    int rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE;
}

bool Database::remove_dep(int task_id, int depends_on_id) {
    const char* sql = "DELETE FROM dependencies WHERE task_id = ? AND depends_on_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;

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

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sel_sql, -1, &stmt, nullptr) != SQLITE_OK) {
        throw std::runtime_error("sync_recurring prepare failed: " + std::string(sqlite3_errmsg(db_)));
    }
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

        Recurrence r;
        r.frequency = sqlite3_column_int(stmt, 3);
        const auto* raw = static_cast<const uint8_t*>(sqlite3_column_blob(stmt, 4));
        int bytes = sqlite3_column_bytes(stmt, 4);
        if (raw && bytes > 0) r.pattern.assign(raw, raw + bytes);
        r.anchor = sqlite3_column_int(stmt, 5);

        if (r.frequency <= 0 || r.pattern.empty()) continue;

        do {
            end_t += 86400;
        } while (end_t <= now ||
                 !r.is_active_day(local_day_number(static_cast<std::time_t>(end_t)) - r.anchor));

        updates.push_back({id, has_start, end_t - duration, end_t});
    }
    sqlite3_finalize(stmt);

    if (updates.empty()) return 0;

    if (sqlite3_exec(db_, "BEGIN;", nullptr, nullptr, nullptr) != SQLITE_OK) {
        throw std::runtime_error("sync_recurring begin failed: " + std::string(sqlite3_errmsg(db_)));
    }

    const char* upd_sql =
        "UPDATE tasks SET start_time = ?, end_time = ?, status = 'pending', done_hours = 0 WHERE id = ?;";
    sqlite3_stmt* upd = nullptr;
    if (sqlite3_prepare_v2(db_, upd_sql, -1, &upd, nullptr) != SQLITE_OK) {
        sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
        throw std::runtime_error("sync_recurring update prepare failed: " + std::string(sqlite3_errmsg(db_)));
    }

    for (const auto& u : updates) {
        if (u.has_start) sqlite3_bind_int64(upd, 1, u.new_start);
        else sqlite3_bind_null(upd, 1);
        sqlite3_bind_int64(upd, 2, u.new_end);
        sqlite3_bind_int(upd, 3, u.id);

        if (sqlite3_step(upd) != SQLITE_DONE) {
            std::string err = sqlite3_errmsg(db_);
            sqlite3_finalize(upd);
            sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
            throw std::runtime_error("sync_recurring update failed: " + err);
        }
        sqlite3_reset(upd);
    }
    sqlite3_finalize(upd);

    if (sqlite3_exec(db_, "COMMIT;", nullptr, nullptr, nullptr) != SQLITE_OK) {
        std::string err = sqlite3_errmsg(db_);
        sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr);
        throw std::runtime_error("sync_recurring commit failed: " + err);
    }

    return static_cast<int>(updates.size());
}
