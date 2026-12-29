# Win64 acceptance host

The host builds independently of Tales of Trade. From the UnrealExtendedSQL plugin directory, prepare a fresh test project under the system temp folder. The script copies the host, UnrealExtendedSQL and UnrealExtendedFoundation without generated binaries. Run it again on a prepared host after changing the plugin. It then replaces the copied folders, so deleted files leave the build, and keeps the build output.

UnrealBuildTool also reads the build rules below a plugin's `Tests` folder. `Tests/.ubtignore` keeps the host's targets and modules out of projects that contain the plugin. Keep that file with the folder. Without it such a project gets a second Game target, and neither project file generation nor packaging works.

Preparation runs `MakeCatalog.py` with Python 3.11 or later and SQLite 3.37 or later. This creates a deterministic test catalog. The build rules stage it as UFS. The packaged executable needs no interpreter.

## Build and run

In PowerShell, adjust the UE 5.6 Engine directory for your installation. Stop on any failed command.

```powershell
$Engine = 'C:/Program Files/Epic Games/UE_5.6/Engine'
$Work = Join-Path $env:TEMP ("ESQL-" + [guid]::NewGuid().ToString('N'))
& ./Tests/PrepareHost.ps1 -Destination "$Work/Host"
$Project = "$Work/Host/ESQLProbe.uproject"
$Editor = "$Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
& "$Engine/Build/BatchFiles/Build.bat" ESQLProbeEditor Win64 Development "-Project=$Project" -WaitMutex
& $Editor $Project -run=ESQLMakeSample -unattended -nop4 -nosound -nullrhi "-UserDir=$Work/Generate"
& $Editor $Project -run=ESQLVerify -unattended -nop4 -nosound -nullrhi "-UserDir=$Work/Commandlet"
& $Editor $Project -unattended -nop4 -nosound -nullrhi "-UserDir=$Work/EditorTests" '-ExecCmds=Automation RunTests UnrealExtendedSQL;Quit' '-TestExit=Automation Test Queue Empty' "-ReportExportPath=$Work/Native"
& $Editor $Project -game -ESQLProbe -unattended -nop4 -nosound -nullrhi "-UserDir=$Work/EditorRun"
& "$Engine/Build/BatchFiles/RunUAT.bat" BuildCookRun "-project=$Project" -platform=Win64 -clientconfig=Shipping -build -cook -map=/Engine/Maps/Entry -stage -pak -archive "-archivedirectory=$Work/Package" -unattended -nop4 -nocompileeditor -skipbuildeditor
$Game = "$Work/Package/Windows/ESQLProbe/Binaries/Win64/ESQLProbe-Win64-Shipping.exe"
Start-Process -FilePath $Game -ArgumentList "-ESQLProbe -unattended -nosound -nullrhi -UserDir=`"$Work/ShippingRun`"" -WindowStyle Hidden -Wait
```

The editor automation suite includes `UnrealExtendedSQL.PIE.Isolation`. It requests two standalone in-process PIE worlds, opens the same logical file in both and verifies that reopening returns each world's original row. Run it in an idle editor.

Tests that write into the folders of the project they run in, such as its settings, source or assets, are compiled only into this host. A project that enables the plugin can run all the others. They keep to its `Saved` folder and the system's temporary one.

Normal `-ESQLProbe` runs write `Saved/ESQLProbe/Results.json` under the selected user directory. Require a fresh report with `passed` set to true. Compare the Editor and Shipping reports. The 128 prepared join times include submission, worker execution, the bounded wait for completion and game-thread delivery. They exclude rendering and the regular frame interval. To qualify a read-only installation, run with write access to the staged installation denied and verify the catalog is present only inside the pak. Passing from a writable install alone cannot demonstrate that property.

## Play and verify Expedition

For the [typed contract tests](../../Generation.md), register the Expedition profile as described in the [catalog build instructions](../../Studio.md#build-a-runtime-bundle) before starting the editor. After the first editor build run the following in a fresh host.

```powershell
& $Editor $Project '-run=ESQLGenerateBindings' '-Profile=expedition' '-Output=Source/ESQLProbe/GeneratedExpedition.h' -unattended -nop4 -nosound -nullrhi "-UserDir=$Work/Bindings"
(Get-Item -LiteralPath "$Work/Host/Source/ESQLProbeEditor/Private/Tests/ESQLGenerationTests.cpp").LastWriteTime = Get-Date
& "$Engine/Build/BatchFiles/Build.bat" ESQLProbeEditor Win64 Development "-Project=$Project" -WaitMutex
```

Run the automation command again. Check for `GeneratedExpedition.h exercised in native code.` under `UnrealExtendedSQL.Editor.ContractGeneration`. The test also runs the generated Blueprint read and command nodes. The explicit timestamp update makes the compiler recheck the optional header after its first generation.

The host also stages the [campaign sample](../../Samples/BlankSQL/Content/SQL/campaign). Add `-ESQLVerifyCampaign` to an `-ESQLProbe` editor game or Shipping launch to check a durable purchase, move the wallet through a player checkpoint and reopen the destination. In the report, `campaign_balance` verifies the travel result. The editor automation test `UnrealExtendedSQL.Session.Bundles` also reopens a consumer to check that its purchase event is acknowledged only once.

For the [generated bundle](../../Studio.md#build-a-runtime-bundle) check, add the two Expedition configuration entries to the prepared host before running the commandlet and cooker. Launch the packaged probe in a fresh user directory with `-ESQLProbe -ESQLVerifyGenerated -ESQLVerifyCampaign`. Check for `generated_open`, `generated_mapping`, `generated_reuse`, `generated_returning`, `generated_close` and `campaign_balance` in the same report. This verifies the UFS copy of the generated catalog, the named contract list, typed row mapping, statement reuse, a result hit and a committed wallet update. The editor fixture `UnrealExtendedSQL.Editor.BlueprintFeatures` runs a transaction with a typed result and the three mapping nodes in a transient Blueprint.

The [runtime tests](../../Source/ExtendedSQL/Private/Tests/ESQLFlowTests.cpp) exercise guarded transactions, JSON patches, frame commits, counters and timed jobs. Run `UnrealExtendedSQL.Session.CheckedMutations`, `UnrealExtendedSQL.Session.RoutedMilestones` and `UnrealExtendedSQL.Session.TimedJobs`. The last two reopen independent snapshots to check saved progress.

The sample commandlet creates and compiles a Blueprint graph containing **Read Named Query**. It refuses to replace an existing graph. Run this once in each new host before cooking. A regular Editor launch exposes **Extended Framework → SQL → SQL Workbench** for the host's tracked data. After editing the disposable host, use `& ./Tests/BuildExpedition.ps1 -Project "$Work/Host"` to refresh the generated content before rebuilding. A fresh preparation copies the original fixture over the sample source.

Launch the packaged `$Game` with `-ESQLPlay` to view the mission list. Press **B** to buy Pathfinder. The game saves to `Saved/Expedition/Player.db` under the user directory. Launch again with the same directory to resume. The automated run uses a separate `Probe.db`. Start it in a fresh directory each time.

```powershell
foreach ($Mode in @('Buy','Resume')) {
    $Run = Start-Process -FilePath $Game -ArgumentList "-ESQL$Mode -unattended -nullrhi -nosound -UserDir=`"$Work/ShippingPlay`"" -PassThru -Wait -WindowStyle Hidden
    $Report = Get-Content "$Work/ShippingPlay/Saved/Expedition/$Mode.json" -Raw | ConvertFrom-Json
    if ($Run.ExitCode -ne 0 -or !$Report.passed) { throw "Failed $Mode" }
}
python -B ./Tools/test_esql.py -v
python -B ./Tests/CheckoutProbe.py $Work
```

The last command checks out the prepared host's source from a private Git index into `$Work/Second`. It excludes all generated content, saves and binaries. Run `python "$Work/Second/MakeCatalog.py"` and `& ./Tests/BuildExpedition.ps1 -Project "$Work/Second"`. Repeat the Editor build, Blueprint generation and package commands with `$Project` pointing to the second project, a separate `-UserDir` and a fresh package directory. Set `$Game` to the second executable. Run both modes with `$Work/Replay` in place of `$Work/ShippingPlay`. Finally run `python -B ./Tests/CheckoutProbe.py $Work --verify` once. It compares both reports, checks the saved rows independently, exports twice, checks Git for changes and verifies that a real unresolved index with stage 2 absent prevents reconciliation.

## Compare live reads

Use the fresh host and compiled Blueprint above. Run `-ESQLLive` once in the editor game and once in Shipping with separate, empty user directories. The sample checks two ordered rows before the first write and after each of 24 commands. It compares the typed Blueprint answer with C++, an independent expected state, resident rows and lane membership. Every completion checks the revision and cumulative watcher counts. Failures include the first discrepancy in `Live.json`.

```powershell
$Reports = foreach ($Mode in @('Editor','Shipping')) {
    $Dir = Join-Path $Work "Live$Mode"
    if (Test-Path -LiteralPath $Dir) { throw "Use a fresh directory for $Mode" }
    $Exe = if ($Mode -eq 'Editor') { $Editor } else { $Game }
    $Flags = "-ESQLLive -unattended -nullrhi -nosound -nop4 -UserDir=`"$Dir`""
    if ($Mode -eq 'Editor') { $Flags = "`"$Project`" -game $Flags" }
    $Run = Start-Process -FilePath $Exe -ArgumentList $Flags -PassThru -Wait -WindowStyle Hidden
    $Raw = Get-Content -LiteralPath "$Dir/Saved/Expedition/Live.json" -Raw -ErrorAction Stop
    $Live = $Raw | ConvertFrom-Json
    if ($Run.ExitCode -ne 0 -or !$Live.passed -or $Live.compared_reads -ne 25) { throw "Failed $Mode. $Raw" }
    $Raw
}
if ($Reports[0] -cne $Reports[1]) { throw 'Live reports differ' }
```

With seed 41717, the 24 attempts include three refusals and four unchanged writes. Expect revision 21, six NULL fields and 17 table, 13 row and nine list calls. Use a fresh user directory for the expanded Expedition schema. Existing test snapshots predate the progress table.

## Test server-authoritative co-op

Each scenario ends with an [attachment transfer](../../Attachments.md) on the replacement player controllers. The owner uploads and downloads 16,421 bytes and then repeats the read with a cached stamp. The other player must receive a denial with no payload.

Build the development Editor target above. A packaged executable and the generated sample Blueprint are unnecessary for this test. The host uses the plugin's [network module](../../Networking.md) and enables Unreal's Iris plugin. Keep the host's registered subobject setting in `Config/DefaultEngine.ini`.

```powershell
python -B ./Tests/NetworkProbe.py $Editor $Project "$Work/Network"
if ($LASTEXITCODE -ne 0) { throw 'Inspect Network/Results.json and the case logs' }
```

The [driver](../NetworkProbe.py) launches four scenarios on Windows loopback. Use an empty path for each run. To repeat one case, append `--mode dedicated --iris 1` or `--mode listen --iris 0` with the desired combination. The driver checks the actual net driver on all three processes. It ends only the children it started after recording their results or reaching the timeout.

After travel, both clients request a [guest checkpoint](../../GuestCheckpoints.md). The driver opens each resulting file and checks the owner, projected columns, updated balance and crew membership.

Run again with a fresh directory and `--catalog-mismatch` to test [catalog diagnostics](../../Compatibility.md) on rejected joins. Both guests must report the changed price rows and index, a missing table and an extra table before any replica is opened. The recorded byte count only covers replica payloads.

Each [scenario](Source/ESQLProbe/Private/ESQLNetworkProbe.cpp) uses a fresh managed world, two trusted local clients, 5% outgoing packet loss and 60 ms of delay on the host. A public change arrives during a fragmented baseline. Ada spends 35 of 100 credits, ignores the first result, then repeats the same numbered request. Bo must see neither the private balance nor the crate. The hidden edit must produce zero row payload. The server then calls `ServerTravel` to reload Entry, replacing both remote channels. Each client retains its database and reads it while receiving the next stream. A final transaction moves the crate to Bo and removes access to the other crew's tools.

The server report counts SQL fragments including their headers. It excludes receipts, command calls, engine framing and retransmissions. Lag is the longest measured interval from queuing a visible projection until its application is confirmed, across both guests. It excludes the time spent changing maps. The native tests also exercise stale fragments, unauthorized partial transfers, corrupted batches, invalid resume positions and world switches.

### Flood the host

```powershell
python -B ./Tests/StormProbe.py $Editor $Project "$Work/Storm" --loss 5 --delay 60
if ($LASTEXITCODE -ne 0) { throw 'Inspect Storm/Results.json and the case logs' }
```

The [driver](../StormProbe.py) starts a host and three guests for each combination of listen or dedicated server with the standard or the Iris replication system. The host commits a visible change every frame for the whole run. Ada and Bo buy, upload, download and save checkpoints without a pause. Mallory sends about 900 broken remote calls a second, also after the host has closed that channel. Every purchase of the honest guests must be answered once, after its data, and the balances on the host must match. None of the host's own writes may be refused. `--loss` and `--delay` change the packet simulation, here and in `NetworkProbe.py`.

## Interrupt save publication

Use the staged Win64 Shipping executable from the host build. The [driver](../GenerationProbe.py) creates a fresh directory per case and runs only its own test children. Fault hooks are compiled only into the ESQLProbe targets. The checks exercise process loss and file operation errors on writable local storage. They do not simulate physical power loss.

```powershell
python -B ./Tests/GenerationProbe.py $Game "$Work/GenerationRun" --seed 50217 --workers 2
if ($LASTEXITCODE -ne 0) { throw 'Inspect GenerationRun/Results.json' }
```

The driver stops a transfer at four points and checks the recovered balances after two retries. For slot recovery it records the operations of a full-sync purchase, suspend, paired copy, pruning, deletion and close. The driver waits for the purchase reply before requesting suspend so the writer and the suspend signal have a reproducible order. Each boundary is exercised once with a returned error on a fresh world and once with an abrupt exit in a separate process. A new verifier process opens every result. The previous file must be byte-identical and queryable, and an acknowledged purchase must survive WAL recovery. A separate case changes a valid SQL value without breaking SQLite integrity. The verifier must select the previous generation.

`Results.json` records the seed and failure, if any. A case such as `stop_12` means an abrupt exit at the twelfth boundary, and `error_12` means an injected error there. The `barriers` counts check that the acknowledged debit, checkpointed position and published pair survive every later interruption, including exits before a child can report its result. Earlier exits must leave the previous generation selected. Keep the same seed, executable and storage settings when reproducing an error. The report covers the operations observed on this path. A different platform or journal configuration needs its own run.

The native suite also covers [release fixtures](Worlds.md), [snapshot APIs](Slots.md), [persistent readers and requests](Ledger.md) and [PIE inspection](PIE.md).

## Interrupt writes

Use a fresh report path outside the disposable test directory. The driver launches the actual binary, waits for the first committed acknowledgment before a random termination and kills only processes it started.

```powershell
python "$Work/Host/CrashProbe.py" $Game --jobs 4 --kills 150 --report "$Work/ShippingCrash.json"
python "$Work/Host/CrashProbe.py" $Editor --project $Project --jobs 1 --skip-stops --kills 2 --report "$Work/EditorCrash.json"
```

The reference trace opens a previously seeded WAL world, reads it, updates 128 indexed rows in a transaction and closes. Each stop trial repeats that trace on a fresh copy and expects exit 83 after the selected file operation. The independent Python reader opens a copy of the complete file set and checks integrity, row values, revision and acknowledgment history. The actual engine then reopens the untouched interrupted database. Each random worker also resumes its prior interrupted world.

For a smoke test, `--skip-stops --kills 2` runs only two random kills. Archive the full reports separately. Inspect `file_operations`, `stops_verified` and `kills_verified` before recording a full pass. These tests exercise process loss. Power failures and injected hardware errors need separate testing.

Retain the reports and remove only the temporary host, package and user directories created for this run.
