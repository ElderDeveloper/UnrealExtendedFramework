# Catalog authoring

Use Python 3.11 or later with SQLite 3.37 or later and database serialization support. The Editor uses the UE 5.6 Win64 Python distribution. Only trusted project inputs belong here. Build and review run locally. The runtime and packaged game have no Python dependency.

## Build from a clean directory

From the plugin root, set `$InputTree` to a profile directory and `$Local` to an independent, writable **local** directory outside the tracked tree. Use a disposable copy for edits. Use the same Python and SQLite versions when comparing physical build bytes.

```powershell
python -B Tools/esql.py build --source $InputTree --out "$Local/builds/Catalog.db" --world-out "$Local/builds/World.sql" --manifest-out "$Local/builds/Manifest.json"
python -B Tools/esql.py init --source $InputTree --work "$Local/authoring"
python -B Tools/esql.py page --source $InputTree --work "$Local/authoring"
```

`python -B Tools/esql.py serve` answers one JSON line `{"call": 1, "action": "page", "source": "...", "work": "...", "request": {}}` with one JSON line until its input ends. The Editor keeps one such process. Between two requests it reuses parsed files, compiled drafts and search results only while size and time of every file are unchanged and older than two seconds, else it reads and compares again. A publication reads every file once more. It takes the rows from the draft's open databases, where SQLite stored each changed line and gave it back, if every changed row file holds one generated insert per line. Any other change compiles the whole project. Only the slow part of a `query_run` runs beside other requests, and `{"cancel": 1}` stops it.

Each call returns a UTF-8 JSON object. Check both the exit code and `ok`. Use `--request path.json` for inputs and `--response path.json` for a fresh output outside the source and workspace. Do not use an input file as an output. The CLI does not check out files from Perforce. The Editor calls Unreal's provider before publication. Keep Git available on PATH for an indexed profile.

- Format 1 requires `profile.json`, one owner per table and a single `schema/name.sql` or `schema/name.generated.sql` per declared table. The manifest lists normalized file hashes and their combined revision. Unowned tables, orphan scripts, unresolved index stages and conflict markers stop the build.
- Catalog rows use `rows/name.rows.sql`. Keep generated inserts in primary-key order, use explicit quoted identifiers and one insert per line. The editor takes over plain handwritten inserts and keeps the comment at the top. It refuses expressions, comments between rows and other statements. A table without rows has no file. Separate hand-written views, scripts and checks into `views/`, `scripts/` and `checks/`. Mark manual catalog tables in `databases.catalog.manual_tables`. The generator stops when it cannot reproduce the intended data without rewriting custom SQL.
- World tables are built separately, then initialized from `seeds/world.sql` and from `seeds/name.rows.sql`, which has the form of a catalog rows file and can be edited. One table takes its rows from one of the two. Rows that only `seeds/world.sql` creates are read-only in the editor. The bundle's `seed.sql` holds both, parents first, and ends each generated insert with `ON CONFLICT DO NOTHING`, because the runtime runs the seed again when it prepares an upgrade. A starting row that a player deleted comes back then. Changed starting rows change the checksum of the release, like any other seed. Query and command SQL files have a matching `.contract.json` with the same ID. Supported values are `int32`, `int64`, `double`, `bool`, `text` and `bytes`. Append `?` for nullable values. A text pin can carry `"pin": "localized"` or `"pin": "json"` for the editors, and `version` is a number that you raise. The runtime ignores both. Final runtime checks happen when registering and executing each contract with SQLiteCore.

- `policies/name.policy.json` holds the [replication rule](../Policies.md) of one world table and `migrations/0002_name.sql` a migration draft. Both are checked and part of the revision, and neither is shipped. The build checks a policy's names, key and indexes. Only the runtime compiles it.

## Create and deploy a starter

The [editor setup wizard](../Studio.md#set-up-a-project) can create a project and update packaging settings in one pass. For automation, use `setup_project --source <project>/Database/project_data` with a request containing `{"profile":"project_data","durable":true,"preview":true}`. Inspect the returned file list and set `preview` to `false` to create the source. An identical request can reuse a previously created starter. The CLI leaves Unreal settings unchanged. Setup creates an empty managed catalog table named `entry` and an empty world. Set `table` to name the first table.

`project_from_db` makes a project from any SQLite file, with `{"database":"C:/old.db","profile":"project_data","world":["save_*"],"preview":true}`. It reads a private copy. `world` lists the tables, or patterns of names, that belong to the world. The reply says for each table whether it is managed and why not, and `notes` lists what was left out. A table stays handwritten if it has a collation, a calculated column or default, no primary key, values that do not fit its types, or in the world an index over several columns, a trigger or `ON DELETE`. Its rows can still be edited if it has a key.

The `db_` actions open any SQLite file without a project. `--source` is the file and `--work` a new, empty session folder. `db_open` copies the last committed state, a write-ahead log or an unfinished write included, and never writes beside the original. The copy is version 0. `db_edit` writes the next version from `row`, `plan` or `sql`, with `{"version":0,"to":1,"keep":[0],"sql":"DELETE FROM log"}`, and removes it again if a constraint, a foreign key, a view or SQLite's integrity check fails that passed before. `keep` lists the versions that undo still needs. `db_page`, `db_cell`, `db_lookup`, `db_scan` and `db_check` only read. `db_plan` returns the SQL of a schema form for review and its result goes into `db_edit` as `plan`. `db_save` replaces the original after a copy to the folder `backups`, and refuses if the file changed since it was opened, is read-only or is open in another program. With `path` it writes a copy instead. `db_close` deletes the session.

Use `stage_catalog` with the same source and a request containing `content` set to the absolute project Content directory and `source_revision` from setup or validation. The response names the profile directory and the active generation. Follow the [staging and recovery rules](../Studio.md#deployment-and-recovery) for UFS packaging.

## Actions of the editors

Every reply has a `revision`. Send it as `expected_revision` if a decision was based on what was shown. An edit whose request holds `overview`, an object with that action's own request, has the new overview in its reply. The [tests](test_esql_review.py) show each reply.

| Action | Request |
|---|---|
| `overview` | Everything about the project: tables with all column facts, views of the catalog, queries, migrations, policies, number of changes. `content` adds the state of the last build. A first call prepares the workspace like `init` |
| `page` | Also `search`, `filter` with `column`, `op` (`contains equals greater less null`) and `value`, or a list of them, `sort` with `column` and `descending`, `offset`, `find` with a key, `only` with the columns to return, and `view` instead of `table` |
| `row_apply` | `table`, `op` (`insert update delete`), `key`, `expected` and `values` by column. A changed key changes its references in both databases unless `cascade` is false. A row that is still used cannot be deleted |
| `row_references` | `table`, `key`. The rows that name this row, and the places inside JSON values |
| `changes`, `change_revert` | The draft against the published files, and one entry of it taken back by its `id` |
| `file_read`, `file_save` | `path`, `text` (null deletes) and `expected`, or a list under `files`, for `queries commands policies migrations views` |
| `policy_data` | What the Replication tab shows: the world's schema, every rule of the draft and of the published project. The rows go into a private SQLite file at `path`. Send the returned `rows` back, and an unchanged state writes no file |
| `table_rename`, `table_drop` | `table`, `to`. References, queries, views and commands follow a rename. A drop names what still uses the table |
| `validate`, `export_file` | The checks as a list. `what` (`draft_db published_db draft_sql`) and `path` |
| `migration_run` | `sql` on a private copy of the draft, with the schema before and after |

To add an action write `do_name(session)` in a module and add the name to `READS` or `EDITS` in [esql_work.py](esql_work.py). A read returns its reply. An edit changes `session.state` or `session.files`, and gets checks, undo, the draft and the page of the reply from there.

## Edit, review and recover

For example, pass this request to `edit` for a table with a text key and integer reward.

```json
{
  "table": "mission",
  "key": [{"type": "text", "value": "beacon"}],
  "column": "reward",
  "expected_cell": {"type": "integer", "value": "120"},
  "value": {"type": "integer", "value": "150"}
}
```

`page` accepts a table, limit and the previous page's `next` tuple as `after`. Supply exact strings for integers, decimal reals, text and hexadecimal blobs. The null cell has type `null` and an empty value. `handoff` releases the database between calls and returns its path. Close the external tool before continuing. A failed checkout, stale cell or mismatched source revision leaves the local edit available.

Use `preview` before `sync`. Inspect `files`, `sql` and `conflicts`. To resolve conflicts, provide `choices` mapping each opaque conflict ID to `local` or `source` and preview again. Pass the same choices and the returned revision as `expected_revision` to `sync`. Use `checked_out` for a list of approved absolute source paths. A successful repeat has no changes. Newly created row files stay unstaged in Git.

If publication stops, `status` lists pending files. Keep all staged bytes and the current workspace intact. `recover` checks the known old and new hashes and finishes pending replacements, advancing the base last. Resolve unknown hashes or missing stages from a trusted copy before retrying. `discard` explicitly removes an unpublished draft. It is separate from recovery.

Windows cannot replace an open file, so the tool tries again for about a second while a virus scanner or an indexer reads it. Copies left behind by a stopped or failed publication are removed by the next one.

On Linux the Python tools use advisory file locks and check the current process's open descriptors through `/dev/fd`. Close other editors before replacing a database. An idle external reader or a program that ignores those locks can keep using the old file after a rename. The Unreal editor target remains Win64.

Several workspaces can share one source folder, for example the editor's and a script's. They publish one after another. If another workspace changed a source file since the preview, `sync` refuses and keeps the draft. Preview again and publish the merged result. If somebody saves a source file while its replacement is prepared, the publication stops instead of replacing that file. While an interrupted publication waits for `recover`, the source folder holds a mixture of old and new files. Builds, deployments and publications from other workspaces then refuse it and name the workspace to recover.

## Authoring actions

Use `schema_info` with an existing table to inspect its design, ownership and eligible parent keys. An empty request starts a new table. Pass a `design` object like this to `schema_preview`.

```json
{
  "design": {
    "table": "delivery",
    "columns": [
      {"name":"id","type":"TEXT"},
      {"name":"mission_id","type":"TEXT","not_null":true},
      {"name":"quantity","type":"INTEGER","default":{"type":"integer","value":"1"}},
      {"name":"route","type":"TEXT","json":true},
      {"name":"cargo","type":"TEXT","json":true}
    ],
    "keys": ["mission_id","id"],
    "references": [{"columns":["mission_id"],"table":"mission","target":["id"]}]
  }
}
```

For managed tables, send the same design and returned `expected_revision` (the preview's `revision`) to `schema_apply`. Rehearsal rebuilds both databases in isolation and checks keys, references, queries and typed values. It refuses destructive changes and lossy conversions unless the request names them, with `renames` (new name to old name), `drops` and `convert` as lists of columns. `storage` (`catalog` or `world`) places a table, `source` is its old name if the design has a new one, and `copy` starts from another table, `with_rows` with its rows. `risks` in the preview lists what stored data can lose.

Queries, views, commands, scripts and checks follow a renamed table or column in the same undo step (`Tools/esql_follow.py`). A text changes only if SQLite compiles the new one to the same program as the old one, results keep their names, and a visual query is written again from its graph. What cannot follow is refused with the names of the files. `schema_info` with `uses: true` lists the files that use each column. Nobody can remove a used column, or change its type while a Blueprint pin delivers it.

A column has a `type` (`TEXT INTEGER REAL BOOLEAN JSON BLOB`) and optional `not_null`, `unique`, `indexed`, `default` (a cell), `min` and `max` (numbers as text) and `choices` (texts). `checks` of a design are SQL conditions that no other fact can say. A reference into the other database has no clause in the SQL, because SQLite cannot check it. The tools check it instead. `columns/name.json` can hold a `label` and a `display` hint per column (`as` with `title icon badge amount image`, `icon`, `colors`, `with`). Keep the generated SQL header and `columns/delivery.json` together. The header records the exact design. Handwritten tables can supply their own metadata. A new table, query or profile cannot use a name that Windows reserves for a device, such as `aux`, `con` or `nul`, because Git for Windows cannot add its files.

- `import` with `insert: true` accepts a subset of `columns` and corresponding typed `rows`. Omitted cells take managed defaults or SQL NULL. Existing primary keys are rejected.
- A CSV or JSON `import` compares the file with its own export and with the current draft. If both changed the same cell, the error names it and the reply lists the `conflicts`. Repeat the call with `choices`, where `local` is the value in the file and `source` the one in the draft. An edit that was discarded or undone after the export comes back with the file.
- A typed `export` returns an `export_id`. A typed `import` that sends it back is compared in the same way. Without it, or in another workspace, the given rows replace those of the draft.
- `json_tree` and `json_edit` take the table, typed key, column, expected cell and an array of literal path segments such as `["stop","1"]`. A root replacement uses `path: []` and `raw` containing JSON text. Other operations are `add`, `copy`, `rename`, `remove`, `up`, `down` and `sql_null`. Supply `member` for a new object name. Everything an operation does not touch keeps its bytes, also spaces, `1.10` and escapes, and a new entry is spaced like the last one. SQL NULL and JSON null are separate. Each field allows up to 1 MiB and depth 64. Use strings for exact IDs beyond the safe JSON integer range and for decimals that would round. Duplicate members and non-finite values fail. A refusal names the place, such as `Line 3, column 8: Duplicate JSON member`. `json_cases.json` holds the shared cases for the tools and both editors.
- `paste` takes a starting column, table, `tsv` and ordered `targets` with a key and all original cells per row. It checks the entire rectangle before writing. Use CSV quoting with a tab delimiter. A JSON string containing the digits 42 is written as `"""42"""`. Use `\N` for SQL NULL.
- `undo` and `redo` restore schema, metadata and values together. Each stack keeps up to 16 snapshots with an 8 MiB budget, retaining at least the newest entry. Publishing, discarding and incompatible external changes end that history. A file that was changed in the draft and on disk is a conflict of its own, with the choices `local` and `source`. A table that only changed on disk is taken over with its new columns.

For project fields, declare `{"table":"mission","columns":{"reward":{"type":"extension","id":"credits","version":1}}}` in `columns/mission.json` and publish through the project editor. CLI build and rehearsal alone cannot execute native project validators. The editor checks a trial candidate before saving, verifies the same revision and content digest, then validates incoming merged values again before checkout.

## Editing a catalog from another SQLite editor

Use `FESQLWorkbench::ForSource` to share the project's workspace. Pass `projection_open` a `prefix` such as `tool_` and a `template` containing the editor's empty standalone SQLite database in base64. Both input images must use DELETE journal mode and fit 64 MiB each. The action returns a populated `image`, the workspace `revision` and the published `source_revision`. It initializes a new workspace or refreshes an unchanged working database when only the source moved. Pending edits, external writes and interrupted publications must first be handled in Workbench.

An editor table named `entry` reads `tool_entry`. To use another catalog table or view, set `"projections": {"tool_": {"sources": {"entry": "products"}}}` in `profile.json`. Each mapped editor table needs a primary key and a matching source column for every editor column. Supply `INSTEAD OF` triggers for editable views. Unmapped tables must stay empty.

Call `projection_apply` with the same prefix and template, the edited image in `image`, and the original workspace revision in `expected_revision`. It checks the editor schema, keys, foreign keys and values read back through each mapping, then stages one undoable draft. A reply with `changed_rows` equal to zero needs no publication. Otherwise review `changed_tables`, call `preview` and `sync` with the returned revision as `expected_revision`, and compare the successful sync's `published_revision` with `source_revision` on reopen.

## Query actions and fixtures

Use `visual_info` to list tables, key mappings and saved graphs in the current draft. Pass its revision as `expected_revision` and a `design` to `visual_compile`. Review the SQL, contract and complete returned graph, including retired IDs. For `visual_save`, pass that graph and **the compile result's revision** as `expected_revision`. The draft participates in undo, redo and reviewed publication. [Visual tests](test_esql_visual.py) show the graph format and composite joins.

A graph also holds what its Blueprint node needs, all optional. `node` is the title, `row` the struct name and `version` a whole number that the contract takes over. A column can name a finer `pin` (`localized` or `json`), a narrower `type` (`int32` or `bool`), `nullable`, or `length` for the number of entries of a JSON array. A filter can have a `default`. Changing the type of a saved pin needs a higher `version`.

A graph reads one `table` and up to 25 joins. `join` is the first one, with the side `right` and the alias `b`. Each entry of `joins` names its own `side` from `c` to `z`, which is also its alias, and may start `from` another earlier side. A filter has either a `name`, which makes an input pin, or a `value`, a typed cell that becomes part of the SQL. A condition with `on` belongs to the join of its own table.

The query page uses three actions of `esql_preview.py`. They take a `design`, or `sql` with an optional `contract`, and `values`, the inputs as plain text by name.

- `query_cost` compiles without running: the SQL, `inputs` (type, choices and present value of each parameter), the `problem` that would stop saving, what SQLite plans to do, the budget, and in `fix` an index with which SQLite has planned the query without a warning. `fix.add` names the columns that the table designer can index.
- `query_preview` runs a read on a private copy, up to 200 rows, 256,000 characters or four seconds. `steps` is exact below a million. `wrong` says for each pin where the values differ from the contract. `plan` returns SQLite's plan as rows. A contract with `mode: write` is rehearsed like `query_run`.
- `query_save` writes the SQL and its contract as one undo step. Send `new: true` for a new query, else `opened` with the two texts you started from. The contract follows the SQL: known pins keep their ID and type, new ones take the type of their column or of their values. A graph needs a higher version only when it breaks the published one.

Use `query_info` to list named contracts and defaults. For example, pass the following fields to `query_run` and set `expected_revision` to the returned `revision`.

```json
{
  "id": "mission_progress",
  "params": {"minimum": {"type": "integer", "value": "0"}},
  "limit": 50
}
```

For an unpublished graph send `design` and `visual_revision` from `visual_compile` in place of `id`. Use the workspace revision for `expected_revision`. Each call creates an isolated copy of the current candidate catalog and seeded world. Reads report plan, steps, elapsed time and total count. Choose a preview size between 1 and 200 rows. The preview can hold up to 4 MiB of SQL values. The `more` flag indicates a capped preview. Validation checks the full result against the profile's byte limit. Commands must satisfy every affected-row check. A successful rehearsal reports the diff and rolls back.

Set the contract's `budget.class` to `interaction`, `background`, `frame` or, for writes, `command`. Optional `max_steps` and `max_rows` can tighten the profile limits. Use `fixtures` for typed parameter maps. Frame reads require at least one map, such as `[{}]` for an input-free query. The [leaderboard fixture](test_esql_query.py) declares `"sizes":{"world.score":{"expect":50000}}` in the profile and this budget in the read contract.

```json
{
  "class": "frame",
  "max_rows": 100,
  "max_steps": 1500,
  "fixtures": [{"target":{"type":"integer","value":"17"}}]
}
```

The build loads `seeds/benchmark.sql` only in the disposable benchmark database. Set `benchmark` to true for the same setup in `query_run`. Each declared table must reach its expected size. Compare plans and steps before and after indexing on the same fixture. VM counts can vary by SQLite build and query shape. Verify the consuming runtime independently.

Run `python -B -m unittest discover -s Tools -p "test_*.py" -v` from the plugin source tree. The tests use disposable files and stop only test processes they launched.
