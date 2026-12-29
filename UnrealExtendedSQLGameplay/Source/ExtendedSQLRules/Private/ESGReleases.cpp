// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGPlan.h"
#include "ESGStorage.h"
#include "ESQLAttachmentComponent.h"

FString ESG::ReadsLayout(const TCHAR* Version) { return FString::Printf(TEXT("%s BETWEEN %d AND %d"),Version,Storage::OldestLayout,Storage::NewestLayout); }

FString ESG::Storage::AttributeSchema()
{
	return TEXT("CREATE TABLE attribute_owner(scope TEXT NOT NULL,owner TEXT NOT NULL,")
		TEXT("generation INTEGER NOT NULL CHECK(generation BETWEEN 1 AND 9007199254740991),")
		TEXT("changes INTEGER NOT NULL CHECK(changes BETWEEN 1 AND 9007199254740991),")
		TEXT("body TEXT NOT NULL CHECK(json_valid(body) AND json_type(body)='object'),")
		TEXT("PRIMARY KEY(scope,owner)) STRICT, WITHOUT ROWID;")
		TEXT("CREATE TABLE attribute_value(scope TEXT NOT NULL,owner TEXT NOT NULL,field TEXT NOT NULL,")
		TEXT("changes INTEGER NOT NULL CHECK(changes BETWEEN 1 AND 9007199254740991),")
		TEXT("amount REAL NOT NULL CHECK(amount BETWEEN -1.0e100 AND 1.0e100),")
		TEXT("rounded REAL NOT NULL CHECK(rounded BETWEEN -1.0e100 AND 1.0e100),")
		TEXT("units INTEGER CHECK(units BETWEEN -9007199254740991 AND 9007199254740991),")
		TEXT("share REAL CHECK(share BETWEEN 0 AND 1),")
		TEXT("body TEXT NOT NULL CHECK(json_valid(body) AND json_type(body)='object'),")
		TEXT("PRIMARY KEY(scope,owner,field)) STRICT, WITHOUT ROWID;")
		TEXT("CREATE TABLE attribute_source(scope TEXT NOT NULL,owner TEXT NOT NULL,provider TEXT NOT NULL,source TEXT NOT NULL,")
		TEXT("sequence INTEGER NOT NULL CHECK(sequence BETWEEN 1 AND 9007199254740991),")
		TEXT("body TEXT NOT NULL CHECK(json_valid(body) AND json_type(body)='object'),")
		TEXT("PRIMARY KEY(scope,owner,provider,source)) STRICT, WITHOUT ROWID;");
}

TArray<FESQLRelease> ESG::Releases()
{
	// Frozen bytes of the first generated World.sql. Its identity is part of the save.
	FESQLRelease First;
	First.Version = 1;
	First.Schema =
		TEXT("CREATE TABLE rule_receipt(scope TEXT NOT NULL,issuer TEXT NOT NULL,request TEXT NOT NULL,input TEXT NOT NULL,outcome TEXT NOT NULL,PRIMARY KEY(scope,issuer,request)) STRICT, WITHOUT ROWID;\n")
		TEXT("CREATE TABLE rule_scope(scope TEXT PRIMARY KEY,revision INTEGER NOT NULL,clock_ms INTEGER NOT NULL) STRICT, WITHOUT ROWID;\n")
		TEXT("CREATE TABLE rule_state(scope TEXT NOT NULL,module TEXT NOT NULL,version INTEGER NOT NULL,body TEXT NOT NULL CHECK(json_valid(body)),PRIMARY KEY(scope,module)) STRICT, WITHOUT ROWID;\n");

	FESQLRelease Split;
	Split.Version = 2;
	// Source compilation concatenates one statement per table, sorted by the table name.
	TArray<FString> Ddl;
	Storage::RecordSchema().ParseIntoArray(Ddl,TEXT(";"),true);
	Ddl.Sort();
	Split.Schema = FString::Join(Ddl,TEXT(";\n")) + TEXT(";\n");
	Split.MigrationName = TEXT("0002_split_records.sql");
	// Preserve primitive types, including the distinction between false, integer zero,
	// SQL null and the text "null". Missing keys must stay missing on re-serialization.
	Split.Migration = TEXT(R"SQL(-- copies: rule_state
INSERT INTO rule_state(scope,module,version,body)
SELECT s.scope,s.module,CASE WHEN s.version=1 AND json_type(s.body)='object' THEN 2 END,
 (SELECT json_group_object(f.key,json(CASE f.type
   WHEN 'object' THEN '{}' WHEN 'array' THEN f.value WHEN 'null' THEN 'null'
   WHEN 'true' THEN 'true' WHEN 'false' THEN 'false' ELSE json_quote(f.value) END))
  FROM json_each(s.body) f)
FROM old.rule_state s;

INSERT INTO rule_fact(scope,owner,fact,amount)
SELECT s.scope,o.key,f.key,CASE WHEN f.type='integer' THEN f.value END
FROM old.rule_state s,json_each(s.body,'$.facts') o,json_each(o.value) f
WHERE s.module='rules';

INSERT INTO rule_event(scope,seq,event,clock_ms,payload)
SELECT s.scope,CASE WHEN CAST(e.key AS INTEGER)=json_extract(e.value,'$.seq') THEN CAST(e.key AS INTEGER) END,
 json_extract(e.value,'$.event'),json_extract(e.value,'$.at'),e.value
FROM old.rule_state s,json_each(s.body,'$.history') e
WHERE s.module='rules';

INSERT INTO rule_record(scope,module,family,entity,body)
SELECT s.scope,s.module,f.key,k.key,json_object('v',json(CASE k.type
   WHEN 'array' THEN k.value WHEN 'object' THEN k.value WHEN 'null' THEN 'null'
   WHEN 'true' THEN 'true' WHEN 'false' THEN 'false' ELSE json_quote(k.value) END))
FROM old.rule_state s,json_each(s.body) f,json_each(CASE WHEN f.type='object' THEN f.value ELSE '{}' END) k
WHERE f.type='object' AND (s.module!='rules' OR f.key NOT IN ('history','facts'));
)SQL");
	Split.CheckSql = FString(TEXT(R"SQL(SELECT s.scope FROM rule_state s
LEFT JOIN rule_scope r ON r.scope=s.scope
WHERE NOT @layout OR r.revision IS NULL OR r.revision<=0 OR json_type(s.body)<>'object' OR
(s.module='rules' AND (
 COALESCE(json_type(s.body,'$.history'),'object')<>'object' OR
 COALESCE(json_type(s.body,'$.facts'),'object')<>'object' OR
 COALESCE(json_type(s.body,'$.seq'),'integer')<>'integer' OR
 COALESCE(json_type(s.body,'$.trimmed'),'integer')<>'integer' OR
 COALESCE(json_extract(s.body,'$.seq'),0) NOT BETWEEN 0 AND 9007199254740991 OR
 COALESCE(json_extract(s.body,'$.trimmed'),0)<0 OR
 COALESCE(json_extract(s.body,'$.seq'),0)-COALESCE(json_extract(s.body,'$.trimmed'),0)>4096 OR
 EXISTS(SELECT 1 FROM rule_event e WHERE e.scope=s.scope AND
 (e.seq<=COALESCE(json_extract(s.body,'$.trimmed'),0) OR e.seq>COALESCE(json_extract(s.body,'$.seq'),0))) OR
 COALESCE(json_extract(s.body,'$.seq'),0)-COALESCE(json_extract(s.body,'$.trimmed'),0)<>
 (SELECT count(*) FROM rule_event e WHERE e.scope=s.scope))) LIMIT 1;)SQL")).Replace(TEXT("@layout"),*ReadsLayout(TEXT("s.version")));
	// No record format change. The world upgrader copies the six relations into
	// a fresh destination, leaving both attachment tables empty for earlier worlds.
	FESQLRelease Attachments;
	Attachments.Version = 3;
	Attachments.MigrationName = TEXT("0003_attachments.sql");
	Ddl.Reset();
	(Storage::RecordSchema() + FESQLAttachmentStore::Schema()).ParseIntoArray(Ddl,TEXT(";"),true);
	Ddl.Sort();
	Attachments.Schema = FString::Join(Ddl,TEXT(";\n")) + TEXT(";\n");
	Attachments.CheckSql = Split.CheckSql +
		TEXT("\nSELECT i.attachment_key FROM sql_attachment_index i LEFT JOIN sql_attachment_data d USING(attachment_key) ")
		TEXT("WHERE d.payload IS NULL OR length(d.payload)<>i.byte_count LIMIT 1;");

	FESQLRelease Attributes;
	Attributes.Version = 4;
	Attributes.MigrationName = TEXT("0004_attribute_rows.sql");
	Ddl.Reset();
	Schema().ParseIntoArray(Ddl,TEXT(";"),true);
	Ddl.Sort();
	Attributes.Schema = FString::Join(Ddl,TEXT(";\n")) + TEXT(";\n");

	// The normal copier still verifies every retained row count. Only the
	// owner family moves. Never silently skip an invalid owner or child. A
	// failed validation supplies NULL to a mandatory key and aborts the copy.
	auto& Copy = Attributes.CopyRules.AddDefaulted_GetRef();
	Copy.Table = TEXT("rule_record");
	Copy.KeepWhere = TEXT("old_row.module<>'attributes' OR old_row.family<>'owners'");
	Attributes.Migration = TEXT(R"SQL(INSERT INTO attribute_owner(scope,owner,generation,changes,body)
SELECT r.scope,
 CASE WHEN json_type(r.body)='object' AND (SELECT count(*) FROM json_each(r.body))=1
  AND json_type(r.body,'$.v')='object'
  AND json_type(r.body,'$.v.generation') IN ('integer','real')
  AND json_type(r.body,'$.v.changes') IN ('integer','real')
  AND json_type(r.body,'$.v.attributes')='object'
  AND coalesce(json_type(r.body,'$.v.sources'),'object')='object'
  AND coalesce(json_type(r.body,'$.v.quarantine'),'object')='object'
  AND NOT EXISTS(SELECT 1 FROM json_tree(r.body) t WHERE t.key IS NOT NULL
                 GROUP BY t.parent,t.key HAVING count(*)>1)
 THEN r.entity END,
 json_extract(r.body,'$.v.generation'),json_extract(r.body,'$.v.changes'),
 json_replace(json_remove(json_extract(r.body,'$.v'),'$.generation','$.changes'),
              '$.attributes',json('{}'),'$.sources',json('{}'))
FROM old.rule_record r WHERE r.module='attributes' AND r.family='owners';

INSERT INTO attribute_value(scope,owner,field,changes,amount,rounded,units,share,body)
SELECT r.scope,r.entity,
 CASE WHEN f.type='object' AND json_type(f.value,'$.changes') IN ('integer','real')
  AND json_type(f.value,'$.amount') IN ('integer','real')
  AND json_type(f.value,'$.rounded') IN ('integer','real')
  AND coalesce(json_type(f.value,'$.units'),'integer') IN ('integer','real')
  AND coalesce(json_type(f.value,'$.share'),'real') IN ('integer','real')
 THEN f.key END,
 json_extract(f.value,'$.changes'),json_extract(f.value,'$.amount'),json_extract(f.value,'$.rounded'),
 json_extract(f.value,'$.units'),json_extract(f.value,'$.share'),
 json_remove(f.value,'$.changes','$.amount','$.rounded','$.units','$.share')
FROM old.rule_record r,json_each(r.body,'$.v.attributes') f
WHERE r.module='attributes' AND r.family='owners';

INSERT INTO attribute_source(scope,owner,provider,source,sequence,body)
SELECT r.scope,r.entity,
 CASE WHEN p.type='object' AND instr(p.key,'/')>1
  AND json_type(p.value,'$.sequence') IN ('integer','real')
  AND json_type(p.value,'$.parts')='array' AND json_array_length(p.value,'$.parts')>0
 THEN substr(p.key,1,instr(p.key,'/')-1) END,
 substr(p.key,instr(p.key,'/')+1),json_extract(p.value,'$.sequence'),json_remove(p.value,'$.sequence')
FROM old.rule_record r,json_each(r.body,'$.v.sources') p
WHERE r.module='attributes' AND r.family='owners';
)SQL");

	// These also run when restoring a current world. They use only main.
	// Quarantined fields stay in the owner's private archive until the set
	// returns. A missing sources map must remain distinguishable from {}.
	Attributes.CheckSql = Attachments.CheckSql + TEXT(R"SQL(
SELECT scope FROM rule_record WHERE module='attributes' AND family='owners' LIMIT 1;

WITH sizes(scope,n) AS (
 SELECT scope,1 FROM rule_scope
 UNION ALL SELECT scope,count(*) FROM rule_state GROUP BY scope
 UNION ALL SELECT scope,count(*) FROM rule_fact GROUP BY scope
 UNION ALL SELECT scope,count(*) FROM rule_event GROUP BY scope
 UNION ALL SELECT scope,count(*) FROM rule_record GROUP BY scope
 UNION ALL SELECT scope,count(*) FROM attribute_owner GROUP BY scope
 UNION ALL SELECT scope,count(*) FROM attribute_value GROUP BY scope
 UNION ALL SELECT scope,count(*) FROM attribute_source GROUP BY scope
)
SELECT scope FROM sizes GROUP BY scope HAVING sum(n)>8192 LIMIT 1;

SELECT scope FROM rule_state WHERE module='attributes' AND json_type(body,'$.owners') IS NOT NULL
 AND (json_type(body,'$.owners')<>'object' OR EXISTS(SELECT 1 FROM json_each(body,'$.owners'))) LIMIT 1;

SELECT o.scope FROM attribute_owner o LEFT JOIN rule_state s ON s.scope=o.scope AND s.module='attributes'
WHERE json_type(s.body,'$.owners') IS NOT 'object'
 OR json_type(o.body,'$.attributes') IS NOT 'object' OR EXISTS(SELECT 1 FROM json_each(o.body,'$.attributes'))
 OR coalesce(json_type(o.body,'$.sources'),'object')<>'object' OR EXISTS(SELECT 1 FROM json_each(o.body,'$.sources'))
 OR json_type(o.body,'$.generation') IS NOT NULL OR json_type(o.body,'$.changes') IS NOT NULL
 OR coalesce(json_type(o.body,'$.quarantine'),'object')<>'object'
 OR (json_type(o.body,'$.quarantine') IS NOT NULL AND (
     coalesce(json_type(o.body,'$.pending_version'),'') NOT IN ('integer','real')
     OR json_extract(o.body,'$.pending_version') NOT BETWEEN 1 AND 2147483647
     OR CAST(json_extract(o.body,'$.pending_version') AS INTEGER)<>json_extract(o.body,'$.pending_version')
     OR EXISTS(SELECT 1 FROM attribute_value v WHERE v.scope=o.scope AND v.owner=o.owner))) LIMIT 1;

SELECT v.scope FROM attribute_value v LEFT JOIN attribute_owner o USING(scope,owner)
WHERE o.owner IS NULL OR json_type(v.body,'$.amount') IS NOT NULL OR json_type(v.body,'$.rounded') IS NOT NULL
 OR json_type(v.body,'$.changes') IS NOT NULL OR json_type(v.body,'$.units') IS NOT NULL
 OR json_type(v.body,'$.share') IS NOT NULL LIMIT 1;

SELECT p.scope FROM attribute_source p LEFT JOIN attribute_owner o USING(scope,owner)
WHERE o.owner IS NULL OR json_type(o.body,'$.sources') IS NOT 'object'
 OR json_type(p.body,'$.sequence') IS NOT NULL OR json_type(p.body,'$.parts') IS NOT 'array'
 OR json_array_length(p.body,'$.parts')=0
 OR EXISTS(SELECT 1 FROM json_each(p.body,'$.parts') part
           WHERE part.type<>'object' OR json_type(part.value,'$.attribute') IS NOT 'text'
            OR json_type(part.value,'$.key') IS NOT 'text'
            OR coalesce(json_type(part.value,'$.amount'),'') NOT IN ('integer','real')
            OR NOT EXISTS(SELECT 1 FROM attribute_value v WHERE v.scope=o.scope AND v.owner=o.owner
                          AND v.field=json_extract(part.value,'$.attribute'))
               AND NOT EXISTS(SELECT 1 FROM json_each(o.body,'$.quarantine') q
                              WHERE q.key=json_extract(part.value,'$.attribute'))) LIMIT 1;

SELECT o.scope FROM attribute_owner o,json_each(o.body,'$.quarantine') f
WHERE f.type<>'object' OR coalesce(json_type(f.value,'$.changes'),'') NOT IN ('integer','real')
 OR json_extract(f.value,'$.changes') NOT BETWEEN 1 AND 9007199254740991
 OR CAST(json_extract(f.value,'$.changes') AS INTEGER)<>json_extract(f.value,'$.changes')
 OR coalesce(json_type(f.value,'$.amount'),'') NOT IN ('integer','real')
 OR coalesce(json_type(f.value,'$.rounded'),'') NOT IN ('integer','real')
 OR coalesce(json_type(f.value,'$.units'),'integer') NOT IN ('integer','real')
 OR coalesce(json_type(f.value,'$.share'),'real') NOT IN ('integer','real')
 OR json_extract(f.value,'$.amount') NOT BETWEEN -1.0e100 AND 1.0e100
 OR json_extract(f.value,'$.rounded') NOT BETWEEN -1.0e100 AND 1.0e100
 OR json_extract(f.value,'$.units') NOT BETWEEN -9007199254740991 AND 9007199254740991
 OR CAST(json_extract(f.value,'$.units') AS INTEGER)<>json_extract(f.value,'$.units')
 OR json_extract(f.value,'$.share') NOT BETWEEN 0 AND 1 LIMIT 1;

WITH ids(id) AS (
 SELECT scope FROM attribute_owner UNION ALL SELECT owner FROM attribute_owner
 UNION ALL SELECT field FROM attribute_value
 UNION ALL SELECT provider FROM attribute_source UNION ALL SELECT source FROM attribute_source
 UNION ALL SELECT f.key FROM attribute_owner o,json_each(o.body,'$.quarantine') f
)
SELECT id FROM ids WHERE length(id) NOT BETWEEN 1 AND 64 OR id NOT GLOB '[a-z]*'
 OR id GLOB '*[^a-z0-9_]*' OR instr(id,char(0))>0 LIMIT 1;
)SQL");
	return {MoveTemp(First),MoveTemp(Split),MoveTemp(Attachments),MoveTemp(Attributes)};
}
