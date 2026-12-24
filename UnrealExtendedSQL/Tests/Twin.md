# Generated reference twin

[The generator](TwinProbe.py) builds an independent format-1 project from [anonymous counts](TwinCounts.json). It needs the plugin's authoring tools and Python 3.11+ with JSON1 and SQLite serialization. All identifiers and values are invented. No reference catalog, source checkout of the game, player saves or network service are needed to repeat it.

## Run the acceptance project

From the plugin directory, choose a **new** directory below the operating system's temporary directory. For the native check, use the isolated [acceptance host](Host/README.md) built with the same plugin source. Set `$HostProject` to its absolute `.uproject` path and `$Editor` to `UnrealEditor-Cmd.exe`.

```powershell
$Twin = Join-Path $env:TEMP ("ESQL-Twin-" + [guid]::NewGuid())
python -B Tests/TwinProbe.py $Twin
if ($LASTEXITCODE) { throw "Synthetic project failed" }
& $Editor $HostProject -run=ESQLTwin "-TwinRoot=$Twin" -unattended -nop4 -nullrhi -nosound
if ($LASTEXITCODE) { throw "Native twin failed" }
```

Check the commandlet log for `ESQLTwin PASS.` and archive `Results.json`. Use only trusted output from this generator. The commandlet runs the generated world schema. The directory also holds the full authoring project under `Source`, its manifest, the standalone catalog, world SQL and `Audit.sql`. The 34 audit reads each cover at most four tables and keep the 15-second offline deadline per read. The commandlet logs the largest VM step count against its one-million-step ceiling. Remove the disposable directory after collecting evidence.

The compiler validates the JSON columns and rebuilds the catalog. The probe reopens it read-only, compares the complete typed state to the compiler's output, walks all JSON paths and tests an insert, read and rollback across all world tables. The commandlet opens the generated profile through `FESQLSession`, repeats the content census with scalar JSON functions, writes all world tables in one command and reads back every score. This is a size and compatibility test. The synthetic schema does not reproduce the reference project's gameplay logic, query plans or asset usage.

## What the fixture matches

| Measurement | Count |
| --- | ---: |
| Catalog tables | 133 |
| World tables with empty initial state | 68 |
| Catalog rows | 22,656 |
| Populated JSON fields | 172 |
| Object or array documents | 28,851 |
| Distinct paths within their table and field | 19,281 |
| Path occurrences | 157,534 |

The source audit found **132 authored folders**. One owner creates two tables, including an empty auxiliary table. That accounts for all 133 non-system tables in the standalone reference image. The separate gameplay import list selects 121 of those tables. This fixture covers the full authoring catalog and all 68 world schemas, one per world owner.

Each entry in `catalog` stores a row count followed by the numeric triples for that table's populated JSON columns. A triple records documents, distinct paths and occurrences. A document is any text value containing a JSON object or array. Paths use SQLite `json_tree.fullkey`, including actual array indices and container nodes, excluding the document root. Counts are grouped by table and column, then sorted anonymously. Generated arrays of objects use exactly those counts. Their first document spans all paths and later documents cover prefixes. An independent scalar query uses the array lengths and the last object's shape to cross-check the tree walk.

## Recalibrating a fixture

For a new reference, supply `--reference` with a closed standalone catalog and `--world-prefix` with the prefix for schema-only source folders. This optional mode expects sibling folders named after their main table, each with a matching SQL file, and a single table per world folder. It opens the catalog in immutable read-only mode, refuses sidecars and checks file stability. Inspect the anonymous `Counts.json` before adopting it. Run `--counts` with a reviewed alternative for a Python-only replay. Update the native commandlet's pinned totals deliberately if replacing the acceptance reference.
