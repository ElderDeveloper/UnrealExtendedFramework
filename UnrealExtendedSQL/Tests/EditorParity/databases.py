"""Databases with everything that an import has to decide. Made with plain SQLite."""
import sqlite3

SCRIPTS = {
"shop": """CREATE TABLE brand(id INTEGER PRIMARY KEY, name TEXT NOT NULL UNIQUE);
 CREATE TABLE product(sku TEXT PRIMARY KEY NOT NULL, brand_id INTEGER REFERENCES brand(id) ON UPDATE CASCADE, price REAL DEFAULT 1.5, data_json TEXT, big INTEGER, raw BLOB, note);
 CREATE INDEX by_brand ON product(brand_id); CREATE VIEW cheap AS SELECT sku, price FROM product WHERE price < 5; CREATE VIEW broken AS SELECT gone FROM missing;
 CREATE TABLE tag(product TEXT NOT NULL, tag TEXT NOT NULL, PRIMARY KEY(product,tag)) WITHOUT ROWID; CREATE TABLE log(line TEXT);
 CREATE TRIGGER no_empty BEFORE INSERT ON brand WHEN new.name='' BEGIN SELECT RAISE(ABORT,'empty; name'); END;
 INSERT INTO brand VALUES(1,'O''Brien'),(2,'Zo\u00eb'); INSERT INTO product VALUES('c',1,2.0,'{"x":[1,2]}',9007199254740993,x'00ff','text'),('b',2,7.25,NULL,-5,NULL,12),('a',NULL,1e22,'[]',NULL,x'','two\nlines');
 INSERT INTO tag VALUES('a','new'),('a','big'); INSERT INTO log VALUES('hello');""",
"checks": """CREATE TABLE item(id VARCHAR(20) PRIMARY KEY, title TEXT NOT NULL CHECK (length(title) > 0), kind TEXT DEFAULT 'tool' CHECK(kind IN ('tool','toy''s','food')), level INT NOT NULL DEFAULT 1 CHECK (level BETWEEN 1 AND 60),
  flag BOOLEAN DEFAULT 0, onoff INTEGER NOT NULL DEFAULT 0 CHECK (onoff IN (0,1)), ratio DOUBLE CHECK (ratio IS NULL OR (ratio >= 0 AND ratio <= 1.5)), extra_json TEXT DEFAULT '{}' CHECK (extra_json IS NULL OR json_valid(extra_json)),
  made DATETIME DEFAULT CURRENT_TIMESTAMP, weight NUMERIC DEFAULT -2, other TEXT, CHECK (level > 1 OR kind <> 'food'), CHECK (ratio IS NULL OR weight IS NULL OR ratio < weight + 100), UNIQUE (title, kind));
 CREATE UNIQUE INDEX one_other ON item(other); CREATE INDEX kind_level ON item(kind, level DESC); CREATE INDEX high ON item(level) WHERE level > 5; CREATE INDEX a_level ON item(level);
 CREATE TABLE part(item_id VARCHAR(20) NOT NULL REFERENCES item, slot INTEGER NOT NULL, amount INTEGER NOT NULL DEFAULT (1+1), PRIMARY KEY(slot, item_id), FOREIGN KEY(item_id) REFERENCES item(id) ON DELETE CASCADE);
 INSERT INTO item(id,title,kind,level,ratio,extra_json,other,made) VALUES('b','B''s','tool',3,0.5,'{"a":1}','x','2026-01-01'),('a','A','toy''s',2,NULL,NULL,'y','2026-01-02'); INSERT INTO part VALUES('a',2,5),('b',1,4),('a',1,3);""",
"facts": """CREATE TABLE item(id VARCHAR(20) PRIMARY KEY, title TEXT NOT NULL CHECK (length(title) > 0), kind TEXT DEFAULT 'tool' CHECK(kind IN ('tool','toy''s','food')), level INT NOT NULL DEFAULT 1 CHECK (level BETWEEN 1 AND 60),
  flag BOOLEAN DEFAULT 0, onoff INTEGER NOT NULL DEFAULT 0 CHECK (onoff IN (0,1)), ratio DOUBLE CHECK (ratio IS NULL OR (ratio >= 0 AND ratio <= 1.5)), extra_json TEXT DEFAULT '{}' CHECK (extra_json IS NULL OR json_valid(extra_json)),
  weight NUMERIC DEFAULT -2, other TEXT, low INTEGER CHECK (low >= -5 AND low<>3 AND "low" <= 9), pick INTEGER CHECK (pick IN (1, 2, 4)), CHECK (level > 1 OR kind <> 'food'), CHECK (ratio IS NULL OR weight IS NULL OR ratio < weight + 100 /* a note */),
  CHECK (substr( title , 1,1) != '-' AND NOT (level = - 4)), CHECK (CASE WHEN level > 3 THEN (kind = 'tool') ELSE 1 END), UNIQUE (title, kind));
 CREATE UNIQUE INDEX one_other ON item(other); CREATE INDEX kind_level ON item(kind, level DESC); CREATE INDEX high ON item(level) WHERE level > 5; CREATE INDEX a_level ON item(level); CREATE INDEX z_expr ON item(lower(title));
 CREATE TRIGGER z_t AFTER INSERT ON item BEGIN SELECT 1; END; CREATE TRIGGER a_t AFTER DELETE ON item BEGIN SELECT 1; SELECT 2; END;
 INSERT INTO item(id,title,kind,level,ratio,extra_json,other,low,pick) VALUES('b','B''s','tool',3,0.5,'{"a":1}','x',NULL,4),('a','A','toy''s',2,NULL,NULL,'y',-5,NULL);""",
"plain": """CREATE TABLE Upper(id INTEGER PRIMARY KEY); CREATE TABLE child(id INTEGER PRIMARY KEY AUTOINCREMENT, up INTEGER REFERENCES "Upper"(id), code TEXT COLLATE NOCASE, calc INTEGER GENERATED ALWAYS AS (id*2));
 CREATE TABLE lost(id TEXT PRIMARY KEY, owner TEXT REFERENCES keeper(id)); CREATE TABLE keeper(id TEXT PRIMARY KEY NOT NULL, display_name TEXT, any_value ANY) STRICT;
 CREATE TABLE "strange"("a b" TEXT PRIMARY KEY NOT NULL, x INTEGER); CREATE TABLE twice(id INTEGER PRIMARY KEY ON CONFLICT REPLACE, v REAL DEFAULT 1e3, t TEXT DEFAULT ('a'||'b'));
 INSERT INTO child(up,code) VALUES(NULL,'q'); INSERT INTO keeper VALUES('k','Keeper',12); INSERT INTO lost VALUES('l','nobody'),('m','k'); INSERT INTO "strange" VALUES('1',2); INSERT INTO twice(id) VALUES(5);""",
"values": """CREATE TABLE v(id INTEGER PRIMARY KEY, r REAL, i INTEGER, t TEXT, b BLOB, data_json TEXT); CREATE TABLE seq(k TEXT NOT NULL, n INTEGER NOT NULL, PRIMARY KEY(k,n));
 INSERT INTO v VALUES(3,3,9223372036854775807,'line\r\nend',x'00',''),(1,0.1,-9223372036854775808,'',NULL,'null'),(2,-0.0,0,'\u20ac \U0001f600',x'ABCDEF','[1]'); INSERT INTO seq VALUES('b',10),('b',9),('\uffee',1),('\U0001f600',1),('a',-1);""",
"cases": """CREATE TABLE shift(id TEXT PRIMARY KEY NOT NULL, kind TEXT NOT NULL CHECK (kind IN ('duty','free')), start INTEGER, end INTEGER, weight INTEGER,
  CHECK (CASE kind WHEN 'duty' THEN start < end ELSE weight IS NOT NULL AND start IS NULL END), CHECK (start >= 0 AND end <= 1440 AND end <> 13),
  CHECK (case when weight then weight > 0 or start else end is not null and end end AND weight <= 9), CHECK (weight IS NULL OR CASE WHEN end THEN 1 OR 0 ELSE 1 AND weight END),
  CHECK (weight BETWEEN CASE WHEN start THEN 0 AND 1 ELSE - 1 END AND 99 AND (CASE WHEN start THEN end AND 1 ELSE 1 END)));
 INSERT INTO shift VALUES('early','duty',60,120,NULL),('late','free',NULL,NULL,3);""",
}


def make(folder):
    """One file per script. Returns their names."""
    for name, script in SCRIPTS.items():
        db = sqlite3.connect(folder / f"{name}.db")
        db.executescript(script)
        db.commit()
        db.close()
    return list(SCRIPTS)
