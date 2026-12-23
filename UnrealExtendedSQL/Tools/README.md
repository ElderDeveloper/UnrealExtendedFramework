# Catalog authoring

Use Python 3.11 or later with SQLite 3.37 or later and database serialization support. The Editor uses the UE 5.6 Win64 Python distribution. Only trusted project inputs belong here. Build and review run locally. The runtime and packaged game have no Python dependency.

## Build from a clean directory

From the plugin root, set `$InputTree` to a profile directory and `$Local` to an independent, writable **local** directory outside the tracked tree. The sample is under `Tests/Host/Database/Expedition`. Use a disposable copy for edits. Use the same Python and SQLite versions when comparing physical build bytes.

```powershell
python -B Tools/esql.py build --source $InputTree --out "$Local/builds/Catalog.db" --world-out "$Local/builds/World.sql" --manifest-out "$Local/builds/Manifest.json"
python -B Tools/esql.py init --source $InputTree --work "$Local/authoring"
python -B Tools/esql.py page --source $InputTree --work "$Local/authoring"
```

Each call returns a UTF-8 JSON object. Check both the exit code and `ok`. Use `--request path.json` for inputs and `--response path.json` for a fresh output outside the source and workspace. Do not use an input file as an output. The CLI does not check out files from Perforce. The Editor calls Unreal's provider before publication. Keep Git available on PATH for an indexed profile.

- Format 1 requires `profile.json`, one owner per table and a single `schema/name.sql` or `schema/name.generated.sql` per declared table. The manifest lists normalized file hashes and their combined revision. Unowned tables, orphan scripts, unresolved index stages and conflict markers stop the build.
- Catalog rows use `rows/name.rows.sql`. Keep generated inserts in primary-key order, use explicit quoted identifiers and one insert per line. Separate hand-written views, scripts and checks into `views/`, `scripts/` and `checks/`. Mark manual catalog tables in `databases.catalog.manual_tables`. The generator stops when it cannot reproduce the intended data without rewriting custom SQL.
- World tables are built separately, then initialized from `seeds/world.sql`. Query and command SQL files have a matching `.contract.json` with the same ID. Supported values are `int32`, `int64`, `double`, `bool`, `text` and `bytes`. Append `?` for nullable values. Final runtime checks happen when registering and executing each contract with SQLiteCore.

## Create and deploy a starter

The [editor setup wizard](../Studio.md#set-up-a-project) can create a project and update packaging settings in one pass. For automation, use `setup_project --source <project>/Database/sample_data` with a request containing `{"profile":"sample_data","durable":true,"preview":true}`. Inspect the returned file list and set `preview` to `false` to create the source. An identical request can reuse a previously created starter. The CLI leaves Unreal settings unchanged.

Use `stage_catalog` with the same source and a request containing `content` set to the absolute project Content directory and `source_revision` from setup or validation. The response names the profile directory and the active generation. Follow the [staging and recovery rules](../Studio.md#deployment-and-recovery) for UFS packaging.

## Edit, review and recover

For example, pass this request to `edit` in a disposable Expedition checkout.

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

For managed tables, send the same design and returned `expected_revision` (the preview's `revision`) to `schema_apply`. Rehearsal rebuilds the complete catalog in isolation and checks keys, references, queries and typed values. It refuses destructive changes and lossy conversions. Keep the generated SQL header and `columns/delivery.json` together. The header records the exact design. Handwritten tables can supply their own metadata. A new table, query or profile cannot use a name that Windows reserves for a device, such as `aux`, `con` or `nul`, because Git for Windows cannot add its files.

- `import` with `insert: true` accepts a subset of `columns` and corresponding typed `rows`. Omitted cells take managed defaults or SQL NULL. Existing primary keys are rejected.
- A CSV or JSON `import` compares the file with its own export and with the current draft. If both changed the same cell, the error names it and the reply lists the `conflicts`. Repeat the call with `choices`, where `local` is the value in the file and `source` the one in the draft. An edit that was discarded or undone after the export comes back with the file.
- A typed `export` returns an `export_id`. A typed `import` that sends it back is compared in the same way. Without it, or in another workspace, the given rows replace those of the draft.
- `json_tree` and `json_edit` take the table, typed key, column, expected cell and an array of literal path segments such as `["stop","1"]`. A root replacement uses `path: []` and `raw` containing JSON text. Other operations are `add`, `rename`, `remove`, `up`, `down` and `sql_null`. Supply `member` for a new object name. SQL NULL and JSON null are separate. Each field allows up to 1 MiB and depth 64. Use strings for exact IDs beyond the safe JSON integer range and for decimals that would round. Duplicate members and non-finite values fail.
- `paste` takes a starting column, table, `tsv` and ordered `targets` with a key and all original cells per row. It checks the entire rectangle before writing. Use CSV quoting with a tab delimiter. A JSON string containing the digits 42 is written as `"""42"""`. Use `\N` for SQL NULL.
- `undo` and `redo` restore schema, metadata and values together. Each stack keeps up to 16 snapshots with an 8 MiB budget, retaining at least the newest entry. Publishing, discarding and incompatible external changes end that history.

For project fields, declare `{"table":"mission","columns":{"reward":{"type":"extension","id":"credits","version":1}}}` in `columns/mission.json` and publish through the project editor. CLI build and rehearsal alone cannot execute native project validators. The editor checks a trial candidate before saving, verifies the same revision and content digest, then validates incoming merged values again before checkout.

## Query actions and fixtures

Use `visual_info` to list tables, key mappings and saved graphs in the current draft. Pass its revision as `expected_revision` and a `design` to `visual_compile`. Review the SQL, contract and complete returned graph, including retired IDs. For `visual_save`, pass that graph and **the compile result's revision** as `expected_revision`. The draft participates in undo, redo and reviewed publication. [Visual tests](test_esql_visual.py) show the graph format and composite joins.

Use `query_info` to list named contracts and defaults. For example, pass the following fields to `query_run` and set `expected_revision` to the returned `revision` to run Expedition's mission read.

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
