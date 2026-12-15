#pragma once
#include <sqlite3.h>
#include <string>
#include <vector>
#include <optional>
#include "task.h"

class Database {
public:
    explicit Database(const std::string& path);
    ~Database();

    // Non-copyable: we own a raw sqlite3* handle.
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    void init_schema(const std::string& schema_sql_path);

    int add_task(const Task& t);              // returns new id
    std::optional<Task> get_task(int id);
    bool update_task(const Task& t);
    bool delete_task(int id);

    std::vector<Task> list_tasks(const std::string& status_filter = "pending");
    bool mark_done(int id);
    bool log_work(int id, double hours);
    
    bool add_dep(int task_id, int depends_on_id);
    bool remove_dep(int task_id, int depends_on_id);
    
    std::vector<int> get_prerequisites(int task_id);
    std::vector<std::pair<int,int>> get_all_deps();

    int sync_recurring();

private:
    sqlite3* db_ = nullptr;
    Task row_to_task(sqlite3_stmt* stmt);
};
