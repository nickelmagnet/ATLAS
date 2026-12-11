#include "db.h"
#include <sqlite3.h>
#include <stdexcept>
#include <fstream>
#include <sstream>
#include <iostream>

Database::Database(const std::string& path) {
    if (sqlite3_open(path.c_str(), &db_) != SQLITE_OK) {
        std::string err = sqlite3_errmsg(db_);
        sqlite3_close(db_);
        throw std::runtime_error("Failed to open DB: " + err);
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
    const char* sql =
        "INSERT INTO tasks (title, type, category, severity, status, start_time, end_time, total_hours, done_hours) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?);";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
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
    else sqlite3_bind_null(stmt,8);
    sqlite3_bind_double(stmt, 9, t.done_hours);

    if (sqlite3_step(stmt) != SQLITE_DONE) {
        std::string err = sqlite3_errmsg(db_);
        sqlite3_finalize(stmt);
        throw std::runtime_error("add_task insert failed: " + err);
    }
    sqlite3_finalize(stmt);

    return static_cast<int>(sqlite3_last_insert_rowid(db_));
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
    t.created_at  = from_epoch(sqlite3_column_int64(stmt, 10));
    return t;
}

std::optional<Task> Database::get_task(int id) {
    const char* sql =
        "SELECT id, title, category, type, severity, status, "
        "start_time, end_time, total_hours, done_hours, created_at "
        "FROM tasks WHERE id = ?;";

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
        "SELECT id, title, category, type, severity, status, "
        "start_time, end_time, total_hours, done_hours, created_at FROM tasks";

    bool filter = !status_filter.empty() && status_filter != "all";
    if (filter) {
        sql += " WHERE status = ?";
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
    const char* sql =
        "UPDATE tasks SET title = ?, category = ?, type = ?, severity = ?, status = ?, "
        "start_time = ?, end_time = ?, total_hours = ?, done_hours = ? WHERE id = ?;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) {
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
        throw std::runtime_error("update_task failed: " + err);
    }
    sqlite3_finalize(stmt);
    return sqlite3_changes(db_) > 0;
}
