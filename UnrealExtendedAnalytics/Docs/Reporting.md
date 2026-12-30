# Reading Analytics Studio reports

Use the [acceptance recording](../Resources/Samples/Acceptance.jsonl) to check the report path without a live service. It has 21 version 1 events across four capture windows in project `sample-game`, environment `playtest`, platform `Win64`. All four sessions visit `harbor`. The values below are fixture expectations.

1. Open the acceptance sample with the date, level and build filters empty. Check four observed sessions, four explicit starts, three ends and one partial capture. The three measured sessions last 60, 120 and 90 seconds. Their mean and median are both 90 seconds.
2. Open Progression. Five attempts resolve into two wins, two explicit failures and one unfinished attempt. Win and failure rates are both 2/4. Completion per start is 2/5. The first session retries once. The two failures lead to the first and second timelines, with reasons `fall` and `timeout`.
3. Use the default ordered funnel `level_started>level_completed`. Four capture windows enter, two finish. In Economy, gold uses scale 0. Loot adds 160 and upgrades spend 40, for net +120 base units.
4. Compare builds A and B. A completes one of three starts and B completes one of two. B improves by 16.7 percentage points. B also has incomplete follow-up. Read the sample sizes before drawing conclusions.
5. Select A alone. The raw selection now has 13 events. Export JSONL, open the export twice and check the same three starts. Comparing the saved CSV for the same filters gives a deterministic check of the aggregate values.

For an ordering check, open the [funnel fixture](../Resources/Samples/Funnel.jsonl). Set the steps to `design_event[action=X]>design_event[action=Y]`. The first window matches. The second contains the reverse order. The third session splits the two events across separate captures. Three windows enter and only one completes.

## Read a report in the editor

The current view is marked **Current**. Every bar has a text row with the metric, value, sample information and contributing window count. **Table only** hides the bars. The same rows open the same timelines in either mode. **Sort by name** preserves the original order of equal labels. Funnels keep step order and Compare builds keeps the direction of the comparison.

| Key | Action while Analytics Studio has focus |
|---|---|
| Alt+1 through Alt+6 | Open Overview, Sessions, Progression, Funnels, Economy or Compare builds, respectively. |
| Tab or Shift+Tab | Move through controls and rows. The controls scroll to reveal keyboard focus. |
| Enter or Space | Activate the focused button. A row with contributing windows opens Sessions. |
| Home or End | Move to the first or last row of the current report page. |
| Page Up or Page Down | Change pages within a focused report. Each page holds up to 24 rows. |
| Alt+Left | Return from a drill-down to the originating row and page. |
| Escape | Cancel a running job while cancellation is available. |

In a narrow dock, use **Windows**, **Events** and **Details** to switch between session panes. Widening the dock restores the splitter. Below 640 Slate units the report stacks each metric above its value and window count. Long identifiers wrap within the row. The toolbar scrolls separately so expanded filters leave room for the report.

## Reuse a report

1. Open **Report sample**, set **Build** to `A` and **Compare with** to `B`, then choose **Apply**. Open **Compare builds** and select **Table only**.
2. In **Filters**, enter a report name such as `Harbor_AB` and choose **Save report**. Use 1–32 letters, digits, underscores or dashes. Saving with the same name replaces that local definition.
3. Open another recording or the library. Enter the name and choose **Load report**. The view changes after a successful query. An empty population means the selected source lacks matching data.

Definitions are local to the editor user and project. They include the applied filters, ordered funnel steps, time limit, view, sort and table mode. Save applies to the last successful query. Apply any pending edits first. Saving from a drill-down remembers its parent report. Definitions omit recording paths, result rows, timeline searches and selections. Older filter presets still load by name and keep the current presentation.

## Standalone report screenshots

These views come from the [offline HTML report](../README.md#run-without-unreal) generated from the acceptance fixture. The editor uses the same C++ report model with native Slate controls. In-editor screenshots still require a running Unreal host.

**Overview** shows the failed attempt followed by the successful retry. Clear **Matches only** to see the rest of the same timeline.

![Overview with the first failed attempt and subsequent successful retry](Overview.png)

**Compare builds** shows the change in completion per start alongside both populations. Build B has one unresolved start. The header totals cover all four sessions.

![Comparison of builds A and B showing the 16.7 percentage point difference and partial follow-up](Comparison.png)

## Which rows contribute

The [report engine](../Source/ExtendedAnalyticsEditor/Private/Model/EAReports.h) consumes an immutable, sanitized snapshot after import and conflict resolution. Drill-down offsets always point into that same snapshot. Refreshing the source requires a fresh report. The preview does not establish user identity.

- The default project is the first project in case-sensitive lexical order. Select a single environment to separate editor, QA and packaged captures. Empty label filters include all matching rows, including unknown legacy labels. Build, platform, environment, map and level comparisons are exact.
- Use UTC dates such as `2026-12-30` or full UTC timestamps ending in `Z`. A date alone means midnight. The lower bound is inclusive and the upper bound exclusive. An optional observation cutoff is inclusive. With no cutoff, the last available observation in the selected windows is displayed.
- Event volume, JSONL exports and economy movements follow the event's own timestamp. Attempt cohorts follow the start day. A matching terminal can occur after the upper date bound through the observation cutoff. A start just before midnight and its completion just after midnight belong to the start day once. Unfinished starts and incomplete windows signal incomplete follow-up.
- Count each session ID once within its project, even across account or permission boundaries. Count observed sessions separately from those with visible start and end markers. A manifest can supply capture elapsed milliseconds even if no complete-session duration exists. An observed time span is only a distance between visible rows.
- A trusted capture manifest must be sealed, have nonnegative elapsed time and report no drops to establish complete capture. Without a manifest, a closed version 1 import needs unique start and end markers enclosing a contiguous sequence from 1. Mixed build labels, a clipped window and legacy data cannot establish complete coverage. Full-session duration further requires one window for the session, both enclosing markers, no gaps, a start inside the selected date range and a valid `durationSeconds` value. A gap alone does not prove data loss.
- Attempt keys combine the window, level and `attempt_id`. The first valid terminal wins. Separate counts flag missing keys, duplicate starts, orphan terminals and later conflicting terminals. The next new start on the same level after an explicit failure counts as a retry. No terminal means unfinished. Only measured `duration_ms` on completed attempts contributes to mean completion time.
- Rank levels by failed attempts divided by resolved attempts, highest first. Equal rates sort by level key. Levels with no resolved attempts sort last. The default small-sample flag means fewer than five resolved attempts. An undefined rate displays as **No data**.
- A funnel uses increasing sequence numbers in one version 1 capture. Each matching step consumes a distinct event. Unrelated events may intervene. Each condition must match the named attribute exactly. The first match must enter in the selected date range. Later steps may follow through the observation cutoff. A time limit measures first to last in milliseconds, including equality. The engine retains the longest prefix and allows a new entry after expiry. A backward clock breaks an in-progress candidate. Legacy and mixed-label windows are excluded from funnel conversion.
- Economy results group by currency and decimal scale. Direction comes from the event name. Amount must be a positive canonical integer in base units. Missing currency, reason, scale or amount excludes a movement. Incompatible scales remain separate. An overflowing group withholds totals. Net movement cannot establish a wallet balance.
- Comparison applies shared filters to two distinct builds using mapping version 1. Rate differences are B minus A in percentage points. Empty populations and unsupported mappings suppress those differences. Different observation bounds or follow-up coverage trigger a warning.

## Export boundaries

The [export functions](../Source/ExtendedAnalyticsEditor/Private/Model/EAExport.h) prepare bytes and a field preview. The host owns confirmation and file creation. CSV contains aggregate rows, denominators, UTC scope, measured units, funnel ordering and the time limit. Rates are fractions. Undefined values are blank. Text cells are quoted and spreadsheet formula prefixes neutralized. Numeric negative results stay numeric.

Version 1 JSONL includes the raw filtered selection only. Each row passes the import policy again. Excluded legacy records remain counted separately because the exporter cannot verify their original capture boundaries. Unknown fields already removed during import stay removed. The original import's omission count covers the whole source. A narrow date export can omit a follow-up terminal used in a cohort report. Include the follow-up interval to retain its evidence. CSV and JSONL both use the preview byte limit. JSONL also respects the preview row limit. Oversized exports fail without emitting a partial result.

## Host checks

From the plugin directory, run the following commands with a C++20 compiler.

```sh
model=Source/ExtendedAnalyticsEditor/Private/Model
g++ -std=c++20 -Wall -Wextra -Wshadow -Werror -pedantic -fno-rtti -fno-exceptions \
  -I"$model" "$model/EAReports.cpp" "$model/EAExport.cpp" \
  "$model/EASessionReader.cpp" "$model/EASessionImport.cpp" Tests/ReportTests.cpp -o /tmp/analytics-report-test
/tmp/analytics-report-test
```

The [tests](../Tests/ReportTests.cpp) also cover reversed and duplicated input, interrupted attempts, repeated funnel steps, retry after expiry, sub-millisecond thresholds, a leap-day boundary, mixed scales, overflow, large sequence IDs, stale selections and unsafe spreadsheet cells.

In an editor, run `UnrealExtendedAnalytics.Editor.ReportDefinitions` and `UnrealExtendedAnalytics.Editor.ReportLayout`. These [Slate tests](../Source/ExtendedAnalyticsEditor/Private/Tests/EAStudioReportTests.cpp) exercise saved settings, keyboard replies, tie order, drill-back and layout decisions at scales 1 and 2. For rendered verification, dock the tab at narrow and wide widths using the dark theme. Check long labels, focus visibility and table readability at both display scales. Cancel a refresh, then close and reopen the tab to check restoration.
