# Contract nodes, native bindings and usage checks

Register each trusted project directory containing `profile.json` under **Project Settings → Extended SQL Cooking → Source Directories**. Use one profile ID per directory. Each named query or command needs a matching `<id>.contract.json` and `<id>.sql` in `queries/` or `commands/`. Keep field IDs stable across renames. Open the corresponding runtime session and load its contracts before executing a generated call.

## Blueprint graphs

The **Blueprint** tab of the Extended SQL window shows the node of the open query with its pins. **Add to Blueprint** places it in a graph that is open in Unreal, or in a new Actor Blueprint whose Begin Play runs it. A node uses the published contract, so publish changes first. **Find uses** lists the Blueprints and generated structs that name the query and opens them. `UESQLCodegen::FindSQLUses` gives the same list to native code and Editor Utilities.

The contract's optional `node` is the node's title and an output's `member` is the name of its pin. An output of type `text` with `"pin": "localized"` arrives as Text, with `"pin": "json"` as **EF Json Value**. The tab edits these members for visual and handwritten queries.

You can also search an Event Graph under **Extended SQL → Generated → <profile>** for the contract name. The editor discovers actions at startup. After editing a contract on disk, run **Refresh SQL Nodes** in an Editor Utility Blueprint. Refreshing the menu leaves existing graph instances intact.

- Wire inputs by name. A new node starts with the declared defaults where available. Set **Is Null** to send SQL NULL. An unconnected required input sends its current pin literal.
- Use **On Success** and **On Failure** for completion. A `many` declaration produces one array per output, in the same row order. For a single or optional row, check **Row Count** before reading the scalar outputs. Nullable outputs include matching **Is Null** pins. Byte values use **ESQL Bytes** with a **Data** array. Connect it with Make and Break nodes or with **Split Struct Pin**. **Rows** remains available for general mapping. The node decodes a connected output once when the query completes, so a loop over a `many` output does not decode the rows again.
- The compiler checks stable field IDs, direction, cardinality, types and nullability. A rename with the same ID keeps the wire. Review changed defaults and labels on existing nodes. Replace incompatible instances and reconnect them. Builds use the normal runtime session and async operations. The node module is uncooked. The compiler reads a contract again only after its file changes in size or modification time.

## C++ and Editor Utilities

Call `UESQLCodegen` from `ESQLCodegen.h` in a module depending on `ExtendedSQLEditor`, or use its **Extended SQL → Generation** Editor Utility Blueprint functions. **Preview SQL Header** takes the profile ID and an ASCII header stem such as `GeneratedExpedition`. **Generate SQL Header** takes a file path under an existing project `Source` directory. The commandlet offers the same file generation.

```powershell
& $EditorCmd $Project '-run=ESQLGenerateBindings' '-Profile=expedition' '-Output=Source/ESQLProbe/GeneratedExpedition.h' -unattended -nop4 -nullrhi
```

Choose a unique stem per header. Review the preview before using **Replace Generated** or `-ReplaceGenerated` to update a changed file. The generator refuses unrelated files and accepts its own header with either Git line ending. Include the generated header in your consuming module, add `ExtendedSQL` to its dependencies and rebuild with UnrealHeaderTool. Generated args and rows are reflected Blueprint types.

```cpp
#include "GeneratedExpedition.h"

int64 ReadMissions(FESQLSession& Session)
{
    FGeneratedExpedition_list_missions_Args Args;
    Args.Input_minimum = 25;
    return Args.Run(Session, [](FESQLResult Result, TArray<FGeneratedExpedition_list_missions_Row> Rows)
    {
        if (!Result.IsSuccess()) return;
        for (const auto& Row : Rows)
            UE_LOG(LogTemp, Display, TEXT("%s"), *Row.Field_title);
    });
}
```

`Profile()`, `Contract()` and `Id_<name>()` expose identifiers. `Bind()` creates a parameter map. Optional inputs use the contract default until you set `bUseDefault_<name>` to false. Nullable fields have `bNull_<name>`. A command's `Command()` creates a named step for batching. `Run()` returns a request ID and decodes results by stable ID. Passing the wrong profile immediately invokes the callback with `InvalidProfile` and returns zero. A decoding failure returns `SchemaMismatch` and no typed rows. Check the result before retrying a write because it may already have committed.

## Before packaging

Run **Validate SQL Usage** to validate the registered source profiles, loaded generated structs and Blueprint assets in the game and enabled project content plugins. **Check SQL Blueprint** inspects a single Blueprint. A cook with registered profiles automatically runs the usage checks after validating those sources. Review errors at the reported asset and node paths. Regenerate changed headers, rebuild and recheck.

Direct named async nodes are checked where the profile, contract and bindings are visible as literals. This covers the commands and preconditions that a transaction, atomic batch, frame transaction or replayable transaction lists with **Make Array** and **Make Struct**, and the query name in **Read SQL Pages** options. Level Blueprints are included. Only saved packages that use a SQL module are loaded, plus everything that is already in memory. A generated argument struct is reported when a parameter loses the contract default that the struct relies on. The scanner follows direct **Bind SQL Integer**, **Bind SQL Struct**, **Map SQL Rows to Struct Array** and standard array access into **Read SQL Field by ID** or **Map SQL Row to Struct**. For custom options use **Check SQL Struct** with your reflected struct and the same mapping settings used at runtime. Enable **Inputs** for parameters. The check uses the runtime field matcher and verifies storage compatibility. Runtime values still need to fit the destination type and any nested JSON shape.

Computed names, dynamic maps and hand-authored bundles may require runtime verification. Review the **Notes** output. The scanner cannot analyze arbitrary C++ strings or every indirect graph path.

The host test `UnrealExtendedSQL.Editor.ContractGeneration` compiles a transient Blueprint, runs a generated query and command, and checks stale contracts. Run the commandlet above against the staged sample host before building its editor target to exercise the generated C++ helper in the same test.
