# Planning Document
---
## Current target

For first version of the project, it would be a simple CLI tool where user will type a command and the arguements,
need to be explicitly given as: cateogry, deadline, or maybe time of event(if its fixed).
Then it will have a scoring mechanism to rank the events based on the arguments given by the user.
and give the best possible event to do.

-1. Dependencies (Build First)
Table (task_deps): task_id (blocked) and depends_on_id (prerequisite), with ON DELETE CASCADE.

Cycle Guard: Run a quick DFS from depends_on_id before inserting an edge; reject if it reaches task_id.

Commands & Views:

atlas dep add <id> <prereq_id> / atlas dep rm <id> <prereq_id>

list shows all tasks normally; next filters out tasks that still have any pending prerequisite.

Score Propagation: If a blocked parent has a higher score than its prerequisite (effective_score(prereq) = max(own_score, parent_scores...)), pull the prerequisite's score up to match so you actually work on what's blocking it.

2. Repeating Tasks (Build Second)
Table (recurrence): task_id (PK), cycle_days, pattern_mask (e.g. "1010100"), and anchor_day.

Flags: --every <days> and --pattern <mask> on add (for Deadline or Fixed tasks; mask defaults to all 1s).

Roll-Forward (sync_recurring): On startup, any recurring task with end_time <= now steps forward day-by-day to the next '1' in pattern_mask until end_time > now, resetting status = 'pending' and done_hours = 0 on that same task_id. then do similar for repeating events

---

## FUTURE PLANS

- Add GUI interface
- Add multi device support
- Add integrations with calender / clock for alarms reminders etc
- Add a auto fetching of few events from API's or multiple plaforms, maybe mail/social media etc.
- Do few autonomous tasks like downloading some content from web, making drafts of emails and so on.
