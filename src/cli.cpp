#include "cli.h"

#include <CLI/CLI.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#ifdef _WIN32
#include <io.h>
#define ATLAS_ISATTY _isatty
#define ATLAS_FILENO _fileno
#else
#include <unistd.h>
#define ATLAS_ISATTY isatty
#define ATLAS_FILENO fileno
#endif

namespace {

constexpr int DEFAULT_SEVERITY = 2;   // matches the schema default

// Something the user typed is wrong or missing (bad value, failed validation...).
struct UsageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// The user typed "cancel" at a prompt.
struct Cancelled {};

struct Outcome {
    int  code = 0;
    bool open_shell = false;   // set after a usage error so run_cli can drop into the shell
};

// ---------------------------------------------------------------- helpers

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string trim(const std::string& s) {
    const char* ws = " \t\r\n";
    const auto b = s.find_first_not_of(ws);
    if (b == std::string::npos) return "";
    const auto e = s.find_last_not_of(ws);
    return s.substr(b, e - b + 1);
}

bool stdin_is_tty() { return ATLAS_ISATTY(ATLAS_FILENO(stdin)) != 0; }

std::optional<int> parse_int(const std::string& s) {
    try {
        size_t pos = 0;
        const int v = std::stoi(s, &pos);
        if (pos != s.size()) return std::nullopt;
        return v;
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<double> parse_double(const std::string& s) {
    try {
        size_t pos = 0;
        const double v = std::stod(s, &pos);
        if (pos != s.size() || !std::isfinite(v)) return std::nullopt;
        return v;
    } catch (...) {
        return std::nullopt;
    }
}

std::string fmt_score(double s, const char* spec) {
    char buf[32];
    std::snprintf(buf, sizeof buf, spec, s);
    return buf;
}

// Short forms -> full name -> parse_category / parse_type (case-insensitive).
std::optional<Category> to_category(const std::string& raw) {
    const std::string s = lower(trim(raw));
    if (s == "acad" || s == "academic")                        return parse_category("Academic");
    if (s == "proj" || s == "project" || s == "projects")      return parse_category("Projects");
    if (s == "life")                                           return parse_category("Life");
    return std::nullopt;
}

std::optional<Type> to_type(const std::string& raw) {
    const std::string s = lower(trim(raw));
    if (s == "fixed" || s == "fix")      return parse_type("Fixed");
    if (s == "deadline" || s == "dl")    return parse_type("Deadline");
    if (s == "chill")                    return parse_type("Chill");
    return std::nullopt;
}

Category category_or_throw(const std::string& s) {
    if (auto c = to_category(s)) return *c;
    throw UsageError("unknown category '" + s + "' (use acad, proj or life)");
}

Type type_or_throw(const std::string& s) {
    if (auto t = to_type(s)) return *t;
    throw UsageError("unknown type '" + s + "' (use fixed, deadline or chill)");
}

TimePoint time_or_throw(const std::string& s, const std::string& label) {
    auto tp = parse_time(s);
    if (!tp) {
        throw UsageError(std::string("can't read ") + label + " '" + s +
                         "' (use YYYY-MM-DD or \"YYYY-MM-DD HH:MM\")");
    }
    if (*tp <= std::chrono::system_clock::now()) {
        throw UsageError(label + " must be in the future");
    }
    return *tp;
}

int parse_every(const std::string& raw) {
    const std::string s = lower(trim(raw));
    if (s.empty()) throw UsageError("--every cannot be empty");

    char unit = 'd';
    std::string num_part = s;
    if (!std::isdigit(static_cast<unsigned char>(s.back()))) {
        unit = s.back();
        num_part = s.substr(0, s.size() - 1);
    }

    const auto n = parse_int(num_part);
    if (!n || *n <= 0) throw UsageError("invalid --every value '" + raw + "' (use e.g. 3d, 2w, 1m)");

    int mult = 1;
    if (unit == 'd') mult = 1;
    else if (unit == 'w') mult = 7;
    else if (unit == 'm') mult = 30;
    else throw UsageError("unknown --every unit in '" + raw + "' (use d, w, or m)");

    if (*n > 36600 / mult) throw UsageError("--every cannot exceed 36600 days");
    return *n * mult;
}

Recurrence make_recurrence(int freq, const std::string& mask, TimePoint anchor_tp) {
    Recurrence r;
    r.frequency = freq;
    try {
        r.pattern = pack_pattern(mask, freq);
    } catch (const std::invalid_argument& e) {
        throw UsageError(e.what());
    }
    r.anchor = local_day_number(to_epoch(anchor_tp));
    return r;
}

std::string format_recurrence(const Recurrence& r) {
    std::string mask = unpack_pattern(r.pattern, r.frequency);
    if (mask.size() > 14) mask = mask.substr(0, 14) + "...";
    return "every " + std::to_string(r.frequency) + "d (" + mask + ")";
}

// Shared by add and edit. Returns the first problem, or nullopt if the task is fine.
// If some category/type pairs turn out to be invalid, add that rule here.
std::optional<std::string> validate(const Task& t) {
    if (t.title.empty()) return "title can't be empty";
    if (t.severity < 1 || t.severity > 5) return "severity must be 1-5 (1 = most important)";
    if (t.total_hours < 0) return "total hours can't be negative";

    switch (t.type) {
    case Type::Fixed:
        if (!t.start_time || !t.end_time) return "Fixed tasks need both --start and --end";
        if (*t.end_time <= *t.start_time) return "--end must be after --start";
        break;
    case Type::Deadline:
        if (!t.end_time) return "Deadline tasks need --end";
        if (t.start_time) return "--start is only for Fixed tasks";
        break;
    case Type::Chill:
        if (t.start_time || t.end_time) return "Chill tasks have no --start/--end";
        break;
    }
    if (t.recurrence) {
        if (t.type == Type::Chill) return "Chill tasks cannot repeat";
        if (!t.end_time) return "repeating tasks need --end";
    }
    return std::nullopt;
}

// Break a shell line into tokens; "double" and 'single' quotes group words.
std::vector<std::string> tokenize(const std::string& line) {
    std::vector<std::string> out;
    std::string cur;
    bool in_token = false;
    char quote = 0;
    for (const char c : line) {
        if (quote) {
            if (c == quote) quote = 0;
            else cur += c;
        } else if (c == '"' || c == '\'') {
            quote = c;
            in_token = true;
        } else if (std::isspace(static_cast<unsigned char>(c))) {
            if (in_token) {
                out.push_back(cur);
                cur.clear();
                in_token = false;
            }
        } else {
            cur += c;
            in_token = true;
        }
    }
    if (quote) throw UsageError("unterminated quote");
    if (in_token) out.push_back(cur);
    return out;
}

// ---------------------------------------------------------------- prompts

std::string ask(const std::string& label) {
    std::cout << label << ": " << std::flush;
    std::string line;
    if (!std::getline(std::cin, line)) throw UsageError("input closed");
    line = trim(line);
    if (lower(line) == "cancel") throw Cancelled{};
    return line;
}

std::string ask_nonempty(const std::string& label) {
    while (true) {
        const std::string s = ask(label);
        if (!s.empty()) return s;
        std::cout << "  can't be empty.\n";
    }
}

Category ask_category() {
    while (true) {
        if (auto c = to_category(ask("Category (acad / proj / life)"))) return *c;
        std::cout << "  not a category, try again.\n";
    }
}

Type ask_type() {
    while (true) {
        if (auto t = to_type(ask("Type (fixed / deadline / chill)"))) return *t;
        std::cout << "  not a type, try again.\n";
    }
}

int ask_severity() {
    while (true) {
        const std::string s =
            ask("Severity 1-5, 1 = most important [" + std::to_string(DEFAULT_SEVERITY) + "]");
        if (s.empty()) return DEFAULT_SEVERITY;
        const auto v = parse_int(s);
        if (v && *v >= 1 && *v <= 5) return *v;
        std::cout << "  enter a number from 1 to 5.\n";
    }
}

TimePoint ask_time(const std::string& label) {
    while (true) {
        const std::string s = ask(label + " (YYYY-MM-DD or YYYY-MM-DD HH:MM)");
        try {
            return time_or_throw(s, label);
        } catch (const UsageError& e) {
            std::cout << "  " << e.what() << ", try again.\n";
        }
    }
}

std::optional<double> ask_hours_optional(const std::string& label) {
    while (true) {
        const std::string s = ask(label + " (Enter to skip)");
        if (s.empty()) return std::nullopt;
        const auto v = parse_double(s);
        if (v && *v > 0) return v;
        std::cout << "  enter a positive number.\n";
    }
}

double ask_hours_required(const std::string& label) {
    while (true) {
        const auto v = parse_double(ask(label));
        if (v && *v > 0) return *v;
        std::cout << "  enter a positive number of hours.\n";
    }
}

int ask_id() {
    while (true) {
        const auto v = parse_int(ask("Task id"));
        if (v && *v > 0) return *v;
        std::cout << "  enter a task id (a positive number).\n";
    }
}

int require_id(const std::optional<int>& id, bool can_prompt) {
    if (id) return *id;
    if (!can_prompt) throw UsageError("missing task id");
    return ask_id();
}

// ---------------------------------------------------------------- ranking

struct Scored {
    Task   task;
    double score;
};

std::vector<Scored> rank(const std::vector<Task>& tasks,const std::vector<std::pair<int, int>>& deps, TimePoint now) {
    std::vector<Scored> out;
    std::unordered_map<int,double> scores = compute_effective_scores(tasks,deps,now);
    out.reserve(tasks.size());
    for (const Task& t : tasks) out.push_back({t, scores[t.id]});
    std::stable_sort(out.begin(), out.end(),
                     [](const Scored& a, const Scored& b) { return a.score > b.score; });
    return out;
}

// "all" is built from pending + done so it works whatever list_tasks does with "all".
std::vector<Task> fetch(Database& db, const std::string& filter) {
    if (filter != "all") return db.list_tasks(filter);
    std::vector<Task> v = db.list_tasks("pending");
    std::vector<Task> d = db.list_tasks("done");
    v.insert(v.end(), d.begin(), d.end());
    return v;
}

// ---------------------------------------------------------------- command args

struct AddArgs {
    std::optional<std::string> title, category, type, start, end, every, pattern;
    std::optional<int>         severity;
    std::optional<double>      total_hours;
};

struct ListArgs {
    std::string        filter = "pending";
    std::optional<int> n;
};

struct NextArgs {
    std::optional<int> n;
};

struct WorkArgs {
    std::optional<int>    id;
    std::optional<double> hours;
};

struct IdArgs {
    std::optional<int> id;
};

struct EditArgs {
    std::optional<int>         id;
    std::optional<std::string> title, category, type, start, end, every, pattern;
    std::optional<int>         severity;
    std::optional<double>      total_hours;
    bool                       no_repeat = false;
};

struct DepArgs {
    int id = 0;
    int prereq_id = 0;
};

// ---------------------------------------------------------------- commands

int cmd_add(const AddArgs& a, Database& db, bool can_prompt) {
    bool prompted = false;
    auto need = [&](const std::string& what) {
        if (!can_prompt) throw UsageError("missing " + what);
        prompted = true;
    };

    // Check everything the user already typed BEFORE asking for anything else,
    // so a wrong value fails immediately instead of after a few prompts.
    std::optional<Category>  category;
    std::optional<Type>      type;
    std::optional<TimePoint> start, end;
    if (a.category) category = category_or_throw(*a.category);
    if (a.type)     type     = type_or_throw(*a.type);
    if (a.start)    start    = time_or_throw(*a.start, "--start");
    if (a.end)      end      = time_or_throw(*a.end, "--end");
    if (a.pattern && !a.every) throw UsageError("--pattern requires --every");
    std::optional<int> every_days;
    if (a.every) every_days = parse_every(*a.every);
    
    Task t;

    if (a.title) t.title = trim(*a.title);
    else { need("title"); t.title = ask_nonempty("Title"); }

    if (category) t.category = *category;
    else { need("--category (acad, proj or life)"); t.category = ask_category(); }

    if (type) t.type = *type;
    else { need("--type (fixed, deadline or chill)"); t.type = ask_type(); }

    t.start_time = start;
    t.end_time   = end;

    if (t.type == Type::Fixed && !t.start_time) {
        need("--start");
        t.start_time = ask_time("Start");
    }
    if ((t.type == Type::Fixed || t.type == Type::Deadline) && !t.end_time) {
        need("--end");
        while (true) {
            const TimePoint e = ask_time(t.type == Type::Fixed ? "End" : "Deadline");
            if (!t.start_time || e > *t.start_time) {
                t.end_time = e;
                break;
            }
            std::cout << "  must be after the start time.\n";
        }
    }
    if (every_days) {
        if (t.type == Type::Chill) throw UsageError("Chill tasks cannot repeat");
        if (!t.end_time) throw UsageError("repeating tasks need --end");
        t.recurrence = make_recurrence(*every_days, a.pattern.value_or("1"), *t.end_time);
    }

    // Optional fields: only asked when we are already prompting for something else.
    if (a.severity) t.severity = *a.severity;
    else t.severity = prompted ? ask_severity() : DEFAULT_SEVERITY;

    if (a.total_hours) t.total_hours = *a.total_hours;
    else if (prompted && t.type != Type::Fixed) {
        if (const auto h = ask_hours_optional("Total hours needed")) t.total_hours = *h;
    }

    if (const auto err = validate(t)) throw UsageError(*err);

    const int id = db.add_task(t);
    std::cout << "Added task #" << id << "\n";
    return 0;
}

int cmd_list(const ListArgs& a, Database& db) {
    db.sync_recurring();
    const std::string filter = lower(a.filter);
    if (filter != "pending" && filter != "done" && filter != "all")
        throw UsageError("unknown filter '" + a.filter + "' (use pending, done or all)");

    const auto ranked = rank(fetch(db, filter),db.get_all_deps(), std::chrono::system_clock::now());
    if (ranked.empty()) {
        std::cout << "No " << filter << " tasks.\n";
        return 0;
    }
    const size_t n = a.n ? std::min(ranked.size(), static_cast<size_t>(*a.n)) : ranked.size();
    for (size_t i = 0; i < n; ++i) {
        std::cout << fmt_score(ranked[i].score, "%5.1f") << "  "
                  << task_to_line(ranked[i].task) << "\n";
        if (ranked[i].task.recurrence) {
            std::cout << "   repeats: " << format_recurrence(*ranked[i].task.recurrence) << "\n";
        }
        if (ranked[i].task.status == "pending") {
            std::vector<int> blockers;
            for (int pid : db.get_prerequisites(ranked[i].task.id)) {
                auto p = db.get_task(pid);
                if (p && p->status == "pending") blockers.push_back(pid);
            }
            if (!blockers.empty()) {
                std::cout << "   blocked by:";
                for (int pid : blockers) std::cout << " #" << pid;
                std::cout << "\n";
            }
        }
        std::cout << "\n";
    }
    return 0;
}

int cmd_next(const NextArgs& a, Database& db) {
    db.sync_recurring();
    const auto ranked = rank(db.list_tasks("pending"),db.get_all_deps(), std::chrono::system_clock::now());
    std::vector<Scored> available_tasks;
    for (const auto& s : ranked) {
        bool blocked = false;
        for (int prereq_id : db.get_prerequisites(s.task.id)) {
            auto p = db.get_task(prereq_id);
            if (p && p->status == "pending") {
                blocked = true;
                break;
            }
        }
        if (!blocked) available_tasks.push_back(s);
    }
    if (available_tasks.empty()) {
        std::cout << "Nothing pending. You're clear.\n";
        return 0;
    }
    const size_t n = std::min(available_tasks.size(), static_cast<size_t>(a.n.value_or(1)));
    for (size_t i = 0; i < n; ++i) {
        std::cout << "-> " << task_to_line(available_tasks[i].task)
                  << "\n   score: " << fmt_score(available_tasks[i].score, "%.1f") << "\n";
        if (available_tasks[i].task.recurrence) {
            std::cout << "   repeats: " << format_recurrence(*available_tasks[i].task.recurrence) << "\n";
        }
        if (i + 1 < n) std::cout << "\n";
    }
    return 0;
}

// After logging work: if the estimate has been reached, offer to finish or raise it.
void offer_completion(Database& db, Task t, bool can_prompt) {
    if (t.total_hours <= 0 || t.done_hours < t.total_hours) return;

    std::cout << "#" << t.id << " has " << t.done_hours << "h logged against an estimate of "
              << t.total_hours << "h, so it's probably done by now.\n";
    if (!can_prompt) {
        std::cout << "  Run `atlas done " << t.id << "` or raise the estimate with `atlas edit "
                  << t.id << " -T <hours>`.\n";
        return;
    }
    while (true) {
        const std::string answer =
            lower(ask("Mark it done? [y]es / [i]ncrease total hours / [n]o"));
        if (answer == "y" || answer == "yes") {
            db.mark_done(t.id);
            std::cout << "Marked #" << t.id << " done.\n";
            return;
        }
        if (answer == "i" || answer == "increase") {
            double new_total = 0;
            while (true) {
                const auto v = parse_double(ask("New total hours"));
                if (v && *v > t.done_hours) {
                    new_total = *v;
                    break;
                }
                std::cout << "  enter a number above " << t.done_hours << ".\n";
            }
            t.total_hours = new_total;
            db.update_task(t);
            std::cout << "Total for #" << t.id << " is now " << new_total << "h.\n";
            return;
        }
        if (answer == "n" || answer == "no" || answer.empty()) return;
        std::cout << "  please answer y, i or n.\n";
    }
}

int cmd_work(const WorkArgs& w, Database& db, bool can_prompt) {
    const int id = require_id(w.id, can_prompt);

    double hours = 0;
    if (w.hours) hours = *w.hours;
    else if (can_prompt) hours = ask_hours_required("Hours worked");
    else throw UsageError("missing hours");

    if (!db.get_task(id)) {
        std::cerr << "atlas work: No task with id #" << id << "\n";
        return 1;
    }
    db.log_work(id, hours);

    const auto t = db.get_task(id);
    std::cout << "Logged " << hours << "h on #" << id;
    if (t && t->total_hours > 0) std::cout << " (" << t->done_hours << "/" << t->total_hours << "h)";
    std::cout << "\n";
    if (t) offer_completion(db, *t, can_prompt);
    return 0;
}

int cmd_done(const IdArgs& a, Database& db, bool can_prompt) {
    const int id = require_id(a.id, can_prompt);
    if (db.mark_done(id)) {
        std::cout << "Marked #" << id << " done.\n";
        return 0;
    }
    std::cerr << "atlas done: No task with id #" << id << "\n";
    return 1;
}

int cmd_delete(const IdArgs& a, Database& db, bool can_prompt) {
    const int id = require_id(a.id, can_prompt);
    if (db.delete_task(id)) {
        std::cout << "Deleted #" << id << "\n";
        return 0;
    }
    std::cerr << "atlas delete: No task with id #" << id << "\n";
    return 1;
}

int cmd_edit(const EditArgs& a, Database& db, bool can_prompt) {
    if (!a.title && !a.category && !a.type && !a.severity && !a.start && !a.end && !a.total_hours && !a.every && !a.pattern && !a.no_repeat)
        throw UsageError("nothing to change (use --title, -c, -t, -s, --start, --end, -T, -e, -p, --no-repeat)");
    const int id = require_id(a.id, can_prompt);
    const auto cur = db.get_task(id);
    if (!cur) {
        std::cerr << "atlas edit: No task with id #" << id << "\n";
        return 1;
    }

    Task t = *cur;
    if (a.title)       t.title = trim(*a.title);
    if (a.category)    t.category = category_or_throw(*a.category);
    if (a.type)        t.type = type_or_throw(*a.type);
    if (a.severity)    t.severity = *a.severity;
    if (a.start)       t.start_time = time_or_throw(*a.start, "--start");
    if (a.end)         t.end_time = time_or_throw(*a.end, "--end");
    if (a.total_hours) t.total_hours = *a.total_hours;
    if (a.no_repeat) {
        if (a.every || a.pattern) throw UsageError("cannot combine --no-repeat with --every or --pattern");
        t.recurrence = std::nullopt;
    }   else if (a.every || a.pattern) {
        if (!t.end_time) throw UsageError("repeating tasks need --end");
        int freq = a.every ? parse_every(*a.every) : (t.recurrence ? t.recurrence->frequency : throw UsageError("--pattern requires --every on a non-repeating task"));
        std::string mask = a.pattern ? *a.pattern : (t.recurrence ? unpack_pattern(t.recurrence->pattern, t.recurrence->frequency) : "1");
        t.recurrence = make_recurrence(freq, mask, *t.end_time);
    }   else if (t.recurrence && a.end && t.end_time) {
            t.recurrence->anchor = local_day_number(to_epoch(*t.end_time));
    }

    if (const auto err = validate(t)) throw UsageError(*err);

    if (!db.update_task(t)) {
        std::cerr << "atlas edit: No task with id #" << id << "\n";
        return 1;
    }
    std::cout << "Updated #" << id << "\n";
    return 0;
}

int cmd_dep_add(const DepArgs& a, Database& db) {
    if (a.id == a.prereq_id)
        throw UsageError("a task cannot depend on itself");
    if (!db.get_task(a.id)) {
        std::cerr << "atlas dep: No task with id #" << a.id << "\n";
        return 1;
    }
    if (!db.get_task(a.prereq_id)) {
        std::cerr << "atlas dep: No task with id #" << a.prereq_id << "\n";
        return 1;
    }
    if (!db.add_dep(a.id, a.prereq_id))
        throw UsageError("dependency already exists or creates a cycle");

    std::cout << "#" << a.id << " now depends on #" << a.prereq_id << "\n";
    return 0;
}

int cmd_dep_rm(const DepArgs& a, Database& db) {
    if (!db.remove_dep(a.id, a.prereq_id)) {
        std::cerr << "atlas dep: No dependency #" << a.id << " -> #" << a.prereq_id << "\n";
        return 1;
    }
    std::cout << "Removed dependency #" << a.id << " -> #" << a.prereq_id << "\n";
    return 0;
}
// ---------------------------------------------------------------- help

void print_help() {
    std::cout <<
        "ATLAS - A Tiny Little Assistant System\n"
        "\n"
        "Commands (short alias in brackets):\n"
        "  add [a]          add \"<title>\" -c <acad|proj|life> -t <fixed|deadline|chill> -s <1-5>\n"
        "                       [--start <time>] [--end <time>] [-T <total hours>] [-e <n>[d|w|m]] [-p <mask>]\n"   
        "  list [l]         list [pending|done|all] [-n <lines>]     ranked by score\n"
        "  next [n]         next [-n <lines>]                        what to do now\n"
        "  work [w]         work <id> <hours>                        log hours on a task\n"
        "  done [f]         done <id>\n"
        "  edit [e]         edit <id> [--title ..] [-c ..] [-t ..] [-s ..]\n"
        "                       [--start ..] [--end ..] [-T ..] [-e ..] [-p ..] [--no-repeat]\n"
        "  delete [d]       delete <id>\n"
        "  dependency [dep] dep add <id> <depends-on-id>\n"
        "                   dep rm <id> <depends-on-id>\n"
        "\n"
        "Time:      YYYY-MM-DD or \"YYYY-MM-DD HH:MM\"\n"
        "Severity:  1 = most important, 5 = least (default 2)\n"
        "Type 'cancel' at a prompt to abort.\n"
        "Run `atlas <command> --help` for details, or `atlas` alone for the interactive shell.\n"
        "Inside the shell: help, exit.\n";
}

// ---------------------------------------------------------------- one command line

Outcome run_line(const std::vector<std::string>& tokens, Database& db, bool can_prompt) {
    CLI::App app{"ATLAS - A Tiny Little Assistant System", "atlas"};
    app.require_subcommand(1);

    int rc = 0;
    std::string cmd;   // which command is running, for error prefixes

    AddArgs add;
    auto* s_add = app.add_subcommand("add", "Add a task")->alias("a");
    s_add->add_option("title", add.title, "Task title (quote it)");
    s_add->add_option("-c,--category", add.category, "acad | proj | life");
    s_add->add_option("-t,--type", add.type, "fixed | deadline | chill");
    s_add->add_option("-s,--severity", add.severity, "1 (most important) to 5")->check(CLI::Range(1, 5));
    s_add->add_option("--start", add.start, "Start time (Fixed only): YYYY-MM-DD[ HH:MM]");
    s_add->add_option("--end", add.end, "End time / deadline: YYYY-MM-DD[ HH:MM]");
    s_add->add_option("-T,--total_hours,--hours", add.total_hours, "Estimated total hours of work")->check(CLI::PositiveNumber);
    s_add->add_option("-e,--every", add.every, "Repeat interval: <n>[d|w|m] (e.g. 3d, 2w, 1m)");
    s_add->add_option("-p,--pattern", add.pattern, "Bitmask of active days within cycle (e.g. 1010100)");
    s_add->callback([&] { cmd = "add"; rc = cmd_add(add, db, can_prompt); });

    ListArgs list;
    auto* s_list = app.add_subcommand("list", "List tasks, best score first")->alias("l");
    s_list->add_option("filter", list.filter, "pending (default) | done | all");
    s_list->add_option("-n,--lines", list.n, "Show at most this many tasks")->check(CLI::PositiveNumber);
    s_list->callback([&] { cmd = "list"; rc = cmd_list(list, db); });

    NextArgs next;
    auto* s_next = app.add_subcommand("next", "Show what to do next")->alias("n");
    s_next->add_option("-n,--lines", next.n, "How many tasks to show (default 1)")->check(CLI::PositiveNumber);
    s_next->callback([&] { cmd = "next"; rc = cmd_next(next, db); });

    WorkArgs work;
    auto* s_work = app.add_subcommand("work", "Log hours worked on a task")->alias("w");
    s_work->add_option("id", work.id, "Task id")->check(CLI::PositiveNumber);
    s_work->add_option("hours", work.hours, "Hours worked")->check(CLI::PositiveNumber);
    s_work->callback([&] { cmd = "work"; rc = cmd_work(work, db, can_prompt); });

    IdArgs done;
    auto* s_done = app.add_subcommand("done", "Mark a task done")->alias("f");
    s_done->add_option("id", done.id, "Task id")->check(CLI::PositiveNumber);
    s_done->callback([&] { cmd = "done"; rc = cmd_done(done, db, can_prompt); });

    EditArgs edit;
    auto* s_edit = app.add_subcommand("edit", "Change fields of a task")->alias("e");
    s_edit->add_option("id", edit.id, "Task id")->check(CLI::PositiveNumber);
    s_edit->add_option("--title", edit.title, "New title");
    s_edit->add_option("-c,--category", edit.category, "acad | proj | life");
    s_edit->add_option("-t,--type", edit.type, "fixed | deadline | chill");
    s_edit->add_option("-s,--severity", edit.severity, "1 (most important) to 5")->check(CLI::Range(1, 5));
    s_edit->add_option("--start", edit.start, "Start time: YYYY-MM-DD[ HH:MM]");
    s_edit->add_option("--end", edit.end, "End time / deadline: YYYY-MM-DD[ HH:MM]");
    s_edit->add_option("-T,--total_hours,--hours", edit.total_hours, "Estimated total hours")->check(CLI::PositiveNumber);
    s_edit->add_option("-e,--every", edit.every, "Repeat interval: <n>[d|w|m]");
    s_edit->add_option("-p,--pattern", edit.pattern, "Bitmask of active days within cycle");
    s_edit->add_flag("--no-repeat", edit.no_repeat, "Remove recurrence from task");
    s_edit->callback([&] { cmd = "edit"; rc = cmd_edit(edit, db, can_prompt); });

    IdArgs del;
    auto* s_del = app.add_subcommand("delete", "Delete a task for good")->alias("d");
    s_del->add_option("id", del.id, "Task id")->check(CLI::PositiveNumber);
    s_del->callback([&] { cmd = "delete"; rc = cmd_delete(del, db, can_prompt); });
   
    DepArgs dep_add, dep_rm;
    auto* s_dep = app.add_subcommand("dependency", "Manage task dependencies")->alias("dep");
    s_dep->require_subcommand(1);
    auto* s_dep_add = s_dep->add_subcommand("add", "Make <id> depend on <depends-on-id>");
    s_dep_add->add_option("id", dep_add.id, "Blocked task id")->required()->check(CLI::PositiveNumber);
    s_dep_add->add_option("depends-on-id", dep_add.prereq_id, "Prerequisite task id")->required()->check(CLI::PositiveNumber);
    s_dep_add->callback([&] { cmd = "dependency"; rc = cmd_dep_add(dep_add, db); });

    auto* s_dep_rm = s_dep->add_subcommand("rm", "Remove a dependency");
    s_dep_rm->add_option("id", dep_rm.id, "Blocked task id")->required()->check(CLI::PositiveNumber);
    s_dep_rm->add_option("depends-on-id", dep_rm.prereq_id, "Prerequisite task id")->required()->check(CLI::PositiveNumber);
    s_dep_rm->callback([&] { cmd = "dependency"; rc = cmd_dep_rm(dep_rm, db); });

    std::vector<const char*> argv{"atlas"};
    for (const std::string& s : tokens) argv.push_back(s.c_str());

    try {
        app.parse(static_cast<int>(argv.size()), argv.data());
        return {rc, false};
    } catch (const CLI::ParseError& e) {
        const int code = app.exit(e);          // prints CLI11's message (or --help text)
        return {code != 0 ? 1 : 0, code != 0};
    } catch (const UsageError& e) {
        std::cerr << "atlas" << (cmd.empty() ? "" : " " + cmd) << ": " << e.what() << "\n";
        return {1, false};
    } catch (const Cancelled&) {
        std::cerr << "Cancelled.\n";
        return {1, false};
    }
}

// ---------------------------------------------------------------- interactive shell

int run_shell(Database& db) {
    std::cout << "ATLAS interactive shell. Type 'help' for commands, 'exit' to quit.\n";
    std::string line;
    while (true) {
        std::cout << "atlas> " << std::flush;
        if (!std::getline(std::cin, line)) {
            std::cout << "\n";
            break;
        }

        std::vector<std::string> tokens;
        try {
            tokens = tokenize(line);
        } catch (const UsageError& e) {
            std::cerr << "atlas: " << e.what() << "\n";
            continue;
        }
        if (tokens.empty()) continue;

        const std::string first = lower(tokens[0]);
        if (first == "exit" || first == "quit" || first == "q") break;
        if (first == "help" || first == "?") {
            print_help();
            continue;
        }
        if (first == "atlas") tokens.erase(tokens.begin());   // allow a leading "atlas"
        if (tokens.empty()) continue;

        try {
            const Outcome o = run_line(tokens, db, /*can_prompt=*/true);
            if (o.open_shell) std::cerr << "(type 'help' for the command list)\n";
        } catch (const std::exception& e) {
            std::cerr << "atlas error: " << e.what() << "\n";
        }
    }
    return 0;
}

} // namespace

// ---------------------------------------------------------------- entry point

int run_cli(int argc, char** argv, Database& db) {
    const bool tty = stdin_is_tty();

    if (argc < 2) {
        if (!tty) {                    // piped / scripted: no shell to open
            print_help();
            return 1;
        }
        return run_shell(db);
    }

    const std::vector<std::string> tokens(argv + 1, argv + argc);
    const Outcome o = run_line(tokens, db, tty);

    if (o.open_shell && tty) {         // usage error: show help, then open the shell anyway
        std::cout << "\n";
        print_help();
        std::cout << "\n";
        return run_shell(db);
    }
    return o.code;
}
