# Extended Animation visual checks

The dockable editor renders all 20 screens in Slate. The original HTML serves only as an offline visual reference. Running the editor and its native automation tests requires no browser or Node.js installation.

## Capture the reference

Run from the project root with Node.js, the `playwright` and `pngjs` modules on the Node search path, and Chrome installed. Set `CHROME_CHANNEL=msedge` to use Edge. The browser runs headless in an isolated, offline profile. The checks use the original project HTML directly.

```powershell
$tool = 'Plugins/UnrealExtendedFramework/UnrealExtendedAnimation/Tests/Studio/StudioParity.cjs'
$out = Join-Path $env:TEMP "EAnim-Studio-$([guid]::NewGuid().ToString('N'))"
node $tool capture Documents/ExtendedAnimationEditor.html "$out/Reference"
```

The reference run visits the 20 screens, verifies their navigation order and checks for script errors and empty views. It saves each PNG and a hash manifest. It also checks editing a graph, undo, redo, saving and reloading a draft, validation and repair, playback, scrubbing, cue creation, replay fault injection and changing a cloth pin. The smoke tests edit only the temporary browser profile.

## Capture the native client

Build the editor target first. Run the following with a renderer. The editor performance override keeps the offscreen window updating while another application is in the foreground.

```powershell
$editor = 'C:/Program Files/Epic Games/UE_5.6/Engine/Binaries/Win64/UnrealEditor.exe'
$project = (Resolve-Path TalesOfTrade.uproject).Path
& $editor $project /Engine/Maps/Entry -d3d12 -RenderOffScreen -NoHighDPI -unattended -nop4 -NoThrottle '-ini:EditorSettings:[/Script/UnrealEd.EditorPerformanceSettings]:bThrottleCPUWhenNotForeground=False' -nopause -nosound -locale=en-US -EAnimStudioCapture '-ExecCmds=Automation RunTests UnrealExtendedAnimation.Editor.StudioCapture;Quit' '-TestExit=Automation Test Queue Empty' "-abslog=$out/Editor.log"
```

Verify that the named test succeeded in this log and that all 40 PNG files in the two capture folders were written during this run. An ordinary test run without `-EAnimStudioCapture` skips the capture. The test creates a 1440 × 900 Slate client without window decorations. It loads a transient character program and quality profile, navigates the editor's actual screen routes and waits for each to paint. It keeps the original character captures in `StudioCaptures`, then opens a transient Atlas starter via the same editor and writes 20 more frames to `AtlasCaptures`. The second pass shows the bind pose on rig and parts, seeks to 140 ms in the strike take on the bank screen and uses 640 ms for program playback. It checks both handoff participants and the selected garment solver. The Atlas automation test also checks the planted stance, paired handoff sockets at 450 ms on an 800 ms clock, facial isolation and restoration, morph data, and non-destructive weight visualization. The record panel tests cover hidden sections and slot visibility. It rejects a wrong image size, a repeated frame or an image without bright content. The automation run has no live PIE gameplay session, so the runtime panels can show their waiting states. The Crowd profiler can display process-wide editor frame timings in that case. These values and the rendered poses are part of the image comparison.

## Exercise live editor controls

Run `UnrealExtendedAnimation` with the same flags for the full suite. `Editor.StudioLive` creates a transient PIE world, drives a real playback component and rendering surface, and checks recording, pause, replay and export. It tears down that world separately from the screenshot tests. `Editor.StudioWorkload` exercises the on-demand local pose benchmark. The Atlas tests cover material preview isolation, restoration and disabled cue behavior. The capture test also checks that rig selection and the inspected joint agree, that the receiver owns the handoff after the grab, and that leaving the paired views restores the full program clock. With `-EAnimStudioCapture -RenderOffScreen`, `Editor.StudioNative` opens the registered dock tab, verifies native content and closes it if the test opened it. `Editor.Studio.RecordControls` checks cue routing, marker conversion between unequal role clocks and generation of a simulated cloth grid.

`Editor.StudioNative` opens and dismisses the native checklist on all 20 routes. It also tests explicit compile failures with automatic diagnostics enabled and disabled, recovery after repair and profile inheritance. The test restores the settings without writing to project configuration. `Editor.Studio.RecordActions` checks record interactions. `Editor.StudioLive` steps through replay and recorded surface observations while checking the play token and packet count. `Editor.Studio.PlotEditing` covers grid topology and pin edits. `Editor.StudioWorkload` checks private-pose demand, strategy eligibility and measured chart samples. The Atlas tests check wind displacement, pinned points, deterministic scrubbing and restoration of animated drivers.

`Editor.Studio.LocalPhysics` verifies the scrubbed impact sequence, body fitting, that every recorded step falls under gravity, root ownership, an obstructed capsule sweep, a successful retry and cleanup on scrub and recompile. `Editor.StudioLocalCapture` checks a local CPU recording and scene transfer. `Editor.Studio.LocalTransfer` runs the network page's late join, slot reuse, role loss and cancellation cases against the real stage, codec and replicas. `Editor.Studio.Atlas` also checks that the armor's joints hold in a partial and a full takeover, and that its holds, window and layer modes act as authored. `Editor.Studio.BankAtlas` exercises key and page addressing. Compare each capture set against the same reference and retain both scores. A test pass confirms the behavior under test. Exact visual parity requires zero changed pixels on every screen.

`Editor.StudioInput` works the editor through Slate’s own pointer and key routing. Pass `-EAnimStudioInput` with `-RenderOffScreen`. Without both flags the tests skip, because only Unreal’s null desktop may receive this input. The `handoffs` test types in a field and presses the next control, tabs, commits with Enter, uses the shortcuts, cancels a scene, removes a marker and adds a record on every list screen. The 20 tests named after a screen open every section except **Advanced properties**, press each control of a new Atlas program, one at a time, and write what changed to `Saved/ExtendedAnimation/Clicks/<screen>.tsv`. They fail when an edit does not undo in one step or a control replaces the open document. Look for `NOTHING` and `UNREACHABLE` in the files. A control that already shows its value, or asks for confirmation in an unattended run, can report `NOTHING`. The sweep takes about four minutes in one process. In a copy made by `PrepareTrial.ps1` several processes can share the screens.

The transient world is separate from the game level. A full network session, GPU profiling on target hardware and saving new content through the asset dialogs need separate verification.

## Compare native and reference captures

```powershell
node $tool compare "$out/Reference" Saved/ExtendedAnimation/StudioCaptures "$out/Report"
node $tool compare "$out/Reference" Saved/ExtendedAnimation/AtlasCaptures "$out/AtlasReport"
```

After painting, the native test saves each visible outer panel’s bounds beside the PNG in `<screen>.bounds.json`. The `geometry` section compares these client-space rectangles with the browser layout in the capture manifest. It includes the viewport and timeline where present. Each rectangle lists the rounded left, top, right and bottom edges. Older sets without any geometry files still allow RGB comparison. An incomplete set of geometry files fails validation. Matching panel rectangles only establishes the outer layout at this resolution.

The comparison reads all displayed RGB channels at original resolution. Each screen gets an absolute difference image amplified 4× and an entry in `Comparison.json`. The capture manifest records each screen’s panel boundaries from the reference layout. The `panels` section of `Comparison.json` attributes every pixel once. The 3D viewport and timeline take precedence over the surrounding workspace. The comparison verifies that all panel counts and errors sum to the full frame. The report counts all changed pixels and those with a channel difference over 8. It gives the exact pixel percentage, mean absolute channel error and largest channel error. Exit 0 means every RGB value and every available panel edge matched. Exit 1 means a visible channel or panel edge differed. Exit 2 means the run could not be evaluated. Check the difference images for layout, font rendering, antialiasing, hover state and frame timing. Asset names, real viewport geometry and waiting states can differ from the HTML examples. The report counts those differences. A successful native capture establishes that each screen painted, while a pixel match requires a clean comparison report.

The reference command accepts an optional width and height in pixels. The native automation test uses 1440 × 900. Compare only images of identical dimensions. Remove the temporary reference and report directory after reviewing the results.
