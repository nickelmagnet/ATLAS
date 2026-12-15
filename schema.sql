CREATE TABLE IF NOT EXISTS tasks (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    title       TEXT NOT NULL,
    status      TEXT DEFAULT 'pending',
    category    TEXT NOT NULL
                CHECK (category IN ('Academic', 'Projects', 'Life')),
    type        TEXT NOT NULL
                CHECK (type IN ('Fixed', 'Deadline', 'Chill')),
    severity    INTEGER NOT NULL DEFAULT 2
                CHECK (severity BETWEEN 1 AND 5),

    start_time  INTEGER,   -- epoch seconds, NULL if not applicable
    end_time    INTEGER,   -- epoch seconds; the deadline for Deadline tasks

    total_hours REAL CHECK (total_hours IS NULL OR total_hours > 0),
    done_hours  REAL NOT NULL DEFAULT 0 CHECK (done_hours >= 0),
    created_at  INTEGER NOT NULL DEFAULT (unixepoch())
);

CREATE TABLE IF NOT EXISTS dependencies (
    task_id       INTEGER NOT NULL REFERENCES tasks(id) ON DELETE CASCADE,
    depends_on_id INTEGER NOT NULL REFERENCES tasks(id) ON DELETE CASCADE,
    PRIMARY KEY (task_id, depends_on_id),
    CHECK (task_id != depends_on_id)
);

CREATE TABLE IF NOT EXISTS repeating_tasks (
    task_id     INTEGER PRIMARY KEY REFERENCES tasks(id) ON DELETE CASCADE,
    frequency   INTEGER NOT NULL DEFAULT 1
                CHECK (frequency > 0),
    pattern     BLOB NOT NULL,
    anchor      INTEGER NOT NULL
);
