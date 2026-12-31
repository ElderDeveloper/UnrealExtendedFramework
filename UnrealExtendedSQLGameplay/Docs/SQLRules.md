# Project SQL Rules

Create a server-only scalar question and a checked action in a project-owned [Extended SQL source profile](../../UnrealExtendedSQL/Tools/README.md). Use one profile for catalog, durable world, gameplay relations and project tables. Keep the generated gameplay distribution intact. The `test_extended_bundle` example composes the gameplay schema, queries and catalog for Rules and Quests in a temporary project profile, extends both table lists, and stages the combined result.

A session can install one registry with 1 to 1,024 rules. The generator and the session both limit the complete UTF-8 document to 4 MiB, including whitespace. Keep each rule's callers, parameter bindings, allowed choices and execution budget specific to its task. Adding rules does not change command or plan budgets.

## Guild example

Add `guild` to `databases.catalog.tables` and `reputation` to `databases.world.tables` in the project profile. Create these four files in that profile and save the catalog row separately.

`schema/guild.sql`

```sql
CREATE TABLE guild(guild_id TEXT PRIMARY KEY) STRICT, WITHOUT ROWID;
```

`rows/guild.rows.sql`

```sql
INSERT INTO guild VALUES('couriers');
```

`schema/reputation.sql`

```sql
CREATE TABLE reputation(
  player_id TEXT NOT NULL, guild_id TEXT NOT NULL,
  points INTEGER NOT NULL CHECK(points BETWEEN 0 AND 100),
  PRIMARY KEY(player_id,guild_id)
) STRICT, WITHOUT ROWID;
```

`queries/reputation_with.sql`

```sql
SELECT COALESCE((SELECT points FROM reputation
  WHERE player_id = :player AND guild_id = :guild), 0) AS answer;
```

`commands/earn_reputation.sql`

```sql
INSERT INTO reputation(player_id,guild_id,points)
SELECT :player,:guild,1 WHERE :player <> ''
AND EXISTS (SELECT 1 FROM catalog.guild WHERE guild_id=:guild)
ON CONFLICT(player_id,guild_id) DO UPDATE
SET points=points+1 WHERE points<100;
```

Use the following commands from the plugin directory. Replace `MySource` with the project source directory. Drafts go to standard output. Each draft proposes one entry and leaves unresolved fields as null.

```powershell
python -B Tools/sqlrules.py draft MySource queries/reputation_with.sql --label "Reputation with {guild}"
python -B Tools/sqlrules.py draft MySource commands/earn_reputation.sql --label "Earn a point with {guild}"
```

Review the entries and save `MySource/gameplay_rules.json` beside `profile.json`. The wildcard scope makes this guild reputation shared across scopes in this save. Use a specific scope to restrict access. Include and bind `:scope` in the SQL if rows must also be partitioned by scope.

```json
{
  "version": 1,
  "rules": [
    {
      "query": "reputation_with", "owner": "project", "version": 1,
      "label": "Reputation with {guild}",
      "missing": "You need {need} with {guild}. You have {have}.",
      "bind": {"player": "issuer"}, "pick": {"guild": "guild.guild_id"},
      "callers": ["rules"], "scope": "*", "budget": 1000, "answer": "int64"
    },
    {
      "command": "earn_reputation", "owner": "project", "version": 1,
      "label": "Earn a point with {guild}",
      "bind": {"player": "issuer"}, "pick": {"guild": "guild.guild_id"},
      "callers": ["rules"], "scope": "*", "budget": 1000,
      "expect_rows": 1, "refused_as": "award_unavailable"
    }
  ]
}
```

## Generate, validate and stage

```powershell
python -B Tools/sqlrules.py generate MySource
python -B Tools/sqlrules.py build MySource --out GuildRules.json
python -B Tools/sqlrules.py check MySource --registry GuildRules.json
```

- Generation validates every entry and rehearses its SQL before writing the adjacent `.contract.json` files. A read must return one non-null `answer`. A command must affect exactly one row and name a public refusal code. Supply `fixture` with representative parameter values for seeded cases, including a valid issuer if the table requires one. Rehearsal uses an isolated in-memory profile and rolls back writes.
- The compiler infers parameter types from column comparisons and bindings. Use `types` for unresolved parameters and `answer` for an expression. Supported types are `int64` and `text`. Every input is required. Each rule has exactly one issuer binding and at most one scope binding. Neither can appear as an editable parameter or label argument.
- Every editable text input must select a catalog TEXT primary key. The registry carries the actual allowed IDs from the compiled catalog, up to 4,096 per entry. Regenerate and verify the registry alongside any catalog update. The host checks the selected guild before a missing row may return zero.
- `callers` lists enabled gameplay providers. Use `rules` for host plans. A project without a gameplay feature catalog can check its own SQL using the Rules caller. Different owners cannot write the same table. Rules contracts cannot access private gameplay tables. Statement, parameter, scalar and row-change checks use the native Extended SQL tools. Budget is a positive VM instruction limit no greater than the profile limit or 100,000.
- To revise SQL, permissions or binding semantics, increase the entry version, review the change and run `generate MySource --replace`. The source digest detects changed SQL even if the pins match. Build and check reject stale contracts. Keep the registry outside the source directory and within 4 MiB.

Stage the checked project profile with [stage_catalog](../../UnrealExtendedSQL/Tools/README.md). Package the generated profile as UFS and supply the matching registry text through trusted project configuration. The registry is a separate artifact. Use **Open SQL Durable Profile** on the authority for this extended project schema, then **Install Gameplay SQL Rules** with the profile ID and the JSON text before submitting work. Install once per open session. A project that adds world tables owns its release history and migrations.

## Run a checked award

```json
{
  "sql_reads": {"standing": {"query": "reputation_with", "version": 1, "params": {"guild": "couriers"}}},
  "when": {"ask": "rule_scalar", "key": "standing", "at_most": 99},
  "do": [{"do": "rule_command", "command": "earn_reputation", "version": 1, "params": {"guild": "couriers"}}]
}
```

The writer rechecks the sampled scalar before committing. A lost reply retries the same request ID. The earning feature owns the separate delivery receipt if a new request could refer to the same delivery. See [Rules](Rules.md) for host submission.

Run `python -B Tools/sqlrules.py audit MySource plans.json` to resolve project calls in the host plan format. The report maps each use to its row and JSON path. Both sides of a branch must use the correct scope, caller, operation version and catalog choices. Keep the generated contracts and registry together. The loader compares the source revision inside each contract against the corresponding entry. The revision covers the allowed catalog values too. After changing a pick list, regenerate with `--replace`, restage the profile and rebuild the registry. A changed SQL definition also requires a higher contract version. A query or command cannot use the original issuer’s authorization while a nested feature is acting as someone else.

Run `python -B -m unittest discover -s Tools -p test_sqlrules.py` for draft, inference, schema, caller, budget, catalog, staging and version checks. Native automation `UnrealExtendedSQLGameplay.Rules.NamedProjectSQL` exercises the installed contract path.
