#include "task.h"
#include <sstream>
#include <algorithm>
#include <ctime>
#include <format>
#include <stdexcept>
#include <cassert>

std::string task_to_line(const Task& t) {
    std::ostringstream out;
    out << "#" << t.id << "  " << t.title
        << "\n   category: " << to_cstr(t.type) << " " << to_cstr(t.category) << " / sev " << t.severity
        << "\n   status:   " << t.status;
    if (t.total_hours > 0)          out << "\n   progress: " << t.done_hours << "/" << t.total_hours << "h";
    else if (t.done_hours > 0)      out << "\n   logged:   " << t.done_hours << "h";
    if (t.type == Type::Deadline) {
        assert(t.end_time.has_value());
    out << "\n   deadline: " << format_time(*t.end_time);
    } else if (t.type == Type::Fixed) {
        assert(t.start_time.has_value() && t.end_time.has_value());
        out << "\n   window:   " << format_time(*t.start_time) << " -> " << format_time(*t.end_time);
    }    
    return out.str();
}
 
const char* to_cstr(Category c) {
    switch(c) {
        case(Category::Academic): return "Academic";
        case(Category::Projects): return "Projects";
        case(Category::Life): return "Life";
    };
    return "brotato";
}

const char* to_cstr(Type t) {
    switch(t) {
        case(Type::Fixed): return "Fixed";
        case(Type::Deadline): return "Deadline";
        case(Type::Chill): return "Chill";
    };
    return "brotato";
}

std::optional<Category> parse_category(std::string_view s) {
    if (s == "Academic" || s == "academic") return Category::Academic;
    if (s == "Projects" || s == "projects") return Category::Projects;
    if (s == "Life"     || s == "life")     return Category::Life;
    return std::nullopt;
}

std::optional<Type> parse_type(std::string_view s) {
    if (s == "Fixed"    || s == "fixed")    return Type::Fixed;
    if (s == "Deadline" || s == "deadline") return Type::Deadline;
    if (s == "Chill"    || s == "chill")    return Type::Chill;
    return std::nullopt;
}

int64_t to_epoch(TimePoint tp) {
    return std::chrono::duration_cast<std::chrono::seconds>(tp.time_since_epoch()).count();
}

TimePoint from_epoch(int64_t secs) {
    return TimePoint{std::chrono::seconds{secs}};
}

std::string format_time(TimePoint tp) {
    auto local = std::chrono::zoned_time{
        std::chrono::current_zone(),
        std::chrono::floor<std::chrono::minutes>(tp)
    };
    return std::format("{:%Y-%m-%d %H:%M}", local);
}

std::optional<TimePoint> parse_time(std::string_view s) {
    std::istringstream ss{std::string(s)};
    std::chrono::local_seconds local_tp;

    ss >> std::chrono::parse("%Y-%m-%d %H:%M", local_tp);
    if (ss.fail()) {
        ss.clear();
        ss.str(std::string(s));
        std::chrono::local_days day;
        ss >> std::chrono::parse("%Y-%m-%d", day);
        if (ss.fail()) return std::nullopt;
        local_tp = day + std::chrono::hours{23} + std::chrono::minutes{59};
    }
    if (ss.peek() != std::char_traits<char>::eof()) return std::nullopt;

    return std::chrono::zoned_time{std::chrono::current_zone(), local_tp}.get_sys_time();
}

std::vector<uint8_t> pack_pattern(const std::string& mask, int frequency) {
    if (frequency <= 0 || frequency > 36600) {
        throw std::invalid_argument("frequency must be between 1 and 36600 days");
    }

    std::vector<uint8_t> blob((frequency + 7) / 8, 0);
    bool has_one = false;
    int limit = std::min<int>(static_cast<int>(mask.size()), frequency);

    for (int i = 0; i < limit; ++i) {
        if (mask[i] == '1') {
            blob[i >> 3] |= static_cast<uint8_t>(1u << (i & 7));
            has_one = true;
        } else if (mask[i] != '0') {
            throw std::invalid_argument("pattern must contain only 0 and 1");
        }
    }

    if (!has_one) {
        throw std::invalid_argument("pattern must have at least one 1 within cycle");
    }
    return blob;
}

std::string unpack_pattern(const std::vector<uint8_t>& blob, int frequency) {
    if (frequency <= 0) return "";
    std::string out(frequency, '0');
    for (int i = 0; i < frequency; ++i) {
        size_t byte_idx = static_cast<size_t>(i >> 3);
        if (byte_idx < blob.size() && ((blob[byte_idx] >> (i & 7)) & 1u)) {
            out[i] = '1';
        }
    }
    return out;
}

int local_day_number(int64_t epoch_sec) {
    std::time_t t = static_cast<std::time_t>(epoch_sec);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    int y = tm.tm_year + 1900;
    unsigned m = static_cast<unsigned>(tm.tm_mon + 1);
    unsigned d = static_cast<unsigned>(tm.tm_mday);
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int>(doe) - 719468;
}
