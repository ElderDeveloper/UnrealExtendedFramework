# Analytics Studio event format

The [sample](../Resources/Samples/TwoSessions.jsonl) exercises two formats. The [reader](../Source/ExtendedAnalyticsEditor/Private/Model/EASessionReader.cpp) produces an in-memory, allowlisted view. The [desktop journal](Recording.md) writes version 1. The existing Foundation File sink writes the unversioned format. The [editor library](Index.md) stores approved copies only after acceptance.

## Encoding and limits

Use UTF-8 without a BOM, one JSON object per physical line, with LF or CRLF. Blank lines count as malformed rows. The viewer rejects a row over 65,536 bytes excluding its delimiter. It checks UTF-8 and escaped surrogate pairs, duplicate decoded keys, JSON syntax and allowed types. Each object has at most 128 members, each decoded key at most 128 UTF-8 bytes. Arrays and nested payloads are rejected. The one nested object is the required flat `attributes` string map.

The editor reads 32 KiB chunks up to the file length observed on open. A combined selection over 16 files, 32 MiB, 50,000 processed rows or 1,024 distinct windows fails as a whole. The row limit includes invalid and duplicate records. Each live file can have one deferred tail. Closed files process a final unterminated record exactly once. A new preview starts from scratch.

## Identity and labels

| Field | Unversioned Foundation File | Version 1 |
|---|---|---|
| `schemaVersion` | Absent | JSON integer 1 |
| `sessionId` | Nonzero hyphenated UUID | Same |
| `sequence` | JSON integer token from 1 through 9,007,199,254,740,991 | Quoted canonical decimal from "1" through "9223372036854775807" |
| Project | `attributes.project` or the supplied legacy fallback if empty or absent | Required top-level `projectId` |
| Capture | One synthetic `legacy` window per project and session | Required top-level `captureId`, a nonzero hyphenated UUID |
| Labels | Promote valid `attributes.build` and `attributes.platform`. Unknown values display as a dash. | Require top-level `build`, `platform` and `environment` |
| `timestamp` | UTC `YYYY-MM-DDThh:mm:ss[.fraction]Z`, calendar-valid with 1–9 digits if fractional | Same |
| `name`, `attributes` | Approved event name and flat string map | Same |

UUIDs normalize to lowercase. The sequence token must contain decimal digits only, without leading zeros. Identities never pass through a floating-point conversion. Unversioned rows containing versioned identity or label fields at the root are rejected. Unknown versions are rejected. Labels are unverified source claims. A capture ID alone establishes neither permission nor a complete recording.

Example from the second window, with sequence 3 absent.

```json
{"schemaVersion":1,"projectId":"sample-game","sessionId":"22222222-2222-4222-8222-222222222222","sequence":"4","captureId":"aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa","timestamp":"2026-12-30T10:20:33.000Z","build":"playtest-43","platform":"Linux","environment":"playtest","name":"design_event","attributes":{"category":"tutorial","action":"hint_opened","value":"1","unit":"count"}}
```

## Field policy

Identifiers are 1–64 ASCII letters, digits, dots, underscores or hyphens. Consecutive dots and trailing dots are invalid. Build labels also permit `+`. Event names allow 128 characters and are case-sensitive. Only listed names or explicitly approved `ExtraEventNames` are admitted. Extra names receive no implicit report role. Review custom codes in project settings. Approval to record a name and approval to import it are independent.

| Built-in name | Meaning and helper fields |
|---|---|
| `session_start`, `session_end` | Foundation boundaries, optionally `durationSeconds` on end |
| `level_started` | A distinct `attempt_id` for one `level` |
| `level_completed`, `level_failed` | Same keys, elapsed `duration_ms`, signed `score` and a controlled `reason` for failure |
| `resource_source`, `resource_sink` | `currency`, positive `amount`, `scale`, `reason`. Helpers accept 1 through 10¹² whole units at scale 0. Direction comes from the event name. |
| `design_event` | `category`, `action`, `value`, `unit`. Helpers accept signed integers from −10¹² through 10¹². |

The reader retains identifier values for `level`, `map`, `attempt_id`, `reason`, `currency`, `item_type`, `item_id`, `category`, `action` and `unit`. Integer strings must be canonical signed 64-bit decimals. Durations are nonnegative, amount positive and scale in 0–18. Imported `value` permits a finite JSON decimal string up to 64 characters. A present but invalid approved field rejects its row.

The reader validates and omits string `userId`, unknown optional scalar members and other string attributes. Omitted fields are counted on parsed rows before duplicate resolution. No rejected source text enters the preview. Use only pre-agreed game codes. Even a valid identifier could contain private data. Never send player details, secrets, free text or purchase receipts. Source files remain under the original recorder's policy.

## Action keys for recording

Use these case-sensitive keys in [Action Owners](Recording.md#choose-an-owner-for-each-event). Replace each placeholder with a project identifier from the field policy. Slashes separate the parts. Wildcards are unsupported.

| Key | Example | Covers |
|---|---|---|
| `attempt/<level>` | `attempt/harbor.1` | The whole attempt, from start to completion or failure |
| `resource_source/<currency>/<reason>` | `resource_source/gold/reward` | Grants of any positive amount |
| `resource_sink/<currency>/<reason>` | `resource_sink/gold/shop` | Spending, independently of grants |
| `design_event/<category>/<action>` | `design_event/ui/zoom` | The same action across measurements and units |

An action key selects a producer before submission. It adds no field to the journal. Repeated actions from that producer still receive separate sequence numbers. Foundation uses the actual gameplay tag as a forwarded event's name. To admit a custom tag, approve the exact name in `ExtraRecordedEventNames` for recording and `ExtraEventNames` for preview. The field policy still applies. Only legacy imports use the role mappings below.

## Legacy mapping profile v1

In **Analytics Studio → Legacy Mapping v1**, set `EventRoles` from a stable legacy event name to one of the eight built-in names above. For example, map `Progress.Died` to `level_failed`. Canonical names cannot be reassigned. Only the following explicit `FieldAliases` pairs are supported. A row supplying two keys for the same destination is rejected. Version 1 input ignores legacy aliases and cannot inherit a different role from the profile.

| Legacy source | Approved destination |
|---|---|
| `level_id`, `stage`, `stage_id` | `level` |
| `attempt`, `run_key` | `attempt_id` |
| `failure_code`, `reason_code` | `reason` |
| `elapsed_ms`, `points`, `currency_code`, `quantity`, `map_id` | Respectively `duration_ms`, `score`, `currency`, `amount`, `map` |

The editor normalizes on first preview. Reopen after changing a policy. Accepted copies already contain canonical labels. Changing a mapping cannot reinterpret an older accepted copy. Resolve conflicting keys by reviewing the original sources. No arbitrary remapping of excluded text or account fields is permitted.

**Budgets** — Up to 128 extra approved names, 128 legacy event roles and 16 aliases. A single preview has at most 50,000 rows and a library has at most 200,000 physical rows. Dimension cardinality can reach that row count. Keep the vocabulary of levels, currencies, item types, reasons, units, categories and actions fixed in the game. The plugin enforces label syntax, row budgets and field approval. It cannot decide whether a valid code is personal data. Use attempt IDs for joining only and use numeric measurements for continuously varying values. The dashboard flags fewer than five resolved attempts as a small sample. Source details show up to twelve examples of each label type.

## Ordering and counts

- The [importer](../Source/ExtendedAnalyticsEditor/Private/Model/EASessionImport.cpp) identifies each event by **project, session and numeric sequence** across files. An identical approved record counts once. If approved variants disagree, including a change of capture ID, every occurrence for that key is rejected and counted as conflicting. File order cannot select a winner.
- Group accepted events by project, session and capture, then display ascending numeric sequence. Gaps count jumps between adjacent visible sequences. They can reflect filtering, other capture windows or withheld events. They provide no proof of loss. Missing markers are shown separately.
- Match on **level and attempt ID** within a single window. The first start and first subsequent terminal count. Missing keys, repeated starts and unpaired terminals remain visible as unmatched events. A missing terminal leaves an attempt unfinished. Legacy windows cannot verify account continuity.
- Win rate is completions divided by completions plus explicit failures. Completion per start includes unfinished starts in the denominator. Omit rates with zero denominators. Search and failure filters narrow visible rows without changing these counts.
