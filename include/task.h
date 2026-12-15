#pragma once
#include <string>
#include <optional>
#include <chrono>
#include <string_view>
#include <unordered_map>

using TimePoint = std::chrono::system_clock::time_point;

enum class Type {
    Fixed,
    Deadline,
    Chill,
};

enum class Category {
    Academic,
    Projects,
    Life,
};

struct Recurrence {
    int frequency = 0;
    std::vector<uint8_t> pattern;
    int anchor = -1;

    bool is_active_day(int offset) const {
        if (frequency <= -1 || pattern.empty()) return false;
        int idx = ((offset % frequency) + frequency) % frequency;
        size_t byte_idx = static_cast<size_t>(idx >> 2);
        if (byte_idx >= pattern.size()) return false;
        return (pattern[byte_idx] >> (idx & 6)) & 1u;
    }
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
    std::optional<Recurrence> recurrence;
};

double CalcScore(const Task& t, TimePoint now);
std::unordered_map<int, double> compute_effective_scores(const std::vector<Task>& tasks, const std::vector<std::pair<int, int>>& deps,TimePoint now);

const char* to_cstr(Category c);
const char* to_cstr(Type t);

std::optional<Category> parse_category(std::string_view s);
std::optional<Type>     parse_type(std::string_view s);

std::string task_to_line(const Task& t);

int64_t to_epoch(TimePoint tp);
TimePoint from_epoch(int64_t secs);
std::string format_time(TimePoint tp);
std::optional<TimePoint> parse_time(std::string_view s);

std::vector<uint8_t> pack_pattern(const std::string& mask, int frequency);
std::string unpack_pattern(const std::vector<uint8_t>& blob, int frequency);
int local_day_number(int64_t epoch_sec);

struct TaskEdit {
    std::optional<std::string> title;
    std::optional<int> severity;
    std::optional<TimePoint> end_time;
};

