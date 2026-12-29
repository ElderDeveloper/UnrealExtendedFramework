# Test the editor window against its page

The [gameplay editor](../../Docs/Editor.md) exists twice: as a page for the browser and as a tab in Unreal. The tab is made from the page, so the tests ask two questions. Is it made from the page of today, and does it behave as a browser does?

| File | Purpose |
| --- | --- |
| [test_slatepage.py](../../Tools/test_slatepage.py) | The generated files belong to the page of today, and a page that needs more than the window has is refused with its line. Part of `python -B -m unittest discover -s Tools`. |
| [ESGEditorTests.cpp](../../Source/ExtendedSQLGameplayEditor/Private/Tests/ESGEditorTests.cpp) | The automation tests below |
| [steps/day.json](steps/day.json) | A designer's day through all studios, at 1600 × 960. It ends with a save. |
| [steps/narrow.json](steps/narrow.json) | A shorter session at 880 × 700, where the side panels lie over the canvas |
| [differences.json](differences.json) | The only differences that are wanted, each with its reason |

## Automation tests

They need no graphics card and no person, work in folders of their own, and take about a minute. Prepare the host with this plugin's [PrepareHost.ps1](../PrepareHost.ps1) and use the variables of the [host guide](../../../UnrealExtendedSQL/Tests/Host/README.md).

```powershell
& $Editor $Project -unattended -nop4 -nosound -nullrhi "-UserDir=$Work/EditorWindow" -RenderOffScreen -EditorLayoutINI=ESGEditorTest.ini `
    '-ExecCmds=Automation RunTests UnrealExtendedSQLGameplay.Editor; Quit' '-testexit=Automation Test Queue Empty'
```

`-RenderOffScreen` gives the tab a window that nobody sees. Without it the test `Window` only says that there is none. `-EditorLayoutINI` keeps the run away from the window layout that all editors of this user share. It can leave an `ESGEditorTest.json` in `%LOCALAPPDATA%/UnrealEngine/Editor`, which nobody needs afterwards. In an open editor, close the gameplay tab before you run them.

| Test | What it does |
| --- | --- |
| `Review` | Runs the review that the page carries, 101 steps through all studios. Afterwards nothing differs from the file and nothing is left in memory. |
| `Files` | Saves, undoes over a save, keeps a draft over a restart, saves under another name, merges with a change of somebody else, and refuses read-only files, held files and open logs |
| `OddFiles` | Opens files that are no gameplay databases, dropped files and files that are gone, and starts an empty one |
| `Names` | Renames items and saves. The file remembers the IDs that it had for each of them, in their order. An ID that was only tried between two saves leaves no trace, a copy has none, and an older file gets the column with the first rename. |
| `Typing` | Letters, caret, selection by keys and pointer, undo in a field, lines of a text area |
| `Scroll` | What a list shows stays in its place when a row above it goes or comes, as in a browser |
| `Assets` | Picks, shows and misses icons of the project, follows assets that come and go, stands still behind the asset dialog, and takes a larger texture when a window needs it |
| `Window` | Opens and closes the real tab twice. A quiet page lets Slate rest, a draft is kept without a touch and behind another tab, assets show as they are and follow the project, and a draft that cannot be kept holds the tab open. |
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

The first line of a step file only runs in the browser. It puts a file dialog in place that saves into `exports`, as the test in Unreal does.
