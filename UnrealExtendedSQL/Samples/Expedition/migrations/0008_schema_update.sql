ALTER TABLE mission ADD COLUMN priority INTEGER NOT NULL DEFAULT 0 CHECK(priority >= 0);
PRAGMA user_version=8;
