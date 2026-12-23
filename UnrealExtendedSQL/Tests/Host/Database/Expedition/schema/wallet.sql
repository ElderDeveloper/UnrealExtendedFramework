CREATE TABLE wallet (
    id TEXT PRIMARY KEY NOT NULL,
    credits INTEGER NOT NULL CHECK (credits >= 0)
) STRICT;
