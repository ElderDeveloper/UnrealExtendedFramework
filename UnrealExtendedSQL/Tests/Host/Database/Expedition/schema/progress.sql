CREATE TABLE progress (
    pilot_id TEXT NOT NULL,
    mission_id TEXT NOT NULL,
    lane TEXT NOT NULL,
    score INTEGER NOT NULL CHECK (score >= 0),
    PRIMARY KEY (pilot_id, mission_id)
) STRICT, WITHOUT ROWID;
