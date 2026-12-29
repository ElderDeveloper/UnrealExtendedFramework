# Localization Workbench layout profiles

Use a layout profile to check a translated plain-text label against the space available in a particular Slate or UMG widget. The check runs in the editor and leaves the archive and editor culture unchanged.

## Set up a quest HUD check

1. In the Content Browser, create a **Data Asset** of class **EF Localization Layout Profiles** (`UEFLocalizationLayoutProfiles`). Save it in an editor-only content folder excluded from packaged builds.
2. Set **Target Name** to your Localization Dashboard target, for example `Game`. An empty name applies to every target.
3. Add a row to **Profiles** and copy the text block's font, typeface, size and layout measurements. For the sample objective `Collect {Count} moon shards`, use these example values.

| Field | Example | Meaning |
| --- | --- | --- |
| Widget Path | `WBP_QuestHUD.Objective` | Label shown in the finding. The editor never loads this widget. |
| Namespace | `Quest` | Exact source namespace. |
| Key | `GatherShards` | Exact source key. All metadata variants with this key are checked. |
| Culture | `tr` | Exact translation code. Leave empty to check every translation. |
| Font | Your HUD font asset, Regular, 16 pt | Copy the typeface, point size, outline and spacing used by the label. |
| Max Width Pixels | 320 | Inner physical width after subtracting padding, icons and margins. |
| Scale | 1.25 | Effective physical pixels per Slate unit. This gives 256 Slate units of width. |
| Wrap | Enabled | Enable line wrapping at the specified width. |
| Max Lines | 2 | Height budget in full lines of the chosen font. |
| Count Samples | `0`, `1`, `12`, `99999` | Each number is rendered using the translation culture. |

4. Save the asset and run validation in Localization Workbench. Narrow the width until the example overflows, then restore the actual width and validate again. Add more profiles to exercise different screen sizes and widget uses.

## Supply representative arguments

`{Count}` uses **Count Samples**. A pattern such as `{Count} {Count}|plural(one=shard,other=shards)` selects the target culture's plural branch for each number. Ordinals use the culture's ordinal rules. Include values that exercise the relevant branches in each language.

For other arguments, put the exact protected token and its final visible value into **Token Samples**. For example, use `{Key}` → `Left Shift`, `{Name}` → `Alexandria` or `%03d` → `007`. The validator never executes a translation as a printf format string. Use a separate profile when the same token needs a different sample in another widget or culture.

## Interpret the result

- **Fits** means the measured samples fit the specified width and reference height. Slate shapes the samples in a text block and compares their desired size with the physical width and the height of the configured number of unwrapped lines.
- **Overflow** reports the failing usage and measured size. A single overflow takes precedence across matching profiles.
- **Not measured** identifies an unavailable font, sample, culture, renderer or unsupported format. Profile findings use the `UILayout` warning rule. Headless commandlets skip live rendering and report unavailable metrics for matching profiles.
- Without a matching profile, the inspector can report **Not measured**. The existing `UIExpansion` warning still compares relative width using a reference font.

The check models plain text. It cannot verify clipping by parent widgets, glyph availability, custom decorators, subtitle timing or safe areas in the packaged game. Rich text and unsupported modifiers require a project-specific implementation of `IEELocalizationUIValidationHook`. Registering a hook with `FEELocValidator::Get().SetUIValidationHook(...)` replaces the built-in layout checks for full validation. The hook sees staged entries, so previewing an unsaved candidate never calls it.
