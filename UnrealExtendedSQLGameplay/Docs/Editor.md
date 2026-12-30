# Edit gameplay databases in Unreal

**Extended Framework → SQL Gameplay → Gameplay Database** opens the gameplay editor as a dockable tab. Thirteen studios edit the records of all gameplay modules, and each one can be tried out in place: an item is used, a conversation is played, a loot table is opened a thousand times. The overview shows every record and what connects them.

The tab and the page `UnrealExtendedSQLGameplayEditor.html` are one editor. The page can be opened anywhere without Unreal. The tab adds the project: real files, source control, assets and their thumbnails.

The module `ExtendedSQLGameplayEditor` is of the type Editor and for Win64. Packaged games do not contain it, and no runtime module depends on it.

**What the runtime takes from it.** All definitions. A game attaches the file to its profile, and every world installs what is new or has changed when it opens ([guide](Content.md)). The world tables, such as `item_stack`, belong to the test world of the editor and stay in it.

**IDs that people have saved.** When you give a record another ID, every reference in the file follows, and the record remembers the ID that it had in the column `was`. A saved world finds its items, quests and ranks again by that. Only IDs of a saved file are remembered, so a name that you try and drop leaves no trace. The dialog shows the earlier ones. A copy of a record begins without any.

## Open, change and save

With a [configured Workbench project](Content.md#use-an-extended-sql-workbench-project), this tab opens the project's gameplay records. **Ctrl+S** publishes to Workbench and rebuilds the catalog. The separate **SQL → SQL Workbench** tab edits the underlying tables. File switching and Save As are unavailable while a project is selected.

Leave both tabs open in the same editor. **Changes → Publish** in Workbench brings its published rows into Gameplay automatically. Workbench also refreshes after a Gameplay save. Finish open dialogs or pending form edits to let a waiting update continue.

Gameplay preserves unrelated local changes. If both tabs changed the same record, choose **Mine** or **Theirs** for each conflict and click **Apply choices**. Your choices stay in the draft until you save. After a refresh, Undo treats the remaining local edits as one step so it cannot undo incoming changes.

In standalone mode the first launch opens an empty database with the gameplay schema. Create your own records or open an existing file.

| To | Do |
| --- | --- |
| Open a database | **Ctrl+O**, or drop a `.db` file on the window. The menu on the file name lists the last ones. |
| Start empty | File name → **New empty database** |
| Save | **Ctrl+S**. Choose a location on the first save. |
| Save under another name | **Ctrl+Shift+S**. Later saves go there. |
| See what a save would change | **Review**, record by record and as SQL |
| Take something back | **Ctrl+Z**. This also works after a save. If it takes back a new ID that was saved already, the record remembers that one as well, so every world finds its way. |
| Find anything or run a command | **Ctrl+K** |
| See all shortcuts | **?** |

Unsaved changes are kept as a draft for each database in `Saved/ExtendedSQLGameplay` of the project. They are there again after a restart. The tab only asks before it closes when a draft could not be kept.

A save runs the changed rows on a copy, puts that copy in place of the file in one step, and reads it back to compare. The file on disk is never half written. The editor says why it does not save when

- the file is read-only. With source control connected it is checked out first.
- another program holds the file open. SQLite programs and a running game do.
- a `-wal` or `-journal` file beside it still holds changes. The program that left it has to open the database once more.
- a changed row breaks a rule of the database, such as a missing reference. That record stays a draft, and the others are saved.

If somebody else has changed the file since it was opened, the editor shows both versions and merges them record by record.

## Large databases

Every change is checked against all records at once, and still a letter appears without a pause. Measured in an Unreal editor on an 8-core computer that was two thirds busy, with 2,960 records in 274 tables:

| | Time |
| --- | --- |
| Open the file | 0.8 s |
| Go to another studio | 20 to 140 ms |
| Type a letter | 25 to 85 ms |

The map of the overview draws every link while there are no more than 1,200. In a larger database it draws those of the record under the pointer.

## Assets

An icon field takes any asset path. The button beside it picks an asset of the project, and the other one shows it in the content browser. A found texture appears as it is in place of the drawn picture, and another asset with its thumbnail. The icons follow the project when assets are added, saved again or deleted. A path that this project does not have is marked, but kept, because the database can belong to another project.

## Change the editor itself

The page is the source. Its script becomes C++, and its styles are shipped as they are.

1. Change `UnrealExtendedSQLGameplayEditor.html` and try it in a browser.
2. Translate it from the plugin's folder.

   ```powershell
   python -B Tools/slatepage.py ../../../Documents/UnrealExtendedSQLGameplayEditor.html
   ```

   The tool names the line if the page uses something that the window does not have. Add that in the C++ named below, or write the page in another way.
3. Build the editor target and run the [tests](../Tests/Editor/README.md).

Never edit `Private/Page/*.gen.*` or `Resources/Editor`. The Python tests fail while they are older than the page.

| Folder in `Source/ExtendedSQLGameplayEditor/Private` | What it does |
| --- | --- |
| `Script` | Values, text, numbers, JSON and regular expressions as JavaScript has them |
| `Page` | The script of the page, written by `Tools/slatepage.py` |
| `Dom` | Elements, events, styles, layout, text and drawing. It knows the parts of HTML and CSS that the page uses. |
| `Host` | What a browser brings along: files, storage, clocks, SQLite, and the project's assets |
| `Window` | One Slate widget that draws the page and hands it the pointer and the keys |
| `Tests` | The automation tests and the driver that uses the window like a person |

The whole page is one Slate widget that draws triangles with one texture. Text fields show the page's own letters and caret. A hidden Slate text box takes the keys, the clipboard and input methods. The widget wakes Slate only while something moves or a timer is due, so an open tab costs next to nothing while nobody uses it.

## Limits

- One window at a time. The script of the page has one set of variables.
- Letters that an input method is still composing show up when they are committed.
- Scroll bars have no arrow buttons.
