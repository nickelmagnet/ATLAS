#include <task.h>
#include <cmath>

namespace {
	constexpr double MIN_FIXED = 70.0;
	constexpr double MAX_SCORE = 100.0;
	constexpr double proj_fix_diff = 5.0;
	constexpr double life_fix_diff = 5.0;
	constexpr double proj_base = 25.0;
	constexpr double acad_base = 20.0;
	constexpr double chill_diff = 5.0;
	constexpr Timepoint prep_time = std::chrono::minutes(20);
}

//start,end,workcnt,severity,type,category

double CalcScore(const Task& t, TimePoint now) {
	if (t.type == Type::Fixed) {
		if (now + prep_time > t.start_time )
		{
			if(t.category == Category::Academic)
				d = 0;
			else if(t.category == Category::Projects)
				d = proj_fix_diff;
			else if(t.category == Category::Life)
				d = life_fix_diff;
			return MIN_FIXED + (MAX_SCORE-MIN_FIXED)*std::exp(-(t.severity-1)/5) - d;
		}
	}
	else if (t.type == Type::Repeating) {
		// Implementation for repeating tasks
	}
	else if (t.type == Type::Deadline) {
		// Implementation for deadline tasks
	}
	else if (t.type == Type::Chill) {
		// Implementation for chill tasks
	}
	return 0.0;
}