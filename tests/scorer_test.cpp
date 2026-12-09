#include "task.h"
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

using namespace std::chrono;

int main() {
    const TimePoint now = system_clock::now();
    const std::vector<float> days = {14, 7, 3, 2, 1, 0.5, 3.0/24.0 ,1.0/24.0 };

    auto print_header = [&](const std::string& title) {
        std::cout << "\n" << std::left << std::setw(24) << title;
        for (float d : days) std::cout << std::right << std::setw(7) << d << "d";
        std::cout << "\n" << std::string(64, '-') << "\n";
        };

    auto eval = [&](const std::string& label, Category cat, Type type, int sev, double done, double total) {
        std::cout << std::left << std::setw(24) << label;
        for (float d : days) {
            Task t;
            t.category = cat;
            t.type = type;
            t.severity = sev;
            t.done_hours = done;
            t.total_hours = total;

            if (type == Type::Chill) {
                t.created_at = now - hours(int(24 * d));
            }
            else {
                // 30-day total window so progress p scales cleanly with days left
                t.created_at = now - hours(int(24 * (30 - d)));
                t.end_time = now + hours(int(24 * d));
            }
            std::cout << std::right << std::setw(8) << CalcScore(t, now);
        }
        std::cout << "\n";
        };

    std::cout << std::fixed << std::setprecision(2);

    // 1. Deadline & Chill across work ratios (0%, 50%, 80% of 10h)
    print_header("Deadline Acad (sev=1)");
    eval("0 / 10h  (0%)", Category::Academic, Type::Deadline, 1, 0.0, 10.0);
    eval("5 / 10h  (50%)", Category::Academic, Type::Deadline, 1, 5.0, 10.0);
    eval("8 / 10h  (80%)", Category::Academic, Type::Deadline, 1, 8.0, 10.0);

    print_header("Deadline Proj (sev=1)");
    eval("0 / 10h  (0%)", Category::Projects, Type::Deadline, 1, 0.0, 10.0);
    eval("5 / 10h  (50%)", Category::Projects, Type::Deadline, 1, 5.0, 10.0);
    eval("8 / 10h  (80%)", Category::Projects, Type::Deadline, 1, 8.0, 10.0);

    print_header("Deadline Life (sev=1)");
    eval("0 / 10h  (0%)", Category::Life, Type::Deadline, 1, 0.0, 10.0);
    eval("5 / 10h  (50%)", Category::Life, Type::Deadline, 1, 5.0, 10.0);

    print_header("Chill Proj (age, sev=1)");
    eval("0h worked", Category::Projects, Type::Chill, 1, 0.0, 10.0);
    eval("5h worked", Category::Projects, Type::Chill, 1, 5.0, 10.0);
    eval("15h worked", Category::Projects, Type::Chill, 1, 15.0, 10.0);

    // 2. Quick check on Fixed windows & Overdue clamp
    std::cout << "\nEdge Checks\n" << std::string(64, '-') << "\n";
    auto check_one = [&](const std::string& label, Task t) {
        std::cout << std::left << std::setw(24) << label
            << std::right << std::setw(8) << CalcScore(t, now) << "\n";
        };

    Task fixed_far;
    fixed_far.category = Category::Academic;
    fixed_far.type = Type::Fixed;
    fixed_far.severity = 1;
    fixed_far.start_time = now + minutes(45);
    fixed_far.end_time = now + minutes(105);
    check_one("Fixed Acad (in 45m)", fixed_far);

    Task fixed_soon = fixed_far;
    fixed_soon.start_time = now + minutes(15);
    check_one("Fixed Acad (in 15m)", fixed_soon);

    Task fixed_proj = fixed_soon;
    fixed_proj.category = Category::Projects;
    check_one("Fixed Proj (in 15m)", fixed_proj);

    Task overdue;
    overdue.category = Category::Academic;
    overdue.type = Type::Deadline;
    overdue.severity = 1;
    overdue.created_at = now - hours(24 * 10);
    overdue.end_time = now - hours(1);
    overdue.total_hours = 10.0;
    check_one("Overdue Acad (sev=1)", overdue);
}