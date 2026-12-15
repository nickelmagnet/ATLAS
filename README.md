# ATLAS

**A Tiny Little Assistant System** — a fast, local-first CLI task manager in C++20 that tells you what to actually work on next instead of letting overdue tasks rot at the bottom of a list.

No cloud sync (yet), a single binary and a local `atlas.db`.

## Features

- **Priority Engine™:** Every task is scored from its type (`fixed`, `deadline`, `chill`),
  category (`acad`, `proj`, `life`), severity (`1`-`5`) and hours logged. Hours are a real
  number, so 20 minutes counts as `0.33`. No manual sorting, no vibes-based prioritisation.

- **Dependency Awareness:** Tell ATLAS that task 2 needs task 1 (`dep add 2 1`) and the
  prerequisite inherits the urgency of whatever it's blocking. `atlas next` then tells you
  to do the boring prerequisite first, because it has been promoted.

- **Bit-Packed Recurrence:** Repeat anything on any day cycle (`-e 1w -p 1010100`) with the
  schedule stored as a bitmask, for no good reason other than that it's fun. Expired
  repeating tasks roll forward in place on their own.

- **Two Modes of Operation:** Run one-liners straight from your terminal, or launch `atlas`
  with no arguments for an interactive shell. Both do the same things. Pick based on mood.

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
atlas next               # next highest-priority unblocked tasks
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
| `dependency add\|rm <id> <prereq-id>` | `dep` | Add or remove a task dependency |
