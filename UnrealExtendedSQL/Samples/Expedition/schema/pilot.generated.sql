-- esql-design: {"columns":[{"name":"id","type":"TEXT"},{"name":"display_name","not_null":true,"type":"TEXT"},{"indexed":true,"name":"crew_id","not_null":true,"type":"TEXT"},{"default":{"type":"text","value":"{}"},"name":"profile","not_null":true,"type":"JSON"},{"default":{"type":"text","value":"{}"},"name":"loadout","not_null":true,"type":"JSON"}],"keys":["id"],"references":[{"columns":["crew_id"],"table":"crew_state","target":["crew_id"]}],"table":"pilot"}
CREATE TABLE "pilot" (
    "id" TEXT NOT NULL,
    "display_name" TEXT NOT NULL,
    "crew_id" TEXT NOT NULL,
    "profile" TEXT NOT NULL DEFAULT ('{}') CHECK (json_valid("profile")),
    "loadout" TEXT NOT NULL DEFAULT ('{}') CHECK (json_valid("loadout")),
    PRIMARY KEY ("id"),
    FOREIGN KEY ("crew_id") REFERENCES "crew_state" ("crew_id")
) STRICT;
CREATE INDEX "ix_pilot__crew_id" ON "pilot" ("crew_id");
