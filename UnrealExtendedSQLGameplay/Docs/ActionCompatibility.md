# Dynamic Actions compatibility checks

## Compare the private matrix

Under the plugin directory, convert a trusted authored catalog into a private scratch file. Keep the fixture, its audit report and the disposable host outside the source tree and distribution.

```powershell
python -B Tools/convert_actions.py $SqlDatabase "$Scratch/Actions.json"
```

Run `UnrealExtendedSQLGameplay.DynamicActions.PrivateMatrix` with `-ESGActionFixture=<absolute path to Actions.json>`. Regenerate the fixture when the converter or the catalog changes. The [converter](../Tools/convert_actions.py) reads the catalog with an in-memory database. [PrivateMatrix](../Source/ExtendedSQLDynamicActions/Private/ESGDynamicMatrixTests.cpp) checks the native graph against the independent source walk and a control build without the grant.

The reference catalog has 11 base programs and 33 modifiers. Each pair runs at one and twenty stacks. The totals below count individual builds. Eligibility checks program-wide keywords and node tags. Local selectors then require all requested conditions on the chosen node. A match may preserve the original value.

| Classification | Builds | Check |
| --- | ---: | --- |
| Ineligible | 302 | The program lacks the required keyword or tag. |
| Eligible, kind in another slot | 4 | The selected kind occurs only outside the requested input slot. |
| Eligible, kind absent | 2 | No node of the selected kind exists anywhere in the base program. |
| Matched, unchanged value | 10 | Scaling zero damage or fire rate preserves zero at both ranks. |
| Changed graph or registered rule | 408 | Compare the edited node, value or rule against the source expectation and check the graph against its control. |

The 424 eligible builds include 418 matches. The native test checks the 16 eligible, unchanged builds against control executions and compares every emitted event. The companion `Actions.audit.json` identifies each affected item, modifier, rank, eligibility filter and available slots or unchanged field. The six absent targets are expected under the authored selectors. Broadening them would modify the wrong inputs. An isolated positive control checks a replacement whose intended target is absent from all base programs.

The test also compares reversed source order on 11 mixed builds, exercises a dependency introduced by another modifier, and runs 33 delayed SQL callback probes. The probes use a host-supplied signal and sampled provider results. A changed graph alone does not prove that a particular projectile, animation or physical collision will occur. Use the actual project adapter for those checks.

## Repeat activation over a live connection

Prepare a disposable host with Dynamic Actions enabled. Run [the loopback driver](../Tests/ESGNetProbe.py) with a fresh directory for each configuration.

```powershell
python -B Tests/ESGNetProbe.py $Editor $Project "$Scratch/ActionsListen" --actions --mode listen --iris 0
python -B Tests/ESGNetProbe.py $Editor $Project "$Scratch/ActionsServer" --actions --mode dedicated --iris 1
```

After the lost mining response, the replacement guest recovers its original request, observes the pinned double swing and receives an authoritative correction. The [controller fixture](../Tests/ESGActionProbe.inl) then reuses the connection with a separate scope. The guest may submit only the offered action, version, request, sequence and revision. The host removes the equipment source after each start, authorizes one delayed callback and settles the pinned build. A repeated guest intent must return its original revision after completion.

* Two fishing activations signal four catches.
* Three crop activations make six visits. Only visit five awards the bonus.
* Two spells make four impacts and dispatch twelve deferred effects through three generations per activation.
* Two manufacturing activations signal four completions.

The host restores the source between activations, retries its writes and sends only the owner's completion view. The [independent storage check](../Tests/ESGActionDomains.py) reopens the host database after process exit. It verifies all 48 committed requests, 39 host and nine guest replays, nine completion views, the resource debits and the dispatch order. Every action has ended and left only its small result, with nothing queued or running. The fixture uses Rules facts and events for costs and rewards. The host supplies callback signals. Physical casting, item delivery, growth timers and production stations require their respective project integrations.
