CREATE TABLE mission (
    id TEXT PRIMARY KEY NOT NULL,
    title TEXT NOT NULL,
    reward INTEGER NOT NULL CHECK (reward >= 0)
) STRICT;
