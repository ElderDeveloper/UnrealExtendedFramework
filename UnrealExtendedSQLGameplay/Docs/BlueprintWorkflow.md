# Light a beacon from Blueprint

A harbour keeper asks the player to relight a signal. A conversation adds two light units. A quest awards four more, then a chest opens when the light reaches seven. All three features use the same question and action.

The complete [Beacon.json](../Source/ExtendedSQLRules/Private/Tests/Beacon.json) recipe is the input for this guide and the [automation test](../Source/ExtendedSQLRules/Private/ESGExtensionWorkflowTests.cpp). The project needs no C++ to define the question, register the action or run the sequence. The file lives in the test source tree. The shipping runtime does not look for that file.

## Set up the host

Enable UnrealExtendedSQLGameplay and its [dependencies](../README.md#first-run). Use an isolated project for this exercise. Add the features to the project's `Config/DefaultGame.ini` and restart.

```ini
[ExtendedSQLGameplay]
+Features=dialogue
+Features=quests
+Features=loot
```

In a server-side Blueprint, start from **Begin Play** on a Game Mode. Call **Is Gameplay Feature Loaded** for each of the three feature names. If all are true, call **Open Gameplay Sandbox** once with profile `beacon`. Stop on failure. This disposable session lasts until shutdown.

Create a string array for request IDs and a matching string array for plans. From PowerShell in the plugin directory, use this command to print the values to paste into their defaults. Each line contains one ID and one JSON object. Copy only the JSON object into the corresponding plan string. Store these defaults in the project Blueprint.

```powershell
$recipe = 'Source/ExtendedSQLRules/Private/Tests/Beacon.json'
$rows = (Get-Content -Raw -LiteralPath $recipe | ConvertFrom-Json).rows
foreach ($row in $rows) {
    Write-Output ($row.id + ' ' + ($row.plan | ConvertTo-Json -Depth 32 -Compress))
}
```

Create an integer index starting at zero and a custom event that submits one **Run Gameplay Plan** call using the arrays at that index.

| Pin | Value |
| --- | --- |
| Profile | `beacon` |
| Scope | `harbour` |
| Issuer | `ada` |
| Request ID | The current row ID |
| Plan | The corresponding plan string |
| World Milliseconds | 0 for this fixed-clock exercise |
| Expected Revision | −1 |
| Preview | false |

Connect **Completed** to **Break ESG Receipt**, print **Output**, increment the index and call the custom event again only while the index is in range. On **Refused** print the row ID, **Reason** and **Failed Step** when present, then stop. Run one submission at a time. The quest must see the committed conversation before it advances.

Keep the issuer, request ID, plan and expected revision together on retry. After a terminal refusal, fixing the underlying state requires a new request ID. For a real player use the authenticated identity on the host. Never submit plan JSON supplied by a guest.

## Follow the decisions

The first two rows install the definitions in this scope. Here are those two **Plan** values.

```json
{"do":"rule_define","name":"custom_has_light","version":1,"params":{"needed":"int"},
 "condition":{"ask":"rule_read","key":"light","at_least":"$needed"}}
```

```json
{"do":"rule_define","name":"custom_add_light","version":1,"params":{"units":"int"},
 "actions":[{"do":"rule_change","key":"light","amount":"$units"}]}
```

Both definitions have version 1. Calls use exact integer parameters. Keep a version immutable and choose a new version for a new contract. The fact defaults to the issuer's own balance.

| Request IDs in order | Result | Light |
| --- | --- | ---: |
| `question`, `action` | Register the two definitions | 0 |
| `spark` | Give the player the initial spark | 1 |
| `keeper` | The quest's `start_when` requires one unit | 1 |
| `conversation`, `answer` | The dialogue step checks one unit, adds two and ends with `promised` | 3 |
| `credit`, `oil` | The quest reads the completion event. Its reward requires three units and adds four | 7 |
| `chest`, `offer` | The table entry requires seven. Deferred opening rehearses the action | 7 |
| `take`, `balance` | Collection checks eligibility again, then adds eight once | 15 |

Use **Ask Gameplay Rule** on the same host with profile `beacon`, scope `harbour`, issuer `ada` and the following **Condition** string.

```json
{"ask":"custom_has_light","version":1,"needed":7}
```

On **Answer** check **Known** before reading **Pass**. A false result at three and a true result at seven are both known. For a changing display use [Watch Gameplay Rule](Extensions.md#install-a-question-and-an-action) and cancel on exit.

To test a stale offer pause after `offer`. Submit `{"do":"rule_change","key":"light","amount":-1}` with ID `douse`. Send the `take` plan with ID `stale`. It should be refused with `stale_build` and leave six units. Restore one unit with ID `relight`, then continue using the original `take` ID. Retrying `take` returns its existing receipt. The final total remains 15.

## Reject a misspelled row before staging

Use Python 3.11 or newer. Run this from the plugin directory with a fresh scratch location. The staging command audits the recipe before publishing its generated catalog.

```powershell
$recipe = 'Source/ExtendedSQLRules/Private/Tests/Beacon.json'
$scratch = Join-Path $env:TEMP ('Beacon-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $scratch | Out-Null
python -B Tools/gameplay.py stage "$scratch/Content" dialogue quests loot --id harbour --plans $recipe
```

The audit lists 12 rows, two definitions, four uses of `custom_has_light` and three uses of `custom_add_light`. To test failure, change a copy and stage to a different empty path.

```powershell
$bad = Get-Content -Raw -LiteralPath $recipe | ConvertFrom-Json
($bad.rows | Where-Object id -eq 'chest').plan.entries[0].actions[0].do = 'custom_add_liht'
$bad | ConvertTo-Json -Depth 32 | Set-Content -LiteralPath "$scratch/wrong.json" -Encoding utf8
python -B Tools/gameplay.py stage "$scratch/Rejected" dialogue quests loot --id harbour --plans "$scratch/wrong.json"
if ($LASTEXITCODE -eq 0) { throw 'The wrong operation passed the audit' }
```

The diagnostic includes `chest.plan.entries[0].actions[0].do unknown custom_add_liht version 1`. Treat a nonzero staging exit as a build failure. A misspelled question produces a separate path ending in `only_when.ask`. Keep the scratch outputs out of the project and remove them when finished.

The development automation case `UnrealExtendedSQLGameplay.Rules.ExtensionWorkflow` exercises the Blueprint-callable nodes with the same recipe in an isolated game instance. It checks committed receipts independently, including stale collection, a missing version, a question used as an action and a wrong parameter type. It does not compile or play a saved Blueprint graph.
