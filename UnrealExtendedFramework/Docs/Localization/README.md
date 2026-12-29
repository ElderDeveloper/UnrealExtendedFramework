# Localization Workbench

Open **Extended Framework → Framework → Localization Workbench** in Unreal Editor. The tab uses native Slate and reads the current project's Localization Dashboard targets. The [HTML example](Localization-Workbench.html) is a standalone design reference with sample data. Its browser storage and JSON exchange files have no connection to the editor.

The editor language controls the interface. Turkish labels are registered with Unreal's editor localization manager. Changing the translation language leaves the editor language alone. Technical messages from Unreal, external providers and some validation rules can appear in English.

## First session

1. Pick a target and a foreign culture. For a new project the setup view creates a target, adds cultures and gather paths, then runs initial Gather and Compile. Use the Dashboard for a change of native language.
2. Select a namespace, search for a source or key, and choose a row. The side panel shows its source, context, preview, and editable translation. Use **Compare** for another culture or **Pseudo** for a stress test. Neither changes the translation.
3. Add protected tokens at the cursor. Check terminology under **Glossary**. Open **Browse full glossary** to search preferred terms and insert one at the cursor. Use **Notes** to record context. **History** displays previous edits, review decisions and the last saved text. Restoring a historical version with a matching source fills the editor for review. **Suggestions** compares current, human-approved translations across project targets.
4. Run **Validate**. Click a finding to clear blocking filters, select its culture and reveal its row. Use **Alt+Left** to return to your previous search and filters. Inline actions can insert missing tokens or match outer whitespace. Batch whitespace corrections show a preview. Editing refreshes the current cell and keeps findings for other cells. Run F7 again for project-wide checks. Check changed sources and machine drafts individually.
5. **Approve & next** records the current source and translation and advances to the next editable, unapproved row. Lock an approved translation from the review menu. Unlocking requires an explicit action.
6. **Save** shows pending text, review and note changes across languages. Cancel keeps them staged. Right-click to restore selected unlocked cells to the last saved version or use **Actions → Reload target** to discard the entire session after confirmation.

| Key | Action |
| --- | --- |
| F1 | Keyboard shortcuts |
| Ctrl+K | Search keys, source text, translations, locations and review comments |
| Enter on a row | Focus the editor |
| Alt+Up or Alt+Down | Move between entries |
| Ctrl+Enter in the translation editor | Approve and advance |
| F7 | Validate all foreign cultures |
| Alt+Left | Return from a finding |
| Ctrl+click or Shift+click | Toggle a row or extend the selection |
| Ctrl+S | Review pending changes |

The header checkbox selects visible rows. Combine translation state, review state and origin filters. **In review** shows nonblank translations awaiting a current approval. **Issues** tracks findings for the active culture. The validation panel can show all cultures. Narrow windows offer **Views**, **List** and **Editor** controls. **Filters** also controls key visibility, row density and pane widths.

The scene is a reference HUD rendered in Slate. It uses the plugin's Watchtower illustration and sample values. Verify the actual game widget in PIE and on target hardware. [Layout profiles](LayoutProfiles.md) let a project specify its own fonts, dimensions and sample values. A project validation hook can replace the reference measurements. Headless runs cannot measure a rendered widget.

**Open usage** offers a choice when the same archive identity appears at multiple locations. For subtitles, voice controls use available recordings in the project. See [widget preview and subtitle ordering](LayoutProfiles.md) before enabling a UMG class. Previewing a widget can execute its construction code.

## Files, recovery and upgrades

The manifest belongs to Gather. Editing writes only changed culture archives and the target's review file under `Content/Localization/<Target>/`. Include the review file in source control. The review file contains reviewer names and comments. Optional schema 2 history entries include UTC time, actor, action, provider when applicable, source, translation and review state. The history can contain earlier versions of confidential text. Keep the file and backups within your project's access controls. Bookmarks and the last open target and culture are per-user editor preferences.

The first save upgrades legacy reviews to schema 2. Ambiguous keys stay unresolved and protected. Use **Actions → Resolve legacy reviews** to select a candidate by key, location and metadata. The choice is staged until Save. Reloading the target can cancel an unsaved choice. Unmatched records are retained. Legacy approvals without a translation snapshot require review. Check the migration notice and preserve the backup before sharing a migrated file with older editor builds.

### Local drafts

Once per second while the editor is available, the panel checks for edits and backs up changed cells, including uncommitted text and notes, under `Saved/Localization/Drafts` by user and target. Each panel writes a new verified copy before retiring its prior automatic copy. The last edits made before the next successful backup can still be lost. A successful save or an intentional discard retires that panel's automatic draft.

On reopening a target, the editor offers the newest draft from a process that is no longer running. Use **Actions → Recover drafts** to choose a different copy, including a previously recovered draft. **Export draft copy** writes a separate JSON file and opens its folder. Keep these files private. The HTML prototype uses a different JSON format.

The recovery comparison labels the active target **Local** and the backup **Incoming**. A changed base or an approved translation needs an explicit choice. Locked cells, mismatched source text and unknown identities stay protected. Resolve ambiguous legacy keys separately before reopening their draft. Recovered translation edits require a new review. A backup cannot grant an approval or unlock a translation.

### Save conflicts and interrupted writes

If the target changes on disk, choose **Compare with disk** after Save fails. The editor opens a candidate session and checks file revisions again before switching. It preserves a separate copy of pending edits. Accept selected changes, resolve conflicts and review the new diff before saving again. For a read-only file, open its location, correct the source control or file permission problem and retry. A pending journal blocks retry until recovery.

The save journal and verified before/after copies live under `Saved/Localization/Recovery`. On interrupted writes the editor checks revisions on reopen. If a third party changed a file, preserve the journal and the working copy, inspect the differences and restore a consistent set before retrying. Retained recovery folders have no automatic expiration. Archive completed backups according to your project's policy. Never delete an active pending journal.

C++ integrations should load the review store with the open session, use the entry-based review APIs and call `Session.SaveChanges(Reviews, Error)`. This replaces independent archive and review saves. The identity includes target, namespace, key and key metadata. Stale references are rejected after switching targets.

## Gather, translation exchange and release

- **Preview Gather** uses the Dashboard's saved `Config/Localization/<Target>_Gather.ini` filters and isolated working files. Regenerate that script after changing Dashboard settings. Unsupported custom steps and scripts that could write outside the working area are refused. Read the complete report under `Saved/Localization/Gather` before applying large changes.
- **Export PO + snapshot** runs Unreal's internationalization exporter for each foreign culture in a new `Saved/Localization/Exports/<run>/` directory, checks each expected file and stores the baseline JSON beside the language folders. Share the requested PO files only. Keep the snapshot private because it contains the project's source and translation text. The generated delivery uses Unreal's standard PO settings. If your project requires custom export steps, review the delivery before handing it off.
- **Compare incoming PO** takes one PO for the active culture and its matching snapshot. The commandlet runs on a working copy. Verify the language if the PO has no header. Review the source, baseline, local and incoming values. Conflicts default to **Keep local**. Choose **Use incoming** or **Merge manually** per row. Locked, locally dirty, stale, invalid and unidentifiable rows are excluded with reasons. A missing or outdated baseline requires a new export or separate review. **Export context CSV** provides a separate translator handoff.
- **Release check** summarizes missing, stale, pending, unsaved, error and warning counts per language. It requires an open nonempty target, current approvals for all foreign cultures, no validation errors, no pending edits and unchanged target files. **Compile & refresh live** verifies each foreign LocRes before refreshing the editor.
- **Build development preview** compiles saved drafts to a new `Saved/Localization/Preview/<run>/` folder. It allows incomplete review and missing translations while retaining format and identity checks. The preview never refreshes the editor or replaces production resources. Load these files only in a separate development build.
- **Open operation reports** opens `Saved/Localization/Reports`. JSON records include the action, target, applicable cultures, files, completion status and available counts. Failed commandlets also name their engine log. The workbench serializes writes by target. Deferred operations check for a changed language, target or edit before running.

## Translation memory and optional providers

**Suggestions** indexes exact source matches for the same language pair across readable project targets. This local index favors similar usages and shows the location and glossary alongside each candidate. Pick one to stage as a draft. Targets with interrupted writes are skipped without attempting recovery. Initial indexing reads project files and can be cancelled between targets.

External requests are disabled by default. Register an `IEELocTranslationProvider` in an editor module, configure credentials per user and opt in through the project's `Config/DefaultEditor.ini` only where permitted.

```ini
[ExtendedLocalizationWorkbench]
AllowTranslationProviders=true
MaxProviderSourceCharacters=50000
+PrivateTargets=UnreleasedStory
```

Choose selected or visible missing translations in **Actions**. A run is limited to 100 eligible rows, the configured source character budget and groups of ten. The preview includes the provider, language pair, source text, protected tokens, preferred terms, delivery limits and available cost estimate. Profiles may supply one explicitly approved short context hint. Local keys, usage paths, review comments and glossary definitions or private notes are excluded. Check all outgoing text for sensitive content. Exclude confidential targets with `PrivateTargets`.

**Cancel translation requests** discards pending results. A timed-out batch is never retried automatically. In the result window, search and inspect proposals or show only skipped rows and conflicts. The safe-row selector operates on visible rows. The total includes hidden selections. Applying stages only checked suggestions as machine drafts, records the provider and leaves human approval and saving to the editor.

Return results under the supplied temporary `Namespace,Key` identifiers. Asynchronous providers override `BeginTranslate`, complete once on the game thread and provide a cancellation function. The compatibility adapter calls the synchronous provider on the game thread, so a blocking provider can stall the editor until its current batch returns. No provider service or credentials ship with the plugin.

## Verification

Run the `ExtendedFramework.Localization` group in Session Frontend → Automation. Use a separate test project for the manual workflow. Confirm note-only saves, failed target switches, explicit unlock, stale validation results, a PO replacement with unchanged row count, and cancellation during provider requests.

For the opt-in performance test, enable the **Perf** filter in Automation and run `ExtendedFramework.Localization.Performance.SearchAndSelect50k`. It uses a synthetic target with 50,000 rows and eight cultures. Five warmups precede 40 samples. It reports CPU, UE build, search p95 and time from selection to the text buffer. Thresholds are 150 ms and 100 ms respectively. The benchmark excludes rendered frame latency.

Before release, verify the following in a test project.

1. At 1440 × 900 and in a narrow dock, resize panes, toggle the filter drawer, select a range, reset widths and use only the keyboard to edit and return from a finding. Repeat at high DPI with a CJK IME and check focus and composition.
2. Enter a final character and a note without pressing Enter. Export a draft, cancel the save and check the recovery comparison in a second session. Verify that external changes require selection and locked cells stay protected.
3. Compare numbers 0, 1, 12 and 99999 in Turkish and Arabic. Check RTL punctuation, CJK glyph coverage and clipping in the actual widget in PIE and on the target device. Verify subtitle order and audio using known local assets.
4. Export PO, edit a populated cell on both sides and choose a manual merge. Confirm that the release check stays blocked until the merged draft is reviewed and saved. Check the generated report and compare the editor with the commandlet.

For unattended release checks, replace the example project path and target with your own.

```sh
UnrealEditor-Cmd Project.uproject -run=EELocValidate -Target=Game -unattended -nop4 -nullrhi
```

The log line prefixed with `EELocValidation` contains JSON counts grouped by culture, rule and severity. Exit codes are 0 for ready, 1 for blocked, and 2 for invalid arguments or unavailable inputs. The commandlet does not repair interrupted transactions.

The original [product plan](Localization-Workbench.md) and [PDF](Localization-Workbench.pdf) describe design goals against the earlier code snapshot. The benchmark figures in that plan are targets.
