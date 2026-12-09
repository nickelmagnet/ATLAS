# Planning Document
---
## Current target

For first version of the project, it would be a simple CLI tool where user will type a command and the arguements,
need to be explicitly given as: cateogry, deadline, or maybe time of event(if its fixed).
Then it will have a scoring mechanism to rank the events based on the arguments given by the user.
and give the best possible event to do.

- modify db
- modify cli
- put so score is calc for next
- something of depending tasks
- then do similar for repeating events

---

# ATLAS — CLI Specification (v0.1)

## 1. Global Conventions
* **Invocation:** `atlas <command> [args] [flags]`
* **Exit Codes:**
  * `0`: Success
  * `1`: CLI syntax / validation error / missing ID
  * `2`: SQLite execution / constraint error
* **Accepted Time Formats (`--start`, `--end`):**
  * Relative offsets from `now`: `+30m`, `+2h`, `+3d`, `+1w`
  * Keywords: `today` (23:59:59 local), `tomorrow` (23:59:59 local)
  * ISO local date/datetime: `YYYY-MM-DD` (defaults to `23:59:59`) or `YYYY-MM-DDTHH:MM`
* **Enum Normalization:** CLI accepts lowercase/mixed case (`academic`, `projects`, `life`, `fixed`, `deadline`, `chill`) and normalizes to canonical DB strings (`Academic`, `Projects`, `Life`, `Fixed`, `Deadline`, `Chill`).

---

## 2. Subcommand Contracts

### `atlas init`
* **Input:** None (optional `--db <path>`, defaults to `~/.atlas/atlas.db`).
* **Validation:** Parent directory exists or can be created.
* **DB / State:** Opens DB, sets `PRAGMA journal_mode = WAL;`, runs `CREATE TABLE IF NOT EXISTS tasks (...)`.
* **Output:** `Initialized ATLAS database at <path>` → exit `0`.

---

### `atlas add "<title>" [flags]` *(alias: `a`)*
* **Input:**
  * Positional: `<title>` (required, non-empty string)
  * `--cat <Academic|Projects|Life>` (default: `Projects`)
  * `--type <Fixed|Deadline|Chill>` (default: `Chill`; auto-inferred as `Deadline` if `--end` is provided without `--type` or `--start`)
  * `--sev <1..5>` (default: `3`)
  * `--hours <total_hours>` (optional `REAL > 0`; `NULL` if omitted)
  * `--start <time>` (required if `--type Fixed`, otherwise `NULL`)
  * `--end <time>` (required if `--type Fixed` or `--type Deadline`, otherwise `NULL`)
* **Validation:**
  * Empty `title`, invalid `--cat`/`--type`, or `--sev` outside `1..5` → `stderr`, exit `1`.
  * `--hours` provided and `<= 0` → `stderr`, exit `1`.
  * `type == Fixed` without both `--start` and `--end`, or `end_time <= start_time` → `stderr`, exit `1`.
  * `type == Deadline` without `--end`, or `--start` provided on a `Deadline`/`Chill` task → `stderr`, exit `1`.
* **DB / State:** Sets `created_at = now_epoch_seconds` in C++; inserts row into `tasks` (`status = 'pending'`, `done_hours = 0`, `work_count = 0`).
* **Output:** `Added #<id>: <title> [<category> | <type> | sev:<severity>]` → exit `0`.

---

### `atlas work <id> [hours]` *(alias: `w`)*
* **Input:**
  * Positional: `<id>` (required integer)
  * Positional (optional): `[hours]` (`REAL > 0`, defaults to `0.5` if omitted)
* **Validation:**
  * `<id>` does not exist in `tasks` → `stderr`, exit `1`.
  * `hours <= 0` → `stderr`, exit `1`.
  * `status == 'done'` → `stderr` (`Task #<id> is already done`), exit `1`.
* **DB / State:**
  * `done_hours += hours`
  * `work_count += 1`
  * Never auto-changes `status` (even if `done_hours > total_hours`).
* **Output:**
  * If `total_hours` set: `Logged <hours>h on #<id> (<done_hours>/<total_hours>h, sessions: <work_count>)` → exit `0`.
  * If `total_hours` is `NULL`: `Logged <hours>h on #<id> (total: <done_hours>h, sessions: <work_count>)` → exit `0`.

---

### `atlas done <id>` *(alias: `d`)*
* **Input:** `<id>` (required integer).
* **Validation:** `<id>` does not exist in `tasks` → `stderr`, exit `1`.
* **DB / State:** Sets `status = 'done'` (leaves `done_hours` and `work_count` untouched so actual logged effort stays accurate).
* **Output:** `Completed #<id>: <title>` → exit `0`.

---

### `atlas edit <id> [flags]` *(alias: `e`)*
* **Input:** `<id>` + at least one modification flag:
  * `--title "<text>"`
  * `--cat <Academic|Projects|Life>`
  * `--type <Fixed|Deadline|Chill>`
  * `--sev <1..5>`
  * `--hours <REAL | none>` (`none` resets `total_hours` to `NULL`)
  * `--done-hours <REAL >= 0>`
  * `--start <time | none>`
  * `--end <time | none>`
  * `--status <pending|done>`
* **Validation:**
  * `<id>` does not exist or no modification flags passed → `stderr`, exit `1`.
  * Post-edit state violates `Fixed`/`Deadline`/`Chill` time rules or DB `CHECK` bounds → `stderr`, exit `1`.
* **DB / State:** Updates specified columns on row `<id>`.
* **Output:** `Updated #<id>: <title>` → exit `0`.

---

### `atlas list [flags]` *(alias: `ls`)*
* **Input (all optional):**
  * `--all`: Include `status = 'done'` tasks (default: `status = 'pending'` only).
  * `--cat <Academic|Projects|Life>`: Filter by category.
  * `--type <Fixed|Deadline|Chill>`: Filter by type.
* **DB / State:** Queries matching tasks, computes urgency scores in `scorer.cpp`, sorts descending by score.
* **Output:** Table `ID | CAT | TYPE | SEV | PROGRESS | END | SCORE | TITLE` (`PROGRESS` shows `<done>/<total>h` or `<done>h` if `total_hours` is `NULL`), or `No tasks found.` → exit `0`.

---

### `atlas next [--count <N>]` *(alias: `n`)*
* **Input:** Optional `--count <N>` (integer `>= 1`, default `1`).
* **Validation:** `N < 1` → `stderr`, exit `1`.
* **DB / State:** Filters `status = 'pending'`, sorts by computed urgency score descending, takes top `N`.
* **Output:** Top `N` tasks (or `No pending tasks.`) → exit `0`.

---

### `atlas delete <id>` *(alias: `rm`)*
* **Input:** `<id>` (required integer).
* **Validation:** `<id>` does not exist → `stderr`, exit `1`.
* **DB / State:** Deletes row `<id>` from `tasks`.
* **Output:** `Deleted #<id>: <title>` → exit `0`.

---

### `atlas help [command]` *(alias: `-h`, `--help`)*
* **Input:** Optional subcommand name.
* **Validation:** Unknown command name → `stderr`, exit `1`.
* **DB / State:** None.
* **Output:** Global usage or single-command flag reference to `stdout` → exit `0`.

--- 

## FUTURE PLANS

- Add GUI interface
- Add multi device support
- Add integrations with calender / clock for alarms reminders etc
- Add a auto fetching of few events from API's or multiple plaforms, maybe mail/social media etc.
- Do few autonomous tasks like downloading some content from web, making drafts of emails and so on.