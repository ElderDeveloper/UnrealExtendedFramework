# Localization Workbench

Open **Extended Framework → Framework → Localization Workbench** in Unreal Editor. The tab uses native Slate and reads the current project's Localization Dashboard targets. The [HTML example](Localization-Workbench.html) is a standalone design reference with sample data. Its browser storage and JSON exchange files have no connection to the editor.

## First session

1. Pick a target and a foreign culture. For a new project the setup view creates a target, adds cultures and gather paths, then runs initial Gather and Compile. Use the Dashboard for a change of native language.
2. Select a namespace, search for a source or key, and choose a row. The side panel shows its source, context, preview, and editable translation. Use **Compare** for another culture or **Pseudo** for a stress test. Neither changes the translation.
3. Add protected tokens at the cursor. Check terminology under **Glossary**. Use **Notes** to record context, and **History** to restore a previous text in this session. **Suggestions** searches for exact, approved matches in this target.
4. Run **Validate**. Click a finding to clear blocking filters, select its culture and reveal its row. Whitespace corrections require a preview. Check changed sources and machine drafts individually.
5. **Approve & next** records the current source and translation and advances to the next editable, unapproved row. Lock an approved translation from the review menu. Unlocking requires an explicit action.
6. **Save** shows pending text, review and note changes across languages. Cancel keeps them staged. Right-click to restore selected unlocked cells to the last saved version or use **Actions → Reload target** to discard the entire session after confirmation.

| Key | Action |
| --- | --- |
| Ctrl+K | Search |
| Enter on a row | Focus the editor |
| Alt+Up or Alt+Down | Move between entries |
| Ctrl+Enter in the translation editor | Approve and advance |
| F7 | Validate all foreign cultures |
| Ctrl+S | Review pending changes |

The scene is a reference HUD rendered in Slate. It uses the plugin's Watchtower illustration and sample values. Verify the actual game widget in PIE and on target hardware. [Layout profiles](LayoutProfiles.md) let a project specify its own fonts, dimensions and sample values. A project validation hook can replace the reference measurements. Headless runs cannot measure a rendered widget.

## Files, recovery and upgrades

The manifest belongs to Gather. Editing writes only changed culture archives and the target's review file under `Content/Localization/<Target>/`. Include the review file in source control. It contains reviewer names and comments. Bookmarks and the last open target and culture are per-user editor preferences.

The first save upgrades legacy reviews to schema 2. Ambiguous keys stay unresolved and protected. Legacy approvals without a translation snapshot require review. Check the migration notice and preserve the backup before sharing a migrated file with older editor builds.

The save journal and verified before/after copies live under `Saved/Localization/Recovery`. On interrupted writes the editor checks revisions on reopen. If a third party changed a file, preserve the journal and the working copy, inspect the differences and restore a consistent set before retrying. Retained recovery folders have no automatic expiration. Archive completed backups according to your project's policy. Never delete an active pending journal.

C++ integrations should load the review store with the open session, use the entry-based review APIs and call `Session.SaveChanges(Reviews, Error)`. This replaces independent archive and review saves. The identity includes target, namespace, key and key metadata. Stale references are rejected after switching targets.

## Gather, translation exchange and release

- **Preview Gather** uses the Dashboard's saved `Config/Localization/<Target>_Gather.ini` filters and isolated working files. Regenerate that script after changing Dashboard settings. Unsupported custom steps and scripts that could write outside the working area are refused. Read the complete report under `Saved/Localization/Gather` before applying large changes.
- **Export PO + snapshot** runs Unreal's exporter. Keep the associated JSON snapshot in `Saved/Localization/Exports` with the delivery. It includes source and translation text. Keep it private.
- **Compare incoming PO** takes a single PO for the active culture and the matching snapshot. The commandlet runs on a copy. Check the language before proceeding. Review the comparison and stage eligible drafts. Conflicting replacements, locked cells, outdated sources, empty incoming values and invalid formats are excluded. Resolve conflicts manually in the inspector. **Export context CSV** is a separate outbound handoff.
- **Release check** requires an open nonempty target, current approvals for all foreign cultures, no validation errors, no pending edits and unchanged target files. **Compile & refresh live** verifies the output of each foreign culture before reloading resources. The initial setup compile is for creating the target.

## Optional providers

External requests are disabled by default. Register an `IEELocTranslationProvider` in an editor module, configure credentials per user, and opt in through the project's `Config/DefaultEditor.ini` only when the project permits it.

```ini
[ExtendedLocalizationWorkbench]
AllowTranslationProviders=true
```

Choose selected rows or the filtered view under **Actions**. The confirmation shows the provider, language pair, source content, glossary notes and cost estimate when available. Up to 100 missing entries are included, in batches of ten. Providers receive temporary IDs, protected tokens, sources and matching glossary notes. Do not place confidential data in those fields.

Return results under the supplied temporary `Namespace,Key` identifiers. Asynchronous providers override `BeginTranslate`, complete once on the game thread and provide a cancellation function. The compatibility adapter calls the synchronous provider on the game thread, so a blocking provider can stall the editor until its current batch returns. No provider service or credentials ship with the plugin.

## Verification

Run the `ExtendedFramework.Localization` group in Session Frontend → Automation. Use a separate test project for the manual workflow. Confirm note-only saves, failed target switches, explicit unlock, stale validation results, a PO replacement with unchanged row count, and cancellation during provider requests.

For unattended release checks, replace the example project path and target with your own.

```sh
UnrealEditor-Cmd Project.uproject -run=EELocValidate -Target=Game -unattended -nop4 -nullrhi
```

The log line prefixed with `EELocValidation` contains JSON counts grouped by culture, rule and severity. Exit codes are 0 for ready, 1 for blocked, and 2 for invalid arguments or unavailable inputs. The commandlet does not repair interrupted transactions.

The original [product plan](Localization-Workbench.md) and [PDF](Localization-Workbench.pdf) describe design goals against the earlier code snapshot. The benchmark figures in that plan are targets.
