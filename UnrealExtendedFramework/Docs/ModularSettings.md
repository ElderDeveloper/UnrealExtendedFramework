# Modular settings

A setting is an object with a gameplay tag, a value and an `Apply` function. The framework registers the ones you put into container assets, loads and saves their values, applies them, replicates the ones that belong to a player or the world, and fits them to the device the game runs on.

For the control and audio settings themselves (input modifiers, key binding, device profiles, audio mix, devices and voice), see [Input and audio](InputAndAudio.md) (in Turkish).

- [Set up](#set-up)
- [The three scopes](#the-three-scopes)
- [Changing a value](#changing-a-value)
- [Menu rows](#menu-rows)
- [Saving](#saving)
- [Device rules](#device-rules)
- [Built-in settings](#built-in-settings)
- [Writing a setting](#writing-a-setting)
- [Console commands](#console-commands)
- [Tests](#tests)

## Set up

1. Start the editor with the plugin enabled. It adds the tags of the built-in settings to `Config/Tags/ExtendedSettingsTags.ini` in your project. Restart it once so that it reads them, and commit the file, because a packaged game needs it. After an update that brings new settings, do the same.
2. Create a **Modular Settings Container** data asset and add the settings you want to its list.
3. Open **Project Settings → Extended Framework → Extended Settings** and assign the container to **Local**, **World** or **Player Settings Containers**.
4. For world settings, add `UEFWorldSettingsComponent` to your GameState. For player settings, add `UEFPlayerSettingsComponent` to your PlayerState.

Nothing has to be loaded by hand. [UEFModularSettingsSubsystem](../Source/UnrealExtendedFramework/ModularSettings/EFModularSettingsSubsystem.h) reads the file and applies every local setting when the game instance starts, before the first map.

## The three scopes

| Scope | Lives on | Who changes it | Saved in |
|:--|:--|:--|:--|
| Local | The game instance's settings subsystem | This machine | `ModularSettingsSave` |
| Player | `UEFPlayerSettingsComponent` on the PlayerState | The player it belongs to; it replicates through the server | `EFPlayerSettings` on the player's machine |
| World | `UEFWorldSettingsComponent` on the GameState | The server; it replicates to everyone | Not saved |

A tag may exist in more than one scope. **Auto** looks for it in the order Player, World, Local.

Only the owning player or the server can change a player setting. Other clients can read it. A rejected instant change preserves an earlier draft. A player's own change shows at once and is sent to the server. If the server refuses it, the player keeps seeing their choice and nobody else does.

## Changing a value

The [Blueprint library](../Source/UnrealExtendedFramework/ModularSettings/EFModularSettingsLibrary.h) reads and changes a setting in any scope: `SetModularBool`, `SetModularFloat`, `SetModularSelectedIndex`, `AdjustModularIndex` and the matching getters. A widget that calls them means the player who owns it, so each split-screen player has their own settings.

**Apply Immediately** decides what happens to a change:

- **On** applies the change immediately and requests a save.
- **Off** waits for the player to confirm the change.

These functions of the settings subsystem handle waiting changes in every scope at once:

| Function | Effect |
|:--|:--|
| `HasPendingChanges` | Whether anything waits |
| `ApplyAllChanges` | Applies and saves everything that waits |
| `RevertPendingChanges` | Drops it |
| `RevertToPreviousSettings` | Undoes the last `ApplyAllChanges`, for a "Keep these settings?" dialog |

A local setting holds the new value while it waits. A player or world setting keeps the value in effect, because that is what replicates and what gameplay reads. Use the setting's `GetShownValue` to draw a row: it gives the waiting value if there is one. The two components have functions of their own for one player's or the world's changes alone.

A change that waits does not reach the file when another setting is applied and saved in the meantime. For a local setting, an explicit `SaveToDisk` or `SaveToDiskAsync` writes it as it is.

`ResetToDefaults` applies and saves editable local settings under the requested tag. An empty tag resets all editable local settings. Resetting Overall Quality to a preset includes its quality rows. An edit on another page still waits for confirmation. Reset also clears a preference held for an unavailable option, even when the page already shows the default.

Local undo restores the rows changed in the last batch once. Loading settings or reapplying device rules establishes a new baseline. If a saved option becomes unavailable while the menu is open, cancelling a draft keeps the original preference for when that option returns.

## One Apply button for a menu

Get [UEFSettingsSession](../Source/UnrealExtendedFramework/ModularSettings/EFSettingsSession.h) from the **owning Local Player**. This optional session is useful for a menu with deferred settings and key bindings.

1. Call **Begin Settings Session** before editing. Choose the scopes your page handles. Only Local is enabled by default. Player and Bindings belong to this player. World requires authority. A machine can have a single owner for Local and a single owner for World. Begin refuses existing drafts in the selected scopes.
2. Use **On Confirm** rows or set **Apply Immediately** to false. Instant edits take effect independently and survive Discard. With Bindings enabled the session opens the input editor. Use the normal binding and conflict nodes inside it.
3. Bind the button to the session's **Has Pending Changes**. **Get Settings Diff** lists the applied and proposed values by tag and scope. **Get Pending Changes** adds binding differences, unresolved conflicts and the live preview flag.
4. Call **Validate Changes**. Resolve any binding conflict or invalid value before applying. If the profile or player changed, discard the old session and rebuild the page. Finish the [display preview](RenderSettings.md) explicitly with **Confirm Render Preview** or **Cancel Render Preview**. The timeout still restores the old display. Both Apply and Discard wait for this decision.
5. **Apply Changes** runs validation again, applies bindings first and then the selected setting scopes. **Discard Changes** drops those drafts. A successful Apply or Discard ends the session. Open a new session for another round of edits. Discard an open session when closing a reusable widget.

The session owns entire selected scopes. Avoid calling the older global apply and revert functions or opening a second binding editor on top of it. Apply can return `Interrupted` when a callback changes the owner or starts a preview. Inspect each scope and check whether the session is still active before resuming. A lock acquired during Apply leaves the rejected draft available for correction. The stores commit independently. `Applied` confirms the runtime operation. Storage can still be pending and the server can still respond to a player's change.

## Menu rows

The row widgets are in [ModularSettings/UI](../Source/UnrealExtendedFramework/ModularSettings/UI). Make a Widget Blueprint with one of them as its parent, add the widgets that the Blueprint compiler asks for, and set **Settings Tag**, **Settings Source** and **Confirmation Type**.

| Class | For |
|:--|:--|
| `UEFSettingsWidgetBool`, `UEFSettingsWidgetBoolStepper` | A switch |
| `UEFSettingsWidgetFloat`, `UEFSettingsWidgetFloatSlider` | A number |
| `UEFSettingsWidgetMultiSelect`, `UEFSettingsWidgetMultiSelectStepper` | A list of options |
| `UEFSettingsWidgetStepper` | A switch or a list |
| `UEFSettingsWidgetAudioDevice` | An audio device with a level meter |

A row looks after itself:

- It is collapsed where the device hides the setting, and disabled where the player may not change it: the device locks it, or it is a world setting on a client.
- It lists only the options the device offers.
- It goes back to the real value when a change is refused.
- It follows late player and world components, even while paused. Auto rechecks the selected scope and ignores clicks intended for an old source.

For a row of your own, derive from [UEFSettingsWidgetBase](../Source/UnrealExtendedFramework/ModularSettings/UI/EFSettingsWidgetBase.h) and draw the value in `OnTrackedSettingsChanged`.

The nodes **Wait For Modular Settings Change** and **Wait For Modular Settings Pending Changes** tell you when a setting changes and when something starts or stops waiting, for example to show an Apply button.

Keep the **Async Task** output and call **Cancel** when a page stops listening, especially if you reuse its widgets. The nodes also stop when their context is destroyed or their world closes. They track replacement controllers and components while the game is paused. In split screen a widget's change listener follows its owning player. The pending state covers all local players.

## Saving

Values are saved by their tag. A local value that equals the default is not written, so it follows the default when an update changes it. A player's file holds every value.

The save also keeps what cannot be used right now, and hands it back once it can be:

- an option that is locked, such as an item the player does not own yet
- an option or range this device does not offer
- a value for a list that is filled later, such as the subtitle styles
- a tag this build does not know

Automatic local saves keep the last confirmed values of rows awaiting a decision. The explicit **Save to Disk** and **Save to Disk Async** nodes include edits still on screen. Use **Apply All Changes** to confirm a menu.

**Get Save Status** reports the most recent local request. Bind **On Save Status Changed** for status and request ID. Player components expose **Get Player Save Status**. A session can report both and any binding save failure after Apply.

| State | How the UI should respond |
|---|---|
| Idle | No write to report since loading |
| Queued / Saving | Show progress. A newer queued snapshot can supersede a slider update |
| Saved | The platform completed the write |
| Failed | Show a retry action. **Retry Save** reuses the failed local snapshot without applying any rows again |

Local automatic saves batch slider changes for up to 150 ms before starting a write. A local slot has at most one write in flight. A synchronous save or reload can wait in the queue behind an active platform write. Wait for the status or load event before assuming the file has changed. A new write request or a reload supersedes the retry image. A blocked write during a pending load has no retry image. Resolve the load before editing.

The Foundation 1.16 event `Extended.Settings.Committed` announces an applied local value change, including an instant edit, Apply, Undo and render confirmation. Drafts, cancellations and unchanged values are silent. Observe save status separately. Enhanced Input reports that a write was requested. Its API does not confirm the final file write.

Both `LoadFromDisk` and `LoadFromDiskAsync` apply the imported values before notifying rows and firing `OnSettingsLoaded`. A new load supersedes any older asynchronous load. Wait for the latest load to finish before saving. A write requested while a read is pending is refused. An asynchronous save reports success via `OnSettingsSaved` and failure via `OnSettingsSaveFailed`. These callbacks describe individual writes. For a menu that can submit several requests, use the status and request ID to display progress for the latest one.

When a file cannot be read, the loader attempts a backup in `<slot>_unreadable`. Local settings also keep the original version 1 file in `<slot>_v1` when migrating it. If a backup cannot be written and read back byte for byte, later saves retry the backup before replacing a local file.

A player component keeps the original slot locked even after the backup succeeds. It retries a failed backup at EndPlay only for the same platform user. After recovering the file, call **Load Player Settings** to restore access.

Platform user 0 keeps `EFPlayerSettings` and can import the original shared `PlayerSettingsSave`. Other platform users have separate slots named `EFPlayerSettings_User_<id>`. Older positional files such as `EFPlayerSettings_2` remain on disk. They are not automatically imported because the former split-screen position does not identify an account. For a shared platform ID, only the first local player can access its file. Create a new player component on account switch. A delayed write from the previous component cannot follow the new user.

**Device Scoped Settings** in the project settings lists the tags that belong to the device rather than the player. They are saved per device family, so a PC and a handheld that share a cloud save each keep their own. A setting's own **Scope** wins over the list.

## Device rules

Rules in `DeviceProfiles.ini` fit the local settings to a device: another default, a setting that is locked or hidden, fewer options, a narrower range.

```ini
[Windows ModularSettingsDeviceRules]
DeviceFamily=Desktop
+Rules=(Setting="Settings.Display.FrameRateLimit", HiddenOptions=("40","45"))
+HardwareRules=(VideoMemoryBelowMB=6000, Apply="LowMemory")

[LowMemory ModularSettingsDeviceRules]
+Rules=(Setting="Settings.Graphics.TextureQuality", Default="Medium", HiddenOptions=("Ultra"))

[SteamDeck ModularSettingsDeviceRules]
DeviceFamily=Handheld
+Rules=(Setting="Settings.Graphics.ShadowQuality", Default="Low")
+Rules=(Setting="Settings.Display.DisplayMode", Availability=Hidden, Default="Fullscreen")
+Rules=(Setting="Settings.Graphics.Upscaler.ResolutionScale", Max="100")
```

A section is named after a device profile, or after the `Apply` of a hardware rule.

| Rule | Effect |
|:--|:--|
| `Setting` | The setting's tag |
| `Default` | The default on this device |
| `Availability` | `Visible`, `Locked` (shown, not changeable) or `Hidden`. The last two hold the default |
| `AllowedOptions`, `HiddenOptions` | Which options of a list are offered |
| `Min`, `Max` | A narrower range for a number |

Values are written as they are saved: the option's id, `true` or `false`, or a number.

A quality setting needs no rule for its default. It takes the level that the device profile gives its scalability group, as in `+CVars=sg.ShadowQuality=1`.

| Hardware rule | Holds when |
|:--|:--|
| `VideoMemoryBelowMB`, `VideoMemoryAtLeastMB` | The graphics card has less, or at least as much |
| `SystemMemoryBelowGB`, `SystemMemoryAtLeastGB` | The machine has less, or at least as much |
| `DisplayMegapixelsBelow`, `DisplayMegapixelsAtLeast` | The screen has fewer, or at least as many. 1920x1080 has 2.1, 3840x2160 has 8.3 |
| `GPUName` | The graphics card's name matches this regular expression |

Every condition in a rule has to hold. The sections are read in this order, and a later rule for the same setting replaces the earlier one as a whole:

1. the active device profile's parents, from the root down, and then the profile itself
2. the device profile fragments the engine matched
3. the sections of the hardware rules that hold

Hardware rules come only from the most specific profile that has a section. A handheld with a section of its own is therefore not measured by the desktop's numbers.

`Settings.Device.Dump` logs what all of this came to. **Apply Device Rules** in the project settings turns it off.

## Built-in settings

Put a class into a container to use it. The ones not listed here do what their name says.

### Graphics

**Overall Quality** (`Settings.Graphics.OverallQuality`) sets every quality setting that is registered:

| Preset | Quality settings | Texture filtering | Reflections, bloom |
|:--|:--|:--|:--|
| Low | Low | 1x | Low |
| Medium | Medium | 4x | Medium |
| High | High | 8x | High |
| Ultra | Ultra | 16x | Ultra |

A mix of levels reads as **Custom**, which the player cannot pick. An option a device rule hides becomes the nearest one it offers.

**Upscaler** (`Settings.Graphics.Upscaler`) offers the upscalers that the build includes and the machine supports, and the mode settings of the others are hidden. Choosing DLSS turns it on. **DLSS Ray Reconstruction** is a switch of its own, hidden where the machine has none.

### Display

| Setting | Tag | Notes |
|:--|:--|:--|
| Brightness, Contrast, Saturation | `Settings.Display.Brightness`, `.Contrast`, `.Saturation` | Multiplied into the final colour grading, on top of the cameras and volumes; 1 is the game's own look. The UI and scene captures stay as they are. A project that replaces the tonemapper with a material of its own has to use the values in that material. |
| Render Settings | `Settings.Graphics.Rendering.Mode` | Enable Render Settings to use verified Native output modes, Custom, Supersampling, Upscaling or Dynamic. [Setup, previews and Render Inspector](RenderSettings.md). |
| Display Monitor | `Settings.Display.DisplayMonitor` | Lists the attached screens and moves the window there in any window mode. While a chosen screen is unplugged, the save keeps the choice. The editor's windows are never moved. |
| HDR | `Settings.Display.HDR` | Has a row only where the project allows HDR (`r.AllowHDR=1` in `DefaultEngine.ini`) and the screen can show it. Not applied in the editor. |
| Field of View | `Settings.Display.FOV` | Widens or narrows what the player's cameras show, so a camera that zooms in still does. Set **Camera Field Of View** to what your cameras normally have, and the default to the same. Cameras placed in the level and those of a sequence keep their framing unless **Affects Placed Cameras** is on. |
| UI Scale | `Settings.Display.UIScale` | On top of the project's DPI scaling. |
| Safe Zone | `Settings.Display.SafeZone` | How much of the screen's safe zone the widgets inside a Safe Zone keep clear. Has a row only where the screen reports one. Try it with `r.DebugSafeZone.TitleRatio 0.9`. |
| Colorblind Mode | `Settings.Display.ColorBlind` | The engine's colour correction, over the whole window. **Strength** sets how strong it is. |
| Language | `Settings.Display.Language` | The languages the game is localized into, and **System Language**, the one the game started in. Has a row only when there is a choice. The editor keeps its own language. |

The default of each of these leaves the game as it is.

### Audio

Without an audio mix profile, each volume setting changes its Sound Class in the Sound Mix it names. That mix has to be active, as the base mix or pushed by the game. An [audio mix profile](InputAndAudio.md) takes care of the classes, the mix and the rows together.

### Accessibility

The [subtitle settings](../Source/UnrealExtendedFramework/Systems/Subtitle/UserSettings/EFSubtitleUserSettings.h) reach the subtitles of the player they belong to. **Subtitle Style** builds its options from the profiles in the subtitle project settings.

## Writing a setting

Derive from `UEFModularSettingsBool`, `UEFModularSettingsFloat` or `UEFModularSettingsMultiSelect`, in Blueprint or C++, and implement `Apply`. Add the setting's tag to the project's gameplay tags.

```cpp
UCLASS(Blueprintable, EditInlineNew, DisplayName = "Camera Shake")
class UMyCameraShakeSetting : public UEFModularSettingsFloat
{
    GENERATED_BODY()

public:
    UMyCameraShakeSetting()
    {
        SettingTag = FGameplayTag::RequestGameplayTag(TEXT("Settings.Gameplay.CameraShake"));
        DisplayName = NSLOCTEXT("MyGame", "CameraShake", "Camera Shake");
        ConfigCategory = TEXT("Gameplay");
        bNeedsPlayerController = true;
        DisplayMax = 100.f;
    }

    virtual void Apply_Implementation() override
    {
        for (APlayerController* Controller : GetAffectedPlayerControllers())
        {
            if (AMyCameraManager* Camera = Cast<AMyCameraManager>(Controller->PlayerCameraManager))
            {
                Camera->ShakeScale = Value;
            }
        }
    }
};
```

What to know:

- **`DisplayMin` and `DisplayMax`** are what a row shows for `Min` and `Max`: 0 to 100 for a value from 0 to 1 here.
- **Call `RefreshAndApply`, not `Apply`, from C++.** Since UE 5.5 a C++ setting's `Apply` no longer refreshes the setting first when **Refresh Before Apply** is on.
- **`bNeedsPlayerController`** is for a setting that works on the player's controller. Local settings load before the first player exists, and every map brings a new controller, so such a setting is applied again each time.
- **`GetAffectedPlayerControllers`** gives the controllers to change: the owner's for a player setting, and none on the machines of others.
- **`AdjustViews`** changes the picture or the field of view on top of the game's cameras, as Brightness does.
- **`IsSupportedOnThisMachine`** hides a local setting that would do nothing here.
- **`OnRegistered`** is the place to build an option list. For one that changes later, implement `RefreshValues` and call `RefreshNow`.
- **`OnUnregistered`** is the place to take back what the whole process shares, or the editor keeps it after a play-in-editor game.

## Console commands

| Command | Effect |
|:--|:--|
| `Settings.Set <Tag> <Value>` | Changes, applies and saves a local setting |
| `Settings.Device.Dump [Filter]` | Logs the device profile, the hardware, the rules and each setting's default, availability and hidden options |
| `Settings.Device.Refresh` | Reads the device rules again and applies every local setting, after an edit of `DeviceProfiles.ini` |
| `Settings.Upscaler.Status` | Logs the upscaler settings |
| `Settings.Upscaler.Set`, `.DLSS.Mode`, `.DLSS.RayReconstruction`, `.FSR.Mode`, `.FSR.Sharpness`, `.XeSS.QualityMode`, `.FrameGeneration`, `.ResolutionScale` | Change one of them |
| `Settings.Render Native [<width>x<height> [seconds]]` | List the active display's selectable output sizes, or preview one at 100% render scale. |
| `Settings.Render Preview <width>x<height> [seconds]` | Preview a scene render size while keeping the output unchanged. Use `Settings.Render Status`, `Settings.Render Confirm` or `Settings.Render Cancel`. |
| `Settings.Display.TestAspect <Aspect> [Mode]` | Sets the largest resolution of that shape that fits the screen. The aspect is `16:9`, `19:9`, `21:9`, `32:9` or `Native`, the mode `Windowed`, `Fullscreen` or `Borderless` |

## Authoring checks and live inspection

Run `UnrealEditor-Cmd.exe MyGame.uproject -run=EFValidateSettings -unattended -nop4` before packaging. The equivalent controls command is `-run=EFValidateControls -AllSettings`. The original controls-only invocation remains available.

The validator checks tags within each scope, numeric ranges, fixed options and defaults, configured containers, direct soft references, input mappings, audio profiles and device rule conflicts. Dynamic device lists can be empty at authoring time. A tag can intentionally exist once in each scope. Blank labels or unavailable string table entries warn by default. Pass `-RequireLocalization` to treat these as errors. This check covers authored labels. Use the Localization Workbench to review translated cultures.

In PIE open **Framework → Modular Settings Inspector**. Select the instance and player, search by tag or value and filter to pending changes. Select a row to inspect its source, access, held preference, profile and change order. **Saved** reads the latest successful local image. **Default** means the sparse file has no override. The display countdown is read-only. Use the linked Input, Audio and Render inspectors for device-specific details.

## Tests

The original 14 settings tests passed in the [UE 5.6.1 and 5.8.4 PlanTrial runs](../../Tests/PluginPlans/Verification.md). The player fixture explicitly marks its controller as local because UE 5.8 no longer infers this from standalone mode without a net driver. The trial copies the gameplay tags from [ExtendedSettingTags.csv](../Source/UnrealExtendedFramework/ModularSettings/Tags/ExtendedSettingTags.csv) into the project before the first editor launch. On a new host, check that `Config/Tags/ExtendedSettingsTags.ini` is present before running commandlets. The first cold launch can construct setting defaults before the module writes the file.

The automation tests are under `UnrealExtendedFramework.ModularSettings`, in the plugin's [Tests](../Source/UnrealExtendedFramework/Tests) folder. They run in the editor and write to files of their own, never to the project's settings. The [validation script](../../Tests/PluginPlans/README.md) builds a trial project and runs them too.

The extended suite includes `WorldConfirm`, `RowSources`, `WriteQueue`, `Session`, `CommitMessages`, `EditorValidation`, `Inspector` and `UnrealExtendedFramework.Input.BindingDraft`. The [network PIE trial](../../Tests/PluginPlans/Placement/PlanTrialPlacement.cpp) also checks that split players cannot both own Local, while a second client can open its own menu. Run it in the [integrated trial](../../Tests/IntegratedVerification.md) with `Automation RunTests PlanTrial.Messages.NetworkPIE`.

For a manual acceptance pass, drag a volume slider while paused and check the final value after restart. Change a key with a modifier and cancel the session. Open a timed render preview, check that ordinary Apply cannot confirm it, and let it expire. Repeat with a monitor mode that the active GPU and screen offer. Close the last meter and verify audio analysis stops. Repeat the menu test with a newly joined player while the first player's page is open.
