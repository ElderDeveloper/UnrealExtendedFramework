# Cook assets referenced by SQL

Select **Project Settings → Extended Framework → Extended SQL Cooking**. Add each trusted source folder containing a `profile.json` to **Source Directories**. Project-relative paths work across machines. The list starts empty. The equivalent `Config/DefaultEditor.ini` entry is

```ini
[/Script/ExtendedSQLEditor.ESQLCookSettings]
+SourceDirectories=Database/project_data
bScanText=True
```

Declare asset and class columns in the [workbench metadata](README.md#unreal-integration). For example, `columns/item.json` could contain

```json
{
  "table": "item",
  "columns": {
    "icon": { "type": "asset", "class": "/Script/Engine.Texture2D" },
    "actor": { "type": "class", "base": "/Script/Engine.Actor" }
  }
}
```

Use full object paths such as `/Game/Icons/Apple.Apple` and generated class paths such as `/Game/Items/BP_Fruit.BP_Fruit_C`. Use SQL NULL for an unset optional reference. Native classes such as `/Script/Engine.Actor` are validated and need no cooked package.

## What happens during a cook

The Win64 editor module registers Unreal's **ModifyCook** delegate before commandlet startup returns. It builds each catalog from the published source files in a fresh temporary workspace with [the authoring tools](Tools/README.md) and the engine's Python. It reads every catalog row, even beyond the first grid page. An open workbench and its drafts have no effect. Keep the plugin's Tools directory and the project's field validation modules available on the cook machine.

The same property checks used for publication verify declared paths, classes and types against the asset registry. Save referenced assets to disk first. A broken declaration, missing required package, failed source build or conflict with the supplied NeverCook list logs a cook error. The delegate adds packages only after all profiles pass and skips existing entries.

**Scan Text** also collects existing packages named in plain text and JSON, including plugin mounts. The notes identify those columns. This scan is a convenience for literal paths. It cannot validate the intended object or discover dynamically assembled paths. Turn it off for strict metadata-only discovery. Supply dynamic dependencies through Unreal's Asset Manager or project cook rules.

The default behavior registers Unreal asset packages. To also build and stage matching SQL bundles on startup and cook, run **Configure SQL Catalog Staging** from an Editor Utility. See [generated runtime bundles](Studio.md#build-a-runtime-bundle). Projects using their own packaging workflow can leave automatic generation disabled. World saves, user content and runtime packs require their own asset policies.

## Foundation asset audit

With Foundation 1.8 or newer, explicitly including dynamic sources in the editor audit runs **Validate SQL Cook Profiles**. Each discovered package appears as a root labelled `SQL`. The audit reads published source files in a temporary workspace, even when automatic catalog builds are enabled. It leaves staged bundles, packaging settings and cook lists unchanged.

No configured profiles, a failed catalog check or disabled **Scan Text** are reported as coverage gaps. A failed profile suppresses the whole SQL result. Text matches are hints for existing packages. Supply paths assembled at runtime separately.

## Preview in Blueprint or C++

Use **Discover SQL Cook Packages** in an Editor Utility Blueprint to inspect one source directory. **Validate SQL Cook Profiles** checks the configured set. Both return a success flag, sorted package names, notes and an error message. These synchronous editor operations run on the game thread. They never load the referenced assets or publish changes.

In an editor module with an `ExtendedSQLEditor` dependency, include `ESQLCook.h` and call

```cpp
TArray<FName> Packages;
TArray<FString> Notes;
FString Error;
const bool bReady = UESQLCookLibrary::ValidateCookProfiles(Packages, Notes, Error);
```

The [automation test](Source/ExtendedSQLEditor/Private/Tests/ESQLCookTests.cpp) is `UnrealExtendedSQL.Editor.CookPackages`. For a packaged smoke test, pick a saved texture referenced only by SQL, verify it appears in the preview and in the cook output, then load it through the packaged game.
