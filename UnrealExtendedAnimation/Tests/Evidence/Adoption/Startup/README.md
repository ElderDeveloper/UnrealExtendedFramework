# Editor startup verification

UE 5.6.1 CL 44394996 runs engine smoke tests before it initializes the editor and starts the requested animation queue. Both original `Condition failed` errors came from one engine test, `FStructuredLogFormatTest`. The original headless log records both failed checks and exit code zero. In all runs the editor language was English.

| Headless run | Formatting locale | Structured log smoke test |
| --- | --- | --- |
| Original | OS default tr-TR | Failed twice |
| Command-line diagnostic | en-US from `-locale=en-US` | Passed |
| Trial configuration | en-US from editor settings | Passed |

The [standalone editor fixture](../../../AnimationTrial/Config/DefaultEditorSettings.ini) sets its own formatting locale. This isolates a locale-dependent stock smoke test. It leaves the engine installation, operating system preferences, regular project editor and game localization untouched. The failure can recur in other editors under tr-TR. The trial uses verbose logging to identify the startup results. It keeps smoke tests enabled.

One headless attempt passed the startup checks but failed the independent animation reference test on the walking clip. The headless retest, D3D12 SM6 run and additional headless run measured a peak walking error of 0.074110 cm and 0.088483°. Each passed 383 engine smoke tests and the full animation queue, 48 headless or 55 rendered. The additional headless run records the standalone Zen service on loopback port 8679.

The three final extracts include the command line with local log and report paths removed, the editor language and locale, startup results, engine initialization, queue discovery, named completions and termination. The verifier rejects logged errors, missing startup checks, duplicate or incomplete animation results and missing completion. Use the original full log when checking a new run.

From the plugin directory, replay both captures with PowerShell.

```powershell
& ./Tests/VerifyStartup.ps1 -Log ./Tests/Evidence/Adoption/Startup/FinalCPU.txt -Mode NullRHI
& ./Tests/VerifyStartup.ps1 -Log ./Tests/Evidence/Adoption/Startup/FinalGPU.txt -Mode RenderOffscreen
& ./Tests/VerifyStartup.ps1 -Log ./Tests/Evidence/Adoption/Startup/IdleCPU.txt -Mode NullRHI
```
