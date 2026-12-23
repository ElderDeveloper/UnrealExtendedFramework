# Win64 release qualification

The supported test environment for this candidate is UE 5.6.1 Win64, with the editor, C++ toolchain, PowerShell 7, Git and Python 3.11 or later. Use local writable storage under the system temp directory. Release status and the known limits are tracked in [the evidence](Results/UE5.6.1-Win64-M07.json). A successful local run qualifies only the features and platform it actually exercised.

## Clean build and comparison

Run from the UnrealExtendedSQL directory on each of two clean Windows machines with the same framework revision. Keep their build outputs separate. The [manual CI workflow](../../.github/workflows/extended-sql-release.yml) expects dedicated, trusted self-hosted Windows runners labelled `ue-5.6.1` and either `esql-a` or `esql-b`, with distinct host names and `UE_56_ENGINE` pointing to the Engine directory. Give each label to a separate machine. Use ephemeral runners or clean each job's temporary directory after retaining the outputs. The workflow runs only on explicit dispatch. It uploads the two candidate JSON summaries for comparison.

```powershell
$Engine = 'C:/Program Files/Epic Games/UE_5.6/Engine'
$Work = Join-Path $env:TEMP ("ESQL-" + [guid]::NewGuid().ToString('N'))
python -B ./Tests/test_release.py
python -B ./Tests/Release.py build $Engine $Work --samples
if ($LASTEXITCODE) { throw 'The candidate failed' }
Get-Content -LiteralPath "$Work/Candidate.json"
```

[Release.py](Release.py) requires a new directory. It generates the probe and Expedition catalog from source, runs the authoring validators, compiles the non-unity editor, generates the example Blueprints and runs the editor-only commandlet plus native automation. Every native test that the sources declare has to run and pass, the [stress tests](Stress.md) included. The native gate covers migration and reference fixtures, pack compatibility, report replay, editor property discovery, extension registration, automatic cook discovery, Blueprint graph compilation, subscriptions, change history and asset resolution. The SQL-only [class reference](ReleaseAssets.sql) must resolve to an existing generated asset. The runner exports the staged row to a disposable profile with a declared class column and enables [SQL cook registration](../Cooking.md). It leaves the asset folder out of Always Cook. After building and staging a Win64 Shipping pak, the runner reads the path, closes the SQL session, then verifies that [asynchronous column loading](../Assets.md) resolves and caches the expected class. The purchase and reopen processes share a fresh save directory.

Use `python -B ./Tests/Release.py compare <first-Candidate.json> <second-Candidate.json>` with the independent reports. A hash of the computer name helps catch accidental duplicate submissions. It cannot prove physical independence. Confirm the runners and revision in CI. The comparison checks format, engine, platform, revision of the authored Expedition tree, canonical logical digest, native suite, cook assets and Shipping checks. Raw SQLite page layout can differ.

## Acceptance workloads

The cases share build tooling. The two consumers are separate projects. Each contains the complete plugin folders, as a real project does. Their files are compiled together, as in a clean Git checkout, so names that clash between two files stop the build. Additional workloads run in the [isolated host](Host/README.md). Stop after an error and preserve the seed, failed fixture and matching binaries locally. Use a fresh directory to repeat a case.

| Case | Evidence required |
| --- | --- |
| [Blank Blueprint](../Samples/README.md) | A content-only project stages the trusted profile and emits a query receipt from a cooked Blueprint. |
| [C++ consumer](../Samples/SQLConsumer/Source/SQLConsumer/SQLConsumer.cpp) | Both launches prove the award, suspend, version upgrade, original scores and new bonus. |
| Listen server | Four actual loopback clients. Join the fourth after the first command, move private ownership, interrupt the server, recover, then check disconnect and every visible row. |
| Dedicated server | Editor `-server` drives 64 simulated recipient streams and replicas, 64 verified commands and three durable worlds in one process. |
| [Stress and recovery](Stress.md) | Repeat a 256-row control and an 8,192-row replica with a slow guest. Check watcher events, instruction budgets, all projections and acknowledgments. |
| Editor only | `-run=ESQLVerify` exercises opening, exclusivity, typed reads and shutdown without launching a game world. |
| [Generated reference twin](Twin.md) | Compile the invented corpus, reopen the catalog, check the JSON census and write all world tables. |

After the clean build, use the following commands. Check the exit status of every child. The baseline fault run is a short smoke test. The overnight switch requires eight elapsed hours and a final completed recovery cycle. It is not satisfied by repeated short runs.

```powershell
$Editor = "$Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
$Project = "$Work/Host/ESQLProbe.uproject"
$Headless = @('-unattended','-nop4','-nosound','-nullrhi','-ddc=InstalledNoZenLocalFallback')
python -B ./Tests/TwinProbe.py "$Work/Twin"
& $Editor $Project -run=ESQLTwin "-TwinRoot=$Work/Twin" "-UserDir=$Work/TwinUser" @Headless
& $Editor $Project /Engine/Maps/Entry -server -ESQLServerScale -MULTIHOME=127.0.0.1 -port=19437 "-UserDir=$Work/ServerScale" @Headless
python -B ./Tests/FaultProbe.py $Editor $Project "$Work/Fault" --seed 71023
python -B ./Tests/StressProbe.py $Editor $Project "$Work/Stress"
python -B ./Tests/TemplateProbe.py $Editor "$Work/Templates" --project $Project --render
python -B ./Tests/FaultProbe.py $Editor $Project "$Work/Overnight" --seed 71023 --overnight
```

The [fault driver](FaultProbe.py) launches its own loopback processes. It seeds random awards, commits the shared row and its private ownership change together, and kills the server during play. It checks a separate copy of the original database and WAL, then restarts Unreal with the interrupted files. Each guest must see the public row and exactly its own seat. Only the current owner may see the badge. After all four agree, one connection closes. The final server state, four guest projections and reopened save must match the same independently computed public row. Only then is its common digest recorded. The test uses synthetic local identities. Keep the test port private. See [templates](Templates.md) for measurement definitions.

## Retention and rollback

1. Before promotion, archive the matching executable and symbols, staged packages, engine and toolchain versions, release checksums, exact base and composed catalogs, pack order and versions, source manifests, schema and command contracts, acceptance JSON and seeds. Keep the last verified generation and matching actor snapshot in separate protected storage. Never distribute user worlds or diagnostic copies with fixtures.
2. If a candidate fails, stop rollout and admission. Close writers and record which generation, build, catalog and pack fingerprints the affected slot used. Preserve a complete copy of any interrupted database together with its journal or WAL before recovery. Use [consent and redaction](Host/Reports.md) for support.
3. Restore the previous matched binaries, catalogs and packs together. Select the previous verified [generation](Host/Slots.md), including its actor data. If an upgrade already wrote a newer generation, preserve it separately. Never downgrade its schema in place. Warn players about progress since the restored generation. Keep rows for unavailable packs until compatible packs return.
4. Reopen an isolated copy using the matching runtime. Check integrity, world identity, epoch, balances, references, actor revision and a save/reopen cycle. Reconnect clients with matching fingerprints and a fresh baseline. Re-enable writes only after verification.

## Limits

This fixture covers local Win64 process loss. Real power failure, console suspend, a packaged dedicated server, Linux, other engines, production authentication, hostile files, internet latency, cloud synchronization and client-side secrecy require separate qualification. The editor server simulates SQL recipients in-process. The four-client transport run uses the listen server. A short loaded benchmark is insufficient to certify performance budgets. Review failures as well as successful percentiles before using a template in production.
