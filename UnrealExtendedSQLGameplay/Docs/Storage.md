# Saving and upgrading a gameplay world

## Open or upgrade

Use **Open Gameplay World** for the current version. The opener compares the staged feature names, versions and registered operations with the loaded modules before it publishes the session. It requires the managed world version from [the release history](../Source/ExtendedSQLRules/Private/ESGReleases.cpp). Extra project tables or a custom world seed need a project-owned release history.

To move a managed version 1, 2 or 3 save to version 4, follow these steps.

1. Keep the old executable, staged content and save. Stop admission, drain live writers and in-flight requests, and close the profile on every owner.
2. Stage version 4 for the same profile. Call **Upgrade Gameplay World** on the host. Supply the original slot as the source and a fresh slot for the candidate. The operation runs synchronously. Schedule it during loading. A fresh slot also keeps rollback possible.
3. On success, call **Open Gameplay World** with creation disabled for the candidate. Check the project’s references, balances, permissions and outstanding operations, then select that slot for play. The upgrade preserves the world identity, scope revisions, clock and original receipts. Keep the original request ID and input when recovering an outstanding operation.
4. If preparation or validation fails, keep the candidate out of use. For rollback, use the old executable, catalog and untouched original together. The old executable cannot use the upgraded slot. Decide how to reconcile any later external results before reverting a world that already accepted new work.

The [migration test](../Source/ExtendedSQLRules/Private/ESGStorageTests.cpp) creates a real managed version 1 file, injects a failed final check, prepares another slot and compares the source bytes. It also upgrades a populated version 2 file and verifies both attachment tables start empty. It checks a second open, old receipt recovery, conflict on changed input, type preservation and refusal of a downgrade. The schema migration transfers stored values. Projects own changes to the meaning of their authored identifiers and any new default values.

## Recovery qualification

Run `UnrealExtendedSQLGameplay.Rules.UpgradeRecovery` to check every supported source layout. The test runs a ten-tick job in the current scheduler, pauses after four ticks and writes the module document to a real managed v1 database. It stages independent v2, v3 and v4 images through the release history. It retries a refused candidate from each source, compares its original bytes, checks world identity, and rejects each attempted downgrade. The v4 source exercises current-version preparation. This tests historical storage layouts with a current job payload. Keep additional fixtures for any project-specific changes to old job definitions.

After a large clock jump, the test resumes each candidate independently. It closes and reopens before the due boundary, checks the fifth and sixth ticks, reopens again, retries the same wake and then submits a fresh wake. SQL must contain exactly one completion and the seven-unit payment.

## Records and authority reads

All rows are private to the authority. Use `ESG::Submit` for mutations. Every writer must advance the scope revision through that API. The first plan reads the scope as a whole. Later plans check the revision and the prior receipt and use the rows in memory. A commit replaces only the rows that it changed, and a worker frees the old ones. Up to 64 scopes of a session stay loaded. A damaged record refuses every plan of its scope as `incompatible_state`, and `Where` and the log name it. After evaluation, the worker compares the revision and stores only changed keys in batches of up to 96 rows per statement. The receipt belongs to the same transaction.

| Table | Record identity | Stored value |
| --- | --- | --- |
| `rule_scope` | scope | Revision and clock in milliseconds |
| `rule_receipt` | scope, issuer, request | Canonical input and terminal result |
| `rule_state` | scope, module | Version, scalar fields, arrays and empty object shapes |
| `rule_fact` | scope, owner, fact | Exact integer amount |
| `rule_event` | scope, sequence | Name, time and checked payload |
| `rule_record` | scope, module, family, entity | One keyed value under `v`, including nulls, booleans and nested documents |
| `attribute_owner` | scope, owner | Generation, revision and private owner metadata |
| `attribute_value` | scope, owner, field | Field revision, final amount, rounded amount, optional integer units, optional share and remaining field metadata |
| `attribute_source` | scope, owner, provider, source | Stable sequence and the ordered modifier parts |
| `sql_attachment_index` | attachment key | Revision, stamp and byte count |
| `sql_attachment_data` | attachment key | Bounded payload linked to the index by a cascading foreign key |

World version 4 moves the `attributes/owners` family out of `rule_record`. Each active field and each provider contribution now has its own primary key. The owner keeps the dependency index, pending upgrades and any quarantined set. Regular field bodies omit all five extracted numbers. SQL null means the field has no units or share. An empty pool retains its explicit zero. A field change, a source withdrawal or the retirement of an owner shares one transaction with its scope revision and receipt. A newly assigned owner can reuse an ID with a fresh generation. The removed fields and sources cannot reappear on reopen.

Every module header carries the number of the row layout in `version`. This build writes 4 and reads 2 and 3 as well, so a world of an earlier build opens directly and its rows change to the new layout as plans touch them. The rows of 3 and 4 look alike, but a build that writes 3 does not know what definitions can say since then. The first plan that changes something raises all headers of the scope. From then on an earlier build refuses that scope as `incompatible_state` instead of misreading it. Keep a copy of the file if you may have to go back. This build treats a higher number in the same way, and `Where` names the module.

The codec checks module headers before owners and then attaches field and source rows. It rejects a second copy of a number in JSON, a legacy owner envelope or a child with no parent. The [row tests](../Source/ExtendedSQLAttributes/Private/ESGAttributeRowsTests.cpp) exercise zero, fractions, refusal, replacement and removal. Plan a scope against the number of individual fields and contributions. A save that formerly fit in a few owner documents can exceed the row limit after the split. The version 4 upgrade rejects a scope above 8,192 rows. Receipts and attachment data sit outside that count.

Version 4 retains the [Extended SQL attachment store](../../UnrealExtendedSQL/Source/ExtendedSQLNet/Private/ESQLAttachmentStore.cpp) for large values. Trusted providers may append bound statements to `FESGContext::ExtraWrites` during database evaluation. Only an accepted plan includes these writes in its revision check and receipt transaction. Preview validates the same statements and rolls them back. Pure evaluations and isolated questions have no write buffer. Keep binary payloads out of scope snapshots and public projection data.

A watch over only `rule_read`, `rule_fact`, `rule_world` and `rule_now` collects literal owner and key pairs, including questions in computed bounds. Its SQL read uses the same snapshot for those keys, the scope revision and clock. The [indexed watch test](../Source/ExtendedSQLRules/Private/ESGWatchReadTests.cpp) compares this with a full read. Custom questions and other providers use the full scope. Most mutations read the full scope. A trusted `attribute_settle` batch containing only owner-local changes and payments skips decoding and re-encoding unrelated owners, their fields and their sources and serializing old events. Excluded records still count against the scope limits. Conditions, opaque host resolvers, modifier edits and arbitrary plans use the complete state.

### Preparing a write on the SQL worker

Eligible plans use [WriteProjected](../../UnrealExtendedSQL/QueriesAndSaves.md#prepare-and-commit-in-one-worker-request) to read detached rows, prepare the plan and commit its guarded command in one trip through the authority queue. The read retains its byte charge. The worker cannot touch a UObject, consult changing host state, enqueue work or deliver a callback to the caller. The game thread publishes committed changes and delivers the answer. Live save collectors, competing plans on the same scope and requests that must advance the host clock keep the separate `ReadProjected` and write calls.

* A trusted `attribute_settle` with up to 128 independent whole-pool additions can read just the affected values. The [query](../Source/ExtendedSQLRules/Private/ESGFrame.inl) measures static rows once. A committed numeric update can reuse their row count, byte total and largest value while the session and scope revisions match and no work is pending. A separate SQL write, a reload or a changed scope causes a new measurement. Every request still checks the changing rules header and retained event window. Custom triggers on the tables being written require ordinary settlement. Near a size limit it falls back to a full read. A prior receipt, pinned history, a repeated owner, a boundary event, a dependent field or a nonstandard modifier also selects ordinary settlement.
* For eligible `effect_advance` calls, Rules captures only the plan entry, the advance handler and the attribute modifier on the game thread. The [eligibility check](../Source/ExtendedSQLEffects/Private/ESGEffectProjection.cpp) examines the detached image before dispatch. The handler cannot access project readers or call an arbitrary action. It uses the rows in memory when they are current. Use the measured worker time when choosing a size for the scope.
* Both paths check the same revision, use durable transactions and write the original request identity. A conflict retries against fresh state. An unrecognized shape, provider replacement or unsupported operation can never turn a partial draft into a commit. Check `FESGCost::bProjected` and `ProjectionUs` with host tracing enabled.

The [pool update](../Source/ExtendedSQLAttributes/Private/ESGAttributeFrames.cpp) orders independent writes by owner key after building the events, canonical request and reply in input order. When the field, amounts, bounds and field revision match, it binds owner names to a shared update. The list rounds up to the next multiple of 16 with nulls in unused slots. A separate owner update checks each generation and owner revision. Both updates must affect the expected number of rows or the [whole transaction rolls back](../../UnrealExtendedSQL/QueriesAndSaves.md#durable-commits).

The compiler generates nine private read contracts. `attribute_owner_read(scope, owner)`, `attribute_value_read(scope, owner, field)` and `attribute_source_read(scope, owner, provider, source)` each address one primary key. Use these for host diagnostics. Guest access goes through the authorized projection. For a consistent multi-row decision, use a single gameplay plan.

`rule_scope_read`, `rule_receipt_read`, `rule_fact_value` and `rule_entity_read` each return at most one row. Use `rule_history_range` to capture `trimmed` and `latest`. Pin `through` to that latest sequence for each `rule_events_after` call. Start `after` at the last acknowledged sequence and advance it to the last returned row. Each page holds up to 64 entries. A cursor before `trimmed`, a sequence gap or an early empty page requires recovery. A named read alone does not pin history.

## What one commit may cost

One large commit would hold up every later request of the session, so each has a limit. SQLite counts its work in steps. A new row costs about 25 of them, a changed one about 50.

| Commit | Steps |
| --- | --- |
| A plan for a guest, a pool frame, a page of the alarm or of `rule_page` that can still be divided | 30,000 (`ESG::PlanSteps`), some 600 to 1,000 rows |
| Any other plan of the host, the pages of `rule_open`, `rule_prune`, a page with a single piece of work, the live values of a save or a close | The limit of the session, 1,000,000 |

Beyond the limit the plan is refused as `plan_too_large`. Nothing was written, and the same request can come again. The alarm and `rule_page` try a smaller part by themselves. A native sender that can divide its work sets `FESGRequest::bDivisible` and does the same.

**Open Gameplay World** and the sandbox allow all of this. The staged profile has these budgets:

```json
"budgets":{"command_steps":1000000,"max_rows":8192,"max_statements":256,"read_steps":600000,"read_timeout_ms":1000}
```

A project that opens a session with a profile of its own calls `ESG::SetSessionLimits(Profile.Limits)`, or sets the same budgets in its file. With fewer than 1,000,000 `command_steps` there is one limit for everybody, guests included, and it is the one that the profile names. That is enough while a world is small. In a large one a rename, the live values of many writers or the first opening of an old save may then not fit. The log says so and names the limit.

## Independent pages

Use `rule_page` only when each unit can commit independently. Keep the original ordered source immutable for the life of its stream. This is a host operation. A nested page or one built by a guest intent resolver is refused.

```json
{"do":"rule_page","stream":"week_17","source":"roster_v3","after":0,"total":3,
 "units":[
   {"do":[{"do":"rule_change","owner":"ada","key":"wages","amount":4}]},
   {"do":[{"do":"rule_change","owner":"bo","key":"wages","amount":2}]}
 ]}
```

The response reports `through`, `committed` and `more`. For a full first page, send the last unit with `after` equal to 2 and a fresh request ID. If the reply is lost, retry the original request unchanged. Its receipt still names the full submitted input, even when only a prefix fit. The stream pins its issuer, source identifier and total. Use a different stream for a new source.

The executor can halve a page on a capacity failure or a confirmed worker budget rollback. A business refusal rejects the attempted page together. A unit may contain several actions. No action inside that unit can be split out. An unknown outcome requires reconciliation under the same key. A single unit may take all that the [session allows](#what-one-commit-may-cost). Beyond that it needs a smaller design.

Each submitted input must fit the request and receipt limits even when it can be divided. The scope itself must fit one bounded snapshot. Staged profiles allow 8,192 rows, 4 MB and 600,000 read steps. Avoid unbounded accumulation of records, completed stream IDs or active readers. [Clean up](HostWork.md#clean-up) finished ones. Keep durable receipts for the business lifetime of the right. See [page rollback tests](../Source/ExtendedSQLRules/Private/ESGPageTests.cpp).
