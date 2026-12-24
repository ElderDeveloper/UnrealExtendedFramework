CREATE TABLE IF NOT EXISTS release_asset(id TEXT PRIMARY KEY, path TEXT NOT NULL) STRICT;
INSERT INTO release_asset VALUES('receipt','/Game/Starter/BP_Receipt.BP_Receipt_C') ON CONFLICT(id) DO NOTHING;
