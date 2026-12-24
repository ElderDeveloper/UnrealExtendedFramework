-- esql-design: {"columns":[{"name":"id","type":"TEXT"},{"name":"title","not_null":true,"type":"TEXT","unique":true},{"name":"region","not_null":true,"type":"TEXT"},{"default":{"type":"integer","value":"0"},"min":"0","name":"reward","not_null":true,"type":"INTEGER"},{"choices":["Easy","Standard","Hard","Elite"],"default":{"type":"text","value":"Standard"},"name":"difficulty","not_null":true,"type":"TEXT"},{"default":{"type":"integer","value":"0"},"name":"repeatable","not_null":true,"type":"BOOLEAN"},{"default":{"type":"text","value":"[]"},"name":"objectives","not_null":true,"type":"JSON"},{"default":{"type":"text","value":"[]"},"name":"rewards","not_null":true,"type":"JSON"},{"default":{"type":"integer","value":"180"},"min":"0","name":"time_limit_sec","not_null":true,"type":"INTEGER"},{"default":{"type":"integer","value":"0"},"name":"optional","not_null":true,"type":"BOOLEAN"},{"choices":["beacon","net","ice","crate","peak","shard","orbit","rocket","gear","pulse","star"],"default":{"type":"text","value":"beacon"},"name":"icon","not_null":true,"type":"TEXT"}],"keys":["id"],"references":[{"columns":["region"],"table":"region","target":["id"]}],"table":"mission"}
CREATE TABLE "mission" (
    "id" TEXT NOT NULL,
    "title" TEXT NOT NULL UNIQUE,
    "region" TEXT NOT NULL,
    "reward" INTEGER NOT NULL DEFAULT (0) CHECK ("reward" >= 0),
    "difficulty" TEXT NOT NULL DEFAULT ('Standard') CHECK ("difficulty" IN ('Easy', 'Standard', 'Hard', 'Elite')),
    "repeatable" INTEGER NOT NULL DEFAULT (0) CHECK ("repeatable" IN (0, 1)),
    "objectives" TEXT NOT NULL DEFAULT ('[]') CHECK (json_valid("objectives")),
    "rewards" TEXT NOT NULL DEFAULT ('[]') CHECK (json_valid("rewards")),
    "time_limit_sec" INTEGER NOT NULL DEFAULT (180) CHECK ("time_limit_sec" >= 0),
    "optional" INTEGER NOT NULL DEFAULT (0) CHECK ("optional" IN (0, 1)),
    "icon" TEXT NOT NULL DEFAULT ('beacon') CHECK ("icon" IN ('beacon', 'net', 'ice', 'crate', 'peak', 'shard', 'orbit', 'rocket', 'gear', 'pulse', 'star')),
    PRIMARY KEY ("id"),
    FOREIGN KEY ("region") REFERENCES "region" ("id")
) STRICT;
