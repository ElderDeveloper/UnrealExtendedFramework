# Local support reports

[Session API](../../Source/ExtendedSQL/Public/ESQLSession.h) · [Read-only inspector](../../Source/ExtendedSQL/Public/ESQLPIE.h) · [Regression fixture](../../Source/ExtendedSQL/Private/Tests/ESQLReportTests.cpp)

## Project policy

An authority session starts with reports disabled. Bind a policy on the game thread after opening it. Check the local caller, session ownership and the scope of the current consent every time. A console request has no authenticated player identity. Refuse console access unless the project can verify the operator. Never route this call from a guest RPC.

```cpp
Session->SetReportPolicy([WeakPermissions](EESQLReportSource Source, bool bCopy)
{
    const auto Permissions = WeakPermissions.Pin();
    return Source == EESQLReportSource::Project && Permissions &&
        Permissions->AllowLocalDiagnostics() && (!bCopy || Permissions->ConsumeWorldConsent());
});
Session->Report(OnReportReady);                 // Counters and redacted errors only
// On a separate explicit request, after explaining the scope of the private data
Session->Report(OnReportReady, true);           // Also collect and copy the whole world
```

The permissions object belongs to the project. Bind `OnReportReady` as a callback taking `FESQLResult` and `FString Directory`. A zero ticket delivers an immediate refusal. Otherwise keep calling `Update()`, or use the game-instance subsystem. A session accepts one pending report. Disable future requests with `SetReportPolicy({})`. Revoking authorization does not erase an already authorized export.

Where the local Unreal console is enabled, `ESQL.Report <profile>` uses the current game instance. The extra argument `IncludeWorld` requests a full copy. The same project policy applies. The C++ API works in Shipping without a console or logging.

## Contents and handling

A successful report creates `Saved/ESQLReports/<random ID>/report.json`. The game thread samples published revision, pending requests, delivered reads and writes, frame reads, copy and flush counts, SQL steps, limit hits and failures at submission. The last 200 request failures appear oldest first with revision, stable error code, SQLite code and the registered contract name where known. Unknown names, raw SQL, error prose, values, paths, profile and player identifiers are omitted. Use only public, static contract IDs. The serialized writer records its own revision and the exact loaded catalog image's 128-bit fingerprint. An empty catalog fingerprint means no catalog was attached.

Only an explicitly authorized world request runs the normal collectors and copies committed pages. The writer reopens the copy to check integrity, foreign keys and standalone journal mode, then records its fingerprint. A copy may be newer than the counters when work was queued or a collector wrote live values. The optional `world.db` is unredacted and can contain private rows, credentials stored by a project, and deleted records in free pages. Keep it in user-private storage. Include this risk in the consent prompt. The plugin never uploads anything. The project controls transfer, local file permissions, retention and deletion. Remove incomplete directories after a crash and erase private copies when the case closes.

## Reproduce a failure

1. Keep each released standalone catalog image, including the final applied pack set, with its SQL contracts, profile and matching build. A rebuilt image can have the same logical contents yet different bytes.
2. Start with the manifest alone. Use its named error and revision to identify the relevant release. Request a full world only when necessary and authorized.
3. In the PIE Inspector open **Compare copies**, choose **Open report…** for A or B, and enter the report folder and the archived catalog. Leave the catalog field empty for a world without one. The inspector checks both fingerprints, loads private read-only images and exposes bounded reads against `main` and `catalog`. It refuses a diagnostics-only report, mismatched image or changed world. Each image is limited to 64 MiB and the manifest to 128 KiB. Treat fingerprints as consistency checks only. Open verified, trusted reports in an isolated support environment. The format provides neither sender authentication nor encryption.
4. Run a trusted query from the matching release with independently supplied test inputs. No SQL or values come from the manifest. Never restore a support copy over a live save.

Run `Automation RunTests UnrealExtendedSQL.Support.Report` in the isolated editor host. The fixture archives two distinct catalogs, provokes a malformed JSON read against one, and reproduces its SQLite failure with the checked world and original catalog. It also exercises refusal paths, redaction, bounded history, consent, changed files and read-only enforcement.
