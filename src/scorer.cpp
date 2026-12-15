#include "task.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_set>

namespace {
	// Fixed
	constexpr double MIN_FIXED = 70.0;
	constexpr double MAX_SCORE = 100.0;
	constexpr double PROJ_DIFF = 5.0;
	constexpr double LIFE_DIFF = 5.0;
	constexpr std::chrono::minutes PREP_TIME{ 20 };
	// Deadline
	constexpr double MAX_ACAD = 95.0;
	constexpr double MAX_PROJ = 85.0;
	constexpr double PROJ_BASE = 25.0;
	constexpr double ACAD_BASE = 20.0;
	//Chill
	constexpr double CHILL_DIFF = 5.0;
	constexpr double CHILL_RISE_DAYS = 30.0;

	constexpr double SHIFT = 0.5;
	constexpr double ACAD_SHIFT = 0.5;

	using Days = std::chrono::duration<double, std::ratio<86400>>;

	// signed days from a to b (positive if b is later)
	double days_between(TimePoint a, TimePoint b) {
		return std::chrono::duration_cast<Days>(b - a).count();
	}
}

double CalcScore(const Task& t, TimePoint now) {
	const double sev = std::clamp(t.severity, 1, 5);  // 1 = most important, 5 = least
	const double lvl = sev - 1.0;                      // 0 for the most important

	if (t.type == Type::Fixed) {
		if (!t.start_time || !t.end_time) return 0.0;
		if (now + PREP_TIME <= *t.start_time || now >= *t.end_time) return 0.0;

		double d = 0.0;
		switch (t.category) {
		case Category::Academic: d = 0.0;       break;
		case Category::Projects: d = PROJ_DIFF; break;
		case Category::Life:     d = LIFE_DIFF; break;
		}
		return MIN_FIXED + (MAX_SCORE - MIN_FIXED) * std::exp(-lvl / 5.0) - d;
	}

	if (t.type == Type::Deadline) {
		if (!t.end_time) return 0.0;
		const double days_left = days_between(now, *t.end_time);
		double w = 0.0;
		if(t.total_hours > 0.0) w = std::clamp(t.done_hours / t.total_hours, 0.0, 0.9);
		const double multiplier = 1/ (1.0 - w);
		const double days_eff = days_left * multiplier;

		double base = 0.0, top = 0.0;
		switch (t.category) {
		case Category::Academic: base = ACAD_BASE - lvl; top = MAX_ACAD - lvl;              break;
		case Category::Projects: base = PROJ_BASE - lvl; top = MAX_PROJ - lvl;              break;
		case Category::Life:     base = 0.0;             top = MAX_PROJ - CHILL_DIFF - lvl; break;
		}

		if (days_left <= 0.0) return top;   // overdue = top of its own range

		if (t.category == Category::Academic) {
			const double lead = 7.0 / (sev * sev);
			return base + (top - base) / (1.0 + std::exp(-2.0 * (1.0 - (days_eff) / lead)));
		}

		TimePoint cycle_start = t.created_at;
		if (t.recurrence) {
			TimePoint prev_end = *t.end_time;
			const auto& r = *t.recurrence;
			do {
				prev_end -= std::chrono::hours{24};
			} while (!r.is_active_day(local_day_number(to_epoch(prev_end)) - r.anchor));
			cycle_start = std::max(t.created_at, prev_end);
		}

		const double span = days_between(cycle_start, *t.end_time);
		if (span <= 0.0) return top;
		const double p = std::clamp(days_between(cycle_start, now) / span, 0.0, 1.0);
		const double p_eff = std::clamp(1 - (1 - p) * multiplier, 0.0, 1.0);

		if (t.category == Category::Projects)
			return base + (top - base) * (1.0 - std::exp(-2.0 * p_eff / sev));
		return base + (top - base) * p;     // Life
	}

	if (t.type == Type::Chill) {
		double base = 0.0, top = 0.0;
		switch (t.category) {
		case Category::Academic: base = ACAD_BASE - CHILL_DIFF -lvl; top = MAX_PROJ - 2*CHILL_DIFF - lvl;     break;
		case Category::Projects: base = PROJ_BASE -CHILL_DIFF - lvl; top = MAX_PROJ - CHILL_DIFF - lvl;     break;
		case Category::Life:     base = 0.0;             top = MAX_PROJ - 2*CHILL_DIFF - lvl; break;
		}
		const double age = std::clamp(days_between(t.created_at, now), 0.0, 1e9);
		const double age_eff = std::max(0.0, age - t.done_hours * SHIFT);
		return base + (top - base) * (1.0 - std::exp(-2.0 * age_eff / (sev * CHILL_RISE_DAYS)));
	}

	return 0.0;
}

std::unordered_map<int, double> compute_effective_scores(const std::vector<Task>& tasks, const std::vector<std::pair<int, int>>& deps,TimePoint now)
{
    std::unordered_map<int, double> scores;
    std::unordered_set<int> pending;

    for (const auto& t : tasks) {
        scores[t.id] = CalcScore(t, now);
        if (t.status == "pending") {
            pending.insert(t.id);
        }
    }

    bool changed = true;
    while (changed) {
        changed = false;
        for (const auto& [task, dep] : deps) {
            if (!pending.count(task) || !pending.count(dep)) continue;
            if (scores[task] > scores[dep]) {
                scores[dep] = scores[task];
                changed = true;
            }
        }
    }

    return scores;
}
