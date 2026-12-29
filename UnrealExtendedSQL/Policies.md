# Replication policies

The project compiles the same [policy](Source/ExtendedSQLNet/Public/ESQLPolicy.h) on both sides at a loading barrier. Pass trusted release DDL and one JSON document per published relation. Use a clean schema without seeds. Keep administrative tables outside the policy. Share the approved schema and policy inputs with guests only when those inputs are safe to distribute. The versioned policy identifies which data leaves the authority.

## Example

```sql
CREATE TABLE pilot(id TEXT PRIMARY KEY, crew TEXT, credits INTEGER,
                   profile TEXT, internal_note TEXT) STRICT;
CREATE INDEX by_crew ON pilot(crew);
```

```json
{
  "table":"pilot", "version":1, "key":["id"],
  "columns":["id","credits","profile"],
  "audience":{"kind":"everyone","owner_column":"id","group_columns":{"crew":"crew"}},
  "column_audiences":{"credits":"owner","profile":"everyone"},
  "json_columns":["profile"],
  "fields":[
    {"column":"profile","path":["rank"],"type":"string","audience":"everyone"},
    {"column":"profile","path":["tools",null,"id"],"type":"string","audience":"crew"},
    {"column":"profile","path":["tools",null,"level"],"type":"number","audience":"owner"}
  ],
  "branch_limits":[
    {"column":"profile","path":["tools"],"type":"array","audience":"crew"}
  ]
}
```

For Ada's pilot row, Ada can see credits. Members of the same crew can see the tool IDs, including Ada if her authenticated viewer belongs to that crew. Only Ada can see tool levels and only while she passes the crew limit. Other viewers receive the pilot ID and public rank. No one receives `internal_note` or the crew input column.

## Prepare and project

1. Call `Policy.Compile(Schema, Documents)` and stop on failure. The message names the member of the rule and the reason. An optional `FESQLPolicyIssue` returns the table, the member and the reason apart. Match `Policy.Fingerprint` at the handshake. It covers the policy files in deterministic order and the generated guest DDL. Changing a rule requires a new version. Whitespace changes can also change the fingerprint.
2. Run `Policy.CheckQuery(Sql, ContractJson, CatalogPath)` on the game thread for every guest read. It opens a disposable replica, prepares the SQL and checks the named contract. Validate server-only contracts on the server. Use nullable contract fields for conditionally visible results. A query that assumes every row has those fields can still fail at execution.
3. Call `PinResidents` once for the tables in `Policy.Columns` and supply the authenticated `FESQLViewer` from that same revision. Fill `Groups` from authority state. For an audience mapped to `"$owner"`, fill `OwnerGroups` using a single text value as each `FESQLKey`. An empty player ID grants no owner rights. Empty and missing group IDs match nobody.
4. Pass the pinned cut, compiled policy and viewer to the [channel](Streams.md) for the baseline and after each relevant commit or group change. The worker runs `ProjectPinned` before encoding the result. Keep the compiled policy immutable. For synchronous tools, `Policy.Project(Images, Viewer, Out)` accepts copied images. Both entry points share the same visibility checks. A pinned table is projected in an order that depends only on its visible keys, so rows that a viewer may not see never change the bytes of a transaction. `CaptureResidents` copies its rows in such an order too. Images from another source keep the order in which the caller supplies them. On failure stop sending until the source is consistent.
5. The guest tables have typed keys and an `esql_shown` integer. Its bits follow `Policy.Columns[Table]`, including the key columns. Read `Row.IsShown(Index)` before interpreting a null. A hidden column sends no value. A permitted SQL null has its bit set.

## Rules and limits

- Use STRICT tables, explicit primary keys in declared order, snake_case identifiers and at most 63 guest columns. Every projected non-key column requires an explicit audience. Unlisted tables and columns remain private. Owner and group columns are indexed text, using the leading position of the key or another complete index.
- Guests inherit ordinary indexes on visible columns, including nonunique versions of unique indexes. Partial and expression indexes, defaults, foreign keys, checks and triggers stay off the guest.
- List **every** JSON text column in `json_columns`. A regular text column passes its whole value when visible. Only listed, correctly typed leaves survive JSON filtering. A null path component visits every array member. `{"any":"key"}` visits every map key. Do not combine map and literal selectors at the same level. A denied branch hides its descendants. Empty branches and hidden array entries disappear.
- An ambiguous or malformed JSON cell is withheld. That includes what the engine's reader would accept, such as a comma before a closing bracket, a tab or line break inside a text, or `True`. The parser limits a wrapped cell to 1,048,576 characters, 20,000 tokens and 64 nested containers. It rejects empty field names and duplicate or case-colliding names. Preview grants cannot be published.
- A row condition currently supports an integer flag such as `"rows":"open = 1"` or `"rows":"open = 0"`. An audience such as `{"kind":"same_as","table":"bag","column":"bag_id"}` follows a visible parent with one type-matched key through an indexed column. Cycles fail compilation.
- For a custom audience, pass the project’s registered `FESQLAudienceRule` entries to `Compile`. The rule ID, version and ordered input columns must match. Keep the predicate deterministic and worker-safe. It sees only the selected values and trusted viewer context. The host keeps a decision until the row, the viewer or its parent changes.

## Combine parent visibility and a child rule

An item can require both a visible bag and an assignment to the viewer. Give the item this audience in its policy file.

```json
{
  "kind":"same_as", "table":"bag", "column":"bag_id",
  "rule":{"id":"assigned","version":2,"inputs":["viewer","id"]}
}
```

Register `assigned` version 2 with `FESQLAudienceRule::Inputs` in that order. A null, missing or hidden bag rejects the item before the callback. With a visible bag, the callback must also approve the item. Omitting `rule` keeps ordinary parent visibility. Changes to assignments belong on the resident child or in the trusted viewer so a projection can invalidate earlier decisions.

- The item inherits only the parent’s row visibility. Each non-key column, JSON leaf and branch limit on a `same_as` item can use `everyone` or `server_only`. Here `everyone` means viewers who passed **both** checks. Parent owner and group grants stay with the parent.
- Omit private inputs such as `viewer` from `columns`, or explicitly grant them `server_only`. The callback can read them even though the guest schema excludes them. Keys are visible on every admitted row. A table with a `server_only` row audience cannot serve as a parent.
- The standalone builder and live draft reject unknown audience members, malformed rule declarations, unsupported grants and missing, private or cyclic parents. Native compilation also requires exactly one registered callback matching the ID, version and ordered inputs. A failed compile invalidates the old policy. Stop publishing until it succeeds.

Run `UnrealExtendedSQL.Stress.ParentAudience` for the native regression and `python -B -m unittest test_esql_stress_policy` from `Tools` for the builder and draft checks.

## Edit rules

**Extended Framework → SQL → SQL Workbench → Replication** edits `policies/<table>.policy.json` of a project folder. The preview compiles the draft's rules with this same class and projects the draft's rows, so it shows what a guest receives. A change that does not compile stays in the window with the reason beside its field, and is saved as one undo step when it is complete. A table without a file has no rule and stays on the server.

- **Test viewers** chooses the table and columns with the players and their groups. The first guess comes from the rules. The choice is kept in the user's editor settings, not in a rule.
- **Edit as text** reaches everything that the format can say and the controls cannot make, such as any-key paths. The controls keep and show such parts.
- A custom audience is C++ code. Register it for the preview with `FESQLAudiences::Register` in [ESQLAudiences.h](Source/ExtendedSQLEditor/Public/ESQLAudiences.h), with the same rule that the game passes to `Compile`.

The HTML editor cannot run C++. It has its own copy of these decisions for its preview. `UnrealExtendedSQL.Window.Replication.PolicyCases` writes random rules, rows and viewers with the answers of the runtime to `Tools/test_policy_cases.json`, and `Tests/test_policy_parity.py` puts the page to the same questions.

The [native tests](Source/ExtendedSQLNet/Private/Tests/ESQLPolicyTests.cpp) exercise case-sensitive identities, crew changes, nested arrays and maps, withheld values, query preparation and linked row visibility.
