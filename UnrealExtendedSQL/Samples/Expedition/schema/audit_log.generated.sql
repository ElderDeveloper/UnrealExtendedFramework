-- esql-design: {"columns":[{"name":"event_id","type":"INTEGER"},{"name":"action","not_null":true,"type":"TEXT"},{"indexed":true,"name":"pilot_id","not_null":true,"type":"TEXT"},{"default":{"type":"text","value":"{}"},"name":"payload","not_null":true,"type":"JSON"}],"keys":["event_id"],"references":[{"columns":["pilot_id"],"table":"pilot","target":["id"]}],"table":"audit_log"}
CREATE TABLE "audit_log" (
    "event_id" INTEGER NOT NULL,
    "action" TEXT NOT NULL,
    "pilot_id" TEXT NOT NULL,
    "payload" TEXT NOT NULL DEFAULT ('{}') CHECK (json_valid("payload")),
    PRIMARY KEY ("event_id"),
    FOREIGN KEY ("pilot_id") REFERENCES "pilot" ("id")
) STRICT;
CREATE INDEX "ix_audit_log__pilot_id" ON "audit_log" ("pilot_id");
