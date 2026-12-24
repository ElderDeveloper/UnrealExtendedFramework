-- esql-design: {"columns":[{"name":"pilot_id","type":"TEXT"},{"name":"mission_id","type":"TEXT"},{"default":{"type":"integer","value":"0"},"max":"3","min":"0","name":"stars","not_null":true,"type":"INTEGER"},{"default":{"type":"text","value":"{}"},"name":"state","not_null":true,"type":"JSON"}],"keys":["pilot_id","mission_id"],"references":[{"columns":["pilot_id"],"table":"pilot","target":["id"]},{"columns":["mission_id"],"table":"mission","target":["id"]}],"table":"progress"}
CREATE TABLE "progress" (
    "pilot_id" TEXT NOT NULL,
    "mission_id" TEXT NOT NULL,
    "stars" INTEGER NOT NULL DEFAULT (0) CHECK ("stars" >= 0) CHECK ("stars" <= 3),
    "state" TEXT NOT NULL DEFAULT ('{}') CHECK (json_valid("state")),
    PRIMARY KEY ("pilot_id", "mission_id"),
    FOREIGN KEY ("pilot_id") REFERENCES "pilot" ("id")
) STRICT;
