# Test rules without C++

A scenario is a JSON file with steps in the order in which they happen. Pass `-ESGScenarios=<folder>` when starting the editor. The automation group `UnrealExtendedSQLGameplay.Played` discovers JSON files recursively under that folder. Keep unrelated JSON outside it. Give each file a `steps` array and use the fields below to describe each action and expected result.

Every plan runs six times: in memory, in memory after a save round trip, as a preview, in a database that is closed and opened again after each step, again under the same request, and finally the complete state in memory is compared with the one in the file. Any difference fails the test, also one that you did not ask for.

## Try the gate repair

[RepairGate.json](../Tests/Scenarios/RepairGate.json) starts with three planks. The first repair takes two planks and then fails because there is no rope. The following reads require all three planks to remain and the repair count to stay at zero. After adding one rope the same plan must finish with one plank, no rope and exactly one repair.

Run from this plugin's directory with a project that enables Rules. Set `$Editor` and `$Project` to the paths of UnrealEditor-Cmd.exe and the host project file.

```powershell
$cases = (Resolve-Path Tests/Scenarios).Path
$output = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ([guid]::NewGuid().ToString('N')))
& $Editor $Project -unattended -nop4 -nosound -nullrhi -NoSaveConfig -ESGVerifyImages `
    "-ESGScenarios=$cases" "-ESGScenarioLog=$output" "-ReportExportPath=$output/Report" `
    '-ExecCmds=Automation RunTests UnrealExtendedSQLGameplay.Played' '-TestExit=Automation Test Queue Empty'
if ($LASTEXITCODE) { throw 'Scenario failed' }
Get-Content -LiteralPath "$output/RepairGate.txt"
```

The Win64 UE 5.8.4 run on 30 December 2026 passed all nine steps. The second answer had `reason=insufficient`. Steps three and four confirmed that the first attempt rolled back. See the [integration record](../../Tests/IntegratedVerification.md#sql-authoring) for the broader checks.

## Write another scenario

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
| `world` | Changes the world facts of `rule_world` and `rule_found`. |
| `wake` | True settles everything that is due by itself until now, in the order of the [alarm](HostWork.md). `events` names what must happen meanwhile. |
| `content` | SQL statements that change the [database of the editor](Content.md), then the world is closed and opened with it. `out` is compared with the report. An empty list only opens it again. |

A value `"@answer.quote"` in a plan is that field of the last answer, also a deeper one such as `"@answer.tap.offer"`. So a step sends back what a player was shown.

At the top level `content` names a database of the Gameplay editor whose definitions the world begins with, by its full path. `world` declares facts, for example `{"distance":{"version":1,"values":{"gate":3}}}`, or with `found` who is there: `{"allies":{"version":1,"found":{"ada":["bo","cy"]}}}`. `seed` changes the draws, `memory_only` leaves out the database and `no_reopen` keeps it open for long cases. Rolls repeat for the same seed.

With `-ESGScenarioLog=<folder>` each file leaves its answers and events there, one line for each step. That is the quickest way to write a new one: play it without expectations first, read, and then write down what is right.

Add `-ESGVerifyImages` to run every plan twice, on shared rows and on a private copy, and to compare the rows in memory with the file after each commit. Use it for your own native features: it finds a handler that changes a row in place.

A handler can also keep a pointer into a row that a later step replaces. Usually nothing happens, and one day the game reads something else there. Start the editor with the engine flag `-stompmalloc`, and it ends at the very line that reads such a pointer. The start takes two to four minutes and needs much memory, so run one feature at a time.
