# Test the editor window against its page

The [gameplay editor](../../Docs/Editor.md) exists twice: as a page for the browser and as a tab in Unreal. The tab is made from the page, so the tests ask two questions. Is it made from the page of today, and does it behave as a browser does?

| File | Purpose |
| --- | --- |
| [test_slatepage.py](../../Tools/test_slatepage.py) | The generated files belong to the page of today, and a page that needs more than the window has is refused with its line. Part of `python -B -m unittest discover -s Tools`. |
| [ESGEditorTests.cpp](../../Source/ExtendedSQLGameplayEditor/Private/Tests/ESGEditorTests.cpp) | The automation tests below |
| [Workbench/profile.json](Workbench/profile.json) | Empty, writable item and desk tables for the [Workbench integration test](#workbench-integration-test) |
| [steps/day.json](steps/day.json) | At 1600 × 960, save the empty database, create and undo an item, visit every studio and start another empty file. |
| [steps/narrow.json](steps/narrow.json) | At 880 × 700, open an empty studio and check the database summary. |
| [differences.json](differences.json) | The only differences that are wanted, each with its reason |

## Automation tests

Use an editor project with both SQL plugins enabled. Set `$Editor` to the path of UnrealEditor-Cmd.exe, `$Project` to the project file and `$Work` to a fresh temporary test folder outside the project. Close the Gameplay Database tab before running tests in an open editor.

For unattended runs, give each process a private `-UserDir` and a distinct `-EditorLayoutINI` filename. Unreal uses the base filename to look up a saved Slate layout. Even with `-NoSaveConfig`, restoring the normal layout can reopen Gameplay Database at startup. Its page then occupies the one script context the tests need. Use the same isolation when running the full `UnrealExtendedSQLGameplay` suite.

```powershell
$Run = [guid]::NewGuid().ToString('N')
& $Editor $Project -unattended -nop4 -nosound -nullrhi -NoSaveConfig "-UserDir=$Work/$Run" "-EditorLayoutINI=ESG$Run.ini" `
    '-ExecCmds=Automation RunTests UnrealExtendedSQLGameplay.Editor' '-testexit=Automation Test Queue Empty'
```

| Test | What it does |
| --- | --- |
| `OddFiles` | Check that new files have a schema and no records. Save and reopen, drop files on the editor, and reject invalid and missing files. |
| `ProfileDocument` | Open the profile without a standalone file picker and exercise a failed save and retry. |
| `Publication` | Refresh the open page on publication and protect local edits while the source changes. |
| `Wander` | Two random walks of 120 steps, then undo back to the file. `-ESGSeed=7 -ESGCount=1000` takes another one. |
| `Steps` | Runs a step file for the comparison below. Without one it does nothing. |
| `WorkbenchProject` | Always checks tab registration. The save, merge and reopen checks require the configuration below. |

## Workbench integration test

Use a disposable host with the Win64 engine Python runtime and the Extended SQL plugin's `Tools` directory. Copy [Workbench](Workbench) to `Tests/ESGWorkbench` under the host project, with `profile.json` directly inside that folder. Set the following values in the host.

`Config/DefaultEditor.ini`

```ini
[/Script/ExtendedSQLEditor.ESQLCookSettings]
+SourceDirectories=Tests/ESGWorkbench
```

`Config/DefaultGame.ini`

```ini
[ExtendedSQLGameplay]
WorkbenchProfile=esg_editor_test
WorkbenchPrefix=gameplay_
```

Run the editor group above or select `UnrealExtendedSQLGameplay.Editor.WorkbenchProject`. The test copies the source to a private workspace, publishes an item from the page, makes two independent Workbench changes, merges an unsaved title and opens the tab with a fresh workspace. The reopened page must contain all three items and the edited title. The empty catalog only provides the two tables this test edits.

On 2026-12-30, UE 5.8.4 Win64 with `-NullRHI` passed the six editor tests and the separate narrow run. The day and narrow files produced 26 and 5 results respectively, with no step errors. The configured Workbench rerun logged four `sync` operations and a fresh `projection_open` before passing.

Three independent runs with `-RenderOffscreen -dx11` wrote PNGs at 1600 × 960, 880 × 700 and 3840 × 2160. The 4K run used the day file and `-ESGScale=2.25`. Comparing each rendered result with the matching NullRHI step file using [compare.py](../../../UnrealExtendedSQL/Tests/EditorParity/compare.py) found zero differences in the 26, 5 and 26 steps respectively. These checks compare two native runs. The HTML editor comparison still needs the separate page.

The [desktop capture](Desktop.png) shows the studios in three columns with the file summary on the right. In the [narrow capture](Narrow.png) the same summary moves above a single list. Both use the driver's empty database with 72 tables. The synthetic fixture reports no connected host. Use `-ESGProject` for the project's real icons.

## Compare with the browser

Both sides run the same step file and write the same result. The [parity tools](../../../UnrealExtendedSQL/Tests/EditorParity/README.md) of Extended SQL drive the browser and compare. They need Node 22 and Edge or Chrome. Run this in the folder of the plugin, with `$Out` as an empty folder outside of the project.

```powershell
$Parity = '../UnrealExtendedSQL/Tests/EditorParity'
$Run = [guid]::NewGuid().ToString('N')
$Steps = (Resolve-Path Tests/Editor/steps/day.json).Path
node "$Parity/html.mjs" ../../../Documents/UnrealExtendedSQLGameplayEditor.html $Steps "$Out/html" --size 1600x960 --browser chrome
& $Editor $Project -unattended -nop4 -nosound -nullrhi -NoSaveConfig "-UserDir=$Work/$Run" "-EditorLayoutINI=ESG$Run.ini" `
    "-ESGSteps=$Steps" "-ESGOut=$Out/unreal" -ESGSize=1600x960 `
    '-ExecCmds=Automation RunTests UnrealExtendedSQLGameplay.Editor.Steps' '-testexit=Automation Test Queue Empty'
python -B "$Parity/compare.py" "$Out/html" "$Out/unreal" --differences Tests/Editor/differences.json --report "$Out/report.html"
```

For the smaller window, repeat with `steps/narrow.json`, size `880x700` on both sides and a fresh output folder. The driver replaces the `exports` subdirectory of `-ESGOut` on each run. For Unreal-only checks, run the editor command with the same variables and inspect `$Out/unreal/result.json`. There should be 26 step results for `day.json` or 5 for `narrow.json`, with no `error` fields.

The comparison covers every control with its label, value and choices, all tables and texts, the messages, and the rows of the saved databases. With `-RenderOffScreen` in place of `-nullrhi` the Unreal side also writes the pictures that the report puts side by side. `-ESGScale=2.25` with a size of 3840x2160 shows the window as on a 4K screen. In a game project, `-ESGProject` shows the icons of that project as the real tab does. Each step of `result.json` has `ms`, the time it took, and `blocked`, the longest time in which the editor stood still.

The first step in the desktop run only runs in the browser. It puts a file dialog in place that saves into `exports`, as the test in Unreal does.
