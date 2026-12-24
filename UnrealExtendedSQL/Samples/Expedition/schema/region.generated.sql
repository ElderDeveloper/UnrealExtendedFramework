-- esql-design: {"columns":[{"name":"id","type":"TEXT"},{"name":"name","not_null":true,"type":"TEXT","unique":true},{"default":{"type":"text","value":"{}"},"name":"weather","not_null":true,"type":"JSON"}],"keys":["id"],"references":[],"table":"region"}
CREATE TABLE "region" (
    "id" TEXT NOT NULL,
    "name" TEXT NOT NULL UNIQUE,
    "weather" TEXT NOT NULL DEFAULT ('{}') CHECK (json_valid("weather")),
    PRIMARY KEY ("id")
) STRICT;
