-- esql-design: {"columns":[{"name":"crew_id","type":"TEXT"},{"default":{"type":"integer","value":"0"},"name":"wins","not_null":true,"type":"INTEGER"},{"default":{"type":"integer","value":"1"},"name":"level","not_null":true,"type":"INTEGER"},{"default":{"type":"text","value":"{}"},"name":"perks","not_null":true,"type":"JSON"}],"keys":["crew_id"],"references":[],"table":"crew_state"}
CREATE TABLE "crew_state" (
    "crew_id" TEXT NOT NULL,
    "wins" INTEGER NOT NULL DEFAULT (0),
    "level" INTEGER NOT NULL DEFAULT (1),
    "perks" TEXT NOT NULL DEFAULT ('{}') CHECK (json_valid("perks")),
    PRIMARY KEY ("crew_id")
) STRICT;
