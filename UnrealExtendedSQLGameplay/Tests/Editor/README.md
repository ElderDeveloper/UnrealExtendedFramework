# Test the editor window against its page

The [gameplay editor](../../Docs/Editor.md) exists twice: as a page for the browser and as a tab in Unreal. The tab is made from the page, so the tests ask two questions. Is it made from the page of today, and does it behave as a browser does?

| File | Purpose |
| --- | --- |
| [test_slatepage.py](../../Tools/test_slatepage.py) | The generated files belong to the page of today, and a page that needs more than the window has is refused with its line. Part of `python -B -m unittest discover -s Tools`. |
| [ESGEditorTests.cpp](../../Source/ExtendedSQLGameplayEditor/Private/Tests/ESGEditorTests.cpp) | The automation tests below |
| [steps/day.json](steps/day.json) | At 1600 × 960, save the empty database, create and undo an item, visit every studio and start another empty file. |
| [steps/narrow.json](steps/narrow.json) | At 880 × 700, open an empty studio and check the database summary. |
| [differences.json](differences.json) | The only differences that are wanted, each with its reason |

## Automation tests

Use an editor project with both SQL plugins enabled. Set `$Editor` to the path of UnrealEditor-Cmd.exe, `$Project` to the project file and `$Work` to a temporary test folder outside the project. Close the Gameplay Database tab before running tests in an open editor.

```powershell
& $Editor $Project -unattended -nop4 -nosound -nullrhi "-UserDir=$Work/EditorWindow" -EditorLayoutINI=ESGEditorTest.ini `
    '-ExecCmds=Automation RunTests UnrealExtendedSQLGameplay.Editor; Quit' '-testexit=Automation Test Queue Empty'
```

| Test | What it does |
| --- | --- |
| `OddFiles` | Check that new files have a schema and no records. Save and reopen, drop files on the editor, and reject invalid and missing files. |
| `Wander` | Two random walks of 120 steps, then undo back to the file. `-ESGSeed=7 -ESGCount=1000` takes another one. |
| `Steps` | Runs a step file for the comparison below. Without one it does nothing. |

## Compare with the browser

Both sides run the same step file and write the same result. The [parity tools](../../../UnrealExtendedSQL/Tests/EditorParity/README.md) of Extended SQL drive the browser and compare. They need Node 22 and Edge or Chrome. Run this in the folder of the plugin, with `$Out` as an empty folder outside of the project.

```powershell
$Parity = '../UnrealExtendedSQL/Tests/EditorParity'
$Steps = (Resolve-Path Tests/Editor/steps/day.json).Path
node "$Parity/html.mjs" ../../../Documents/UnrealExtendedSQLGameplayEditor.html $Steps "$Out/html" --size 1600x960 --browser chrome
& $Editor $Project -unattended -nop4 -nosound -nullrhi "-UserDir=$Work/EditorSteps" "-ESGSteps=$Steps" "-ESGOut=$Out/unreal" -ESGSize=1600x960 `
    '-ExecCmds=Automation RunTests UnrealExtendedSQLGameplay.Editor.Steps; Quit' '-testexit=Automation Test Queue Empty'
python -B "$Parity/compare.py" "$Out/html" "$Out/unreal" --differences Tests/Editor/differences.json --report "$Out/report.html"
```

The comparison covers every control with its label, value and choices, all tables and texts, the messages, and the rows of the saved databases. With `-RenderOffScreen` in place of `-nullrhi` the Unreal side also writes the pictures that the report puts side by side. `-ESGScale=2.25` with a size of 3840x2160 shows the window as on a 4K screen. In a game project, `-ESGProject` shows the icons of that project as the real tab does. Each step of `result.json` has `ms`, the time it took, and `blocked`, the longest time in which the editor stood still.

The first step in the desktop run only runs in the browser. It puts a file dialog in place that saves into `exports`, as the test in Unreal does.
