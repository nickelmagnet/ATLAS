#pragma once
#include <string>
#include <optional>
#include <chrono>

using TimePoint = std::chrono::system_clock::time_point;

enum class Type {
    Fixed,
    Repeating,
    Deadline,
    Chill,
};

enum class Category {
    Academic,
    Projects,
    Life,
};

struct Task {
    int id = -1;                          // -1 = not yet assigned by DB
    std::string title;
    std::string status = "pending";       // "pending" | "done"
    Category category = Category::Projects;
    Type type = Type::Chill;
    int severity = 1;                     // bigger = more important
    std::optional<TimePoint> start_time;  // Fixed / Repeating only
    std::optional<TimePoint> end_time;    // end of slot, or the deadline (Deadline uses only this)
	double done_hours = 0;                   // how many hours worked on this task
    double total_hours = 0;                  // how many hours total this task is expected to take
    TimePoint created_at{};               // filled by DB default
};

double CalcScore(const Task& t, TimePoint now);

std::string task_to_line(const Task& t);

struct TaskEdit {
    std::optional<std::string> title;
    std::optional<int> severity;
    std::optional<TimePoint> end_time;
};