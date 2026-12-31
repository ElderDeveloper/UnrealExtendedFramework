# Migrating to PerfSentinel 2

[Foundation Asset Inspector](../../UnrealExtendedFoundation/Docs/AssetManagement.md) owns asset investigations. PerfSentinel measures the timing of a capture. Install Foundation 1.14 or later to enable navigation between them.

## Upgrade an editor utility

1. Before upgrading, locate **Make Perf Sentinel Agent Filter** nodes with a connected or populated `AssetPath` pin. Record those paths for use in Foundation, disconnect the pin and compile the utility. The [sample clipboard text](../../Tests/PluginPlans/Fixtures/PerfSentinelV4/MakeAgentFilter.txt) shows the former pin.
2. After upgrading, refresh the node. Use **Make Perf Sentinel Trace Selection** and **Open Foundation Asset Inspector** for time-based navigation. Check **Is Foundation Inspector Available** before enabling your action. The nodes live in the editor module. They require no agent toolset.
3. Take `BuildId`, `RunId`, `SessionId` and `ProcessId` from the capture context. Use the original capture session ID. The report directory name is a separate lookup key. Supply the trace filename, such as `Capture_42.utrace`, and a finite increasing interval in trace seconds. Keep its adjacent `.metadata.json` file. The editor checks its capture identity and metadata schema 4 before opening the trace. Only fill `RequestId` for a load request from the same capture. A frame number is unrelated.
4. Compile the utility and run it on a captured hitch. Repeat with the trace missing and with an unrelated session. The Inspector should clear the previous selection and explain missing evidence. On older Foundation installations the action is disabled.

Use native `ReportInstanceMetric` for per-instance timing with an opaque GUID. Existing `ReportMetric` and `ReportPipelineStateCreated` calls can keep their optional object arguments. PerfSentinel ignores those arguments.

## Update automation

- Configure request, queue and lease measurements in Foundation. Remove package inventory inputs from PerfSentinel commands and settings. Run `EFAssetAudit` with `-Unified`, the target profile and `-BuildInventory`. Supply `-BaselineInventory` for a comparison.
- The agent toolset is now version 2. Rediscover its filter schema. Report contract 5 keeps elapsed load intervals, aggregate thread work and I/O costs. Use Foundation to identify the packages in an interval.
- Existing version 4 archives stay on disk unchanged. The dashboard and agent expose a performance projection. Reanalysis of an old native export can lack aggregate loading measurements. Use the original trace for a fresh capture analysis and Foundation for the archived inventory.
- Run `python3 -B Tests/PluginPlans/validate.py --asset-checks` from the repository root. Add `--distribution <extracted-plugin-directory>` to check a staged plugin as well.
