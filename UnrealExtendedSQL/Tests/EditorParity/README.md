# One design, two editors

The page `Documents/UnrealExtendedSQLEditor.html` and the window behind **Extended Framework → SQL → SQL Workbench** show the same controls and write the same files. These tools run the same steps in both and list what differs. They need Node 22 or later and Edge or Chrome, and nothing from the network.

| File | Purpose |
| --- | --- |
| `html.mjs` | Runs a step file in the page with real clicks and input. Writes `result.json`, pictures and, with `--files`, the published files |
| `compare.py` | Compares two results, two folders of published files and, table by table, the databases in both `exports` folders. `--report` writes one HTML page with the pictures side by side |
| `differences.json` | The differences that are wanted, each with its reason. Keep it short. An entry with `text` is a pattern of words that may differ in plain text |
| `steps/` | `tour.json` opens every tab and dialog, `narrow.json` is for 900 pixels, `edits.json` changes a project and publishes it, `replication.json` goes through the Replication tab, `designer.json` is a designer's day across all tabs, `file.json` and `file-query.json` open and change the `shop.db` beside them |
| `embed.py` | Writes `Samples/Expedition` into the page. Run it after every change of the sample, `--check` only looks |
| `chains.js` | Random chains of edits, undo, reloads and publications in the page. After every step the databases that stay open must hold what a full compile gives |
| `databases.py` | Makes that `shop.db` and other SQLite files with everything that an import or an editor has to handle |
| `policy.mjs` | Asks the page's replication rules what the runtime answered in `Tools/test_policy_cases.json` |
| `lint.mjs` | Finds undeclared names, functions or commands declared twice, and buttons without a command |
| `test_parity.py` | Tests all of this, and that the page writes the bytes of `Tools/esql.py` |

```powershell
node Tests/EditorParity/html.mjs $Page Tests/EditorParity/steps/edits.json out/html --project Samples/Expedition --files out/html/files --size 1280x800
python -B Tests/EditorParity/compare.py out/html out/unreal --files out/html/files out/unreal/files --report out/report.html
```

The automation test `UnrealExtendedSQL.Window.Steps` runs the same file in the Unreal window and writes the second result. A project folder that is passed in is never changed. Both sides work on a copy.

A step is `click` (with `double`), `type` or `pick` with `into`, `key`, `file` with `into`, or `reload`, which opens the project again as the next session does. `drag` moves the pointer `by` [x, y] pixels with the button held. `only` (`html` or `unreal`) runs a step on one side, for a question that the other side does not ask. Each can add `wait` in milliseconds, `list` for an inventory of all controls and tables, and `shot` for a picture. A control's name is its command, its data mark or its ID, such as `editTable:mission`, `record:title` or `#gridFind`. A missing, disabled or covered control is an error.

Each result has `ms`, the time of the step, and `blocked`, the longest time in which the editor could not answer and showed no sign of work. Keep `blocked` below 150. In Unreal `tool` and `requests` say how much of it was the authoring tool. The Unreal log names every request above 150 ms.
