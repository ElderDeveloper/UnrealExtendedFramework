# Event triggers

A trigger watches the recorded events of one scope and runs a plan when they complete a pattern. Its place in the event log, the evidence it holds and the outcome commit together. A crash neither loses an event nor pays twice.

## Three bells in fifteen seconds

```json
{"do":"rule_trigger","trigger":"bells","event":"bell_rung","revision":0,
 "holder":"scope","distinct":"bell","count":3,"within":15000,"repeat":"always",
 "actions":[{"do":"rule_change","owner":"shrine","key":"open","amount":1}]}
```

Two players ring `a` at 0, `b` at 5,000, `a` at 10,000 and `c` at 20,000. Every bell keeps its latest time, and the window includes both ends, so `b` still counts and the shrine opens. With `c` at 20,100 only two bells are left. When nobody rings again, the window closes by itself and reports `trigger_lapsed`.

| Field | Meaning |
| --- | --- |
| `event`, `filter` | The event name and fields that must match. A list accepts any of its values. A path such as `payload.depot` reads a nested field. |
| `holder` | Who collects: `actor` (default), the [`person`](Rules.md#what-an-event-is-about) whom the event is about, every member of an event's `roster`, or `scope` for all together. |
| `per` | Up to four event fields that separate the progress, for example `["payload.depot","payload.season"]`. |
| `count`, `distinct` | How many events are needed, up to 64. With `distinct` the values of that field must differ. A repeated value only renews its time. |
| `order`, `by` | Instead of a count: the exact sequence of values of the field `by`. A wrong value keeps the longest end that still begins the sequence. |
| `within` | World milliseconds between the first and the last event, by their own times. An event of late work that lies further back does not count. |
| `keep` | World milliseconds that a beginning waits for its next event. After that it is forgotten as a whole. |
| `repeat` | `once` (default) or `always`, for each holder and group. |
| `count_when` | A condition, asked as the holder when the event is read. False skips the event. Without an answer the event waits, and later ones of the same progress wait behind it. |
| `actions` | The plan, up to 64 steps. It runs as the holder, or as the author of the trigger when the holder is `scope`, and `"@issuer"` names whoever it runs as. `"@event.field"` inserts a value of the event that completed the pattern. `"@event.amount"` of an event without an amount is 1. |
| `after` | Start after this event number instead of now. The log must still hold everything behind it. |
| `visible` | `holder` or `all` shows the progress in `rule_triggers_view`. |

Pass the current `revision` to change a trigger. A changed pattern starts to collect again with the next event. What happened before does not count for it, read or not. What was granted stays granted, and a plan that is already earned keeps its own actions. A plan may define, change and stop triggers, also its own. New actions count at once, also for the other members of a roster whose event is just being read. `{"do":"rule_trigger_rename","trigger":"bells","to":"tide_bells"}` changes only its name: what it has not read yet, has counted and still owes goes along. In the actions of a trigger that a plan defines, `"@event.field"` means the event of that inner one.

## How long a beginning stays

Each holder and group that has begun keeps a row until its pattern is complete, `within` or `keep` ends it, or the trigger changes or stops. Without `within` and `keep` it stays for ever. A trigger that counts three hits on every wolf then keeps a row for each wolf that was hit once and got away, and thousands of them fill the scope. So give such a trigger one of the two. `trigger_crowded` reports when the rows of all triggers reach a quarter and a half of what the scope may hold, with the trigger that has added the last one and the number of its own rows.

A window that ends without another event reports `trigger_lapsed`. When a trigger stops or gets another pattern, its rows count for nothing from that moment. They leave with the next wakes, up to 256 at a time, so the plan that ends a trigger stays small.

## When a plan is refused

The reward stays owed. `trigger_owed` reports it once, and it is tried again after 2, 4, 8 seconds and so on, at most every 68 minutes. A free slot, for example, is enough for the next try. `rule_trigger_resolve` with the field `owed` of that event tries it at once, and `"forfeit":true` writes it off. `rule_trigger_stop` ends the trigger. Owed plans stay unless you add `"forfeit":true` there too. One holder can have 64 plans owed for a group, and a scope 1,024. Beyond that a completed pattern is reported as `trigger_skipped` with `owed_full`.

An event that matches but cannot count is reported as `trigger_skipped` with its reason, such as a missing field. `trigger_waiting` names a `count_when` that is broken, for example because it compares a number with a text. Its events wait until you change the trigger, up to 64 for one progress. The next one is reported with `waiting_full`. A plan may cause the event that its own trigger waits for. After eight such rounds from one cause the next event is skipped as `chain_limit`, and nothing reacts to that report. A trigger never hears the draws of its own `count_when`. A draw in the condition of another one, a job that the plan puts up and that is due at once, and what another feature does at the end of the same wake belong to the round that has caused them. An authored event cannot use field names that begin with a tilde. They mark such chains.

## Who runs it

`rule_wake` reads events and settles triggers after due jobs and offers. The [scope alarm](HostWork.md) does this by itself. One call handles `limit` events, holders or windows that have ended, and the next call continues exactly there. A plan or a `count_when` that does not fit behind the others waits for the next call. A reader that falls behind keeps the events that it still needs. After 4,096 of them new events are refused with `reader_behind`, so let the alarm run while triggers exist.

The scenarios under `Tests/Scenarios/triggers` play every field above, with the numbers of this page.
