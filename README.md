# ATLAS

**A Tiny Little Assistant System** — a fast, local-first CLI task manager in C++20 that tells you what to actually work on next instead of letting overdue tasks rot at the bottom of a list.

No cloud sync (yet), a single binary and a local `atlas.db`.

## What it does

- **Priority math, not manual sorting:** Tasks are scored automatically based on type (`fixed`, `deadline`, `chill`), category (`acad`, `proj`, `life`), severity (`1`–`5`), and hours logged(its a real number to account for minutes/seconds too).
- **Smart dependencies:** If a high-priority task is blocked by something else (`dep add 2 1`), the prerequisite inherits the urgent score so `atlas next` tells you to do the dependency first.
- **Bit-packed recurring tasks:** Repeat anything on an arbitrary day cycle (`-e 1w -p 1010100`). Expired tasks roll forward in place on startup.
- **One-line or interactive:** Run commands directly from your terminal or launch `atlas` with no arguments for an interactive shell.

## Quick start

```bash
# Add tasks (short aliases work too: a, l, n, w, f, e, d, dep)
atlas add "sm academic task" -c acad -t deadline -s 1 --end "2026-12-20 18:00" -T 4
atlas add "gym probably" -c life -t fixed -s 2 --start "2026-12-16 06:00" --end "2026-12-16 06:45" -e 1w -p 1010100
atlas add "a CHORE" -c life -t chill -s 4

# Wire up dependencies & log work
atlas dep add 2 1        # task #2 depends on #1
atlas work 1 1.5         # log 1.5 hours on #1
atlas done 1             # mark #1 done

# See what matters
atlas next               # the single highest-priority unblocked task
atlas list               # everything pending, ranked by score
```

## Build

Requires a **C++20** compiler, **CMake**, **SQLite3**, and **CLI11** (configured via `vcpkg` manifest mode).

```bash
cmake -B <build_dir> -DCMAKE_TOOLCHAIN_FILE=/path/to/vcpkg/scripts/buildsystems/vcpkg.cmake
cmake --build <build_dir>
```

## Commands

| Command | Alias | What it does |
| :--- | :---: | :--- |
| `add "<title>" -c <cat> -t <type> ...` | `a` | Create a task (`-e` and `-p` for repeating tasks) |
| `list [pending\|done\|all] [-n <num>]` | `l` | Show tasks ranked by urgency score |
| `next [-n <num>]` | `n` | Show the top unblocked task(s) to do right now |
| `work <id> <hours>` | `w` | Log hours worked against your estimate |
| `done <id>` | `f` | Mark a task complete |
| `edit <id> [flags] [--no-repeat]` | `e` | Update fields or strip recurrence |
| `delete <id>` | `d` | Delete a task permanently |
| `dep add\|rm <id> <prereq-id>` | `dependency` | Add or remove a task dependency |
