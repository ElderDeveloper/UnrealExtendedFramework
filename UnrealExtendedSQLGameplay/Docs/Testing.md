# Test rules without C++

A scenario is a JSON file with steps in the order in which they happen. The automation test `UnrealExtendedSQLGameplay.Played` plays every file under `Tests/Scenarios` of this plugin, and every file of your own folder when you start the editor with `-ESGScenarios=<folder>`.

```json
{"steps":[
  {"do":[{"do":"item_define","item":"ore","max_stack":20},{"do":"item_container_add","container":"bag","owner":"ada","slots":1}]},
  {"as":"ada","at":10,"plan":{"do":"item_give","item":"ore","count":5,"to":"bag"},"expect":"ok","out":{"count":5}},
  {"at":20,"plan":{"do":"item_take","item":"ore","count":9,"from":"bag"},"expect":"missing"},
  {"ask":{"ask":"item_count","from":"bag","item":"ore","at_least":5},"expect":"true"}
]}
```

Every plan runs six times: in memory, in memory after a save round trip, as a preview, in a database that is closed and opened again after each step, again under the same request, and finally the complete state in memory is compared with the one in the file. Any difference fails the test, also one that you did not ask for.

| Step field | Meaning |
| --- | --- |
| `plan`, or `do` with `when` | The plan of the host. |
| `as` | The issuer, `alice` by default. |
| `at` | World milliseconds, by default the time of the step before. |
| `expect` | `ok`, a reason, or `*` for any refusal. |
| `out` | Fields that the answer must contain. |
| `events` | Names of events that the plan must report, among others. An empty list means none at all. |
| `guest` | True runs the plan as the resolved intent of a guest. |
| `preview`, `revision`, `key` | Request fields. Repeat a key to test a retry. |
| `ask` | A condition instead of a plan. `expect` is `true`, `false` or `unknown`. With `visible` it is asked by a viewer who was granted exactly these questions. |
| `world` | Changes the world facts of `rule_world`. |

At the top level `world` declares facts, for example `{"distance":{"version":1,"values":{"gate":3}}}`, `seed` changes the draws, `memory_only` leaves out the database and `no_reopen` keeps it open for long cases. Rolls repeat for the same seed.

Add `-ESGVerifyImages` to run every plan twice, on shared rows and on a private copy, and to compare the rows in memory with the file after each commit. Use it for your own native features: it finds a handler that changes a row in place.

A handler can also keep a pointer into a row that a later step replaces. Usually nothing happens, and one day the game reads something else there. Start the editor with the engine flag `-stompmalloc`, and it ends at the very line that reads such a pointer. The start takes two to four minutes and needs much memory, so run one feature at a time.
