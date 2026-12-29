# Draft simulations, relationship checks and filtered pickers

The workbench and [ESQLDesign.h](Source/ExtendedSQLEditor/Public/ESQLDesign.h) belong to the Win64 editor module. For C++ call them from an editor module that depends on `ExtendedSQLEditor`. In Blueprints use an Editor Utility Blueprint. Keep simulation classes in editor-only content. The stored [FESQLRowRef](Source/ExtendedSQL/Public/ESQLRowRef.h) remains usable in a packaged game.

Open the project's catalog in **Extended Framework → SQL → SQL Workbench** first. Pass its source directory and initialized work directory to **Load SQL Draft**, **Run SQL Simulation** and **Validate SQL Relationships**. All three read a private snapshot of the current draft. They run synchronously and report failures to the caller. A snapshot stays unchanged until you load another one.

## Filter a property or function pin

```cpp
UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Parts",
    meta=(ESQLProfile="factory", ESQLTable="parts", ESQLLabel="title",
          ESQLFilterColumn="category", ESQLFilterValue="motor"))
FESQLRowRef Motor;

UFUNCTION(BlueprintCallable, Category="Parts")
void SetDrive(UPARAM(meta=(ESQLProfile="factory", ESQLTable="parts",
    ESQLFilterColumn="traits", ESQLFilterJsonPath="drive.enabled",
    ESQLFilterValue="true")) FESQLRowRef Drive);
```

The Details panel and Blueprint pins use the same metadata. **Get Filtered Rows** on a draft snapshot accepts the equivalent `FESQLRowFilter` from C++ and Blueprints. It returns the complete row references with profile, table and exact keys.

- An empty filter includes all keyed rows. A column alone requires a non-null value. Set **Value** to compare the field's exact, case-sensitive text. Numeric SQL columns use the workbench's decimal representation. **Match Empty String** allows an explicit empty comparison.
- For a JSON object column, use paths like `drive.enabled` or `ports[0].type`. Omit the value to require a non-null member. Missing columns, invalid JSON and missing members give no match.
- Existing references stay intact if a filter hides them. A picker limits authoring choices. Use database constraints or a relationship rule to enforce data integrity.

## Simulate draft changes

Select a table and choose **Tools → Run simulation…** in the window's own menu. The default `UESQLSimulation` draws one primary key per trial. Keep **Same chance for every row** for uniform selection, or choose an integer or real column with finite nonnegative weights and a positive total. Set a seed and 1 to 100,000 trials. Tick **Compare with the published data** to rerun the same seeds on the retained base from initialization or the last successful publication. Choose draft-only for a newly created table.

The workbench fetches both inputs under one lock. It reports draft count and percentage, baseline percentage and the change in percentage points for up to 100 results. The C++ and Blueprint **Run SQL Simulation** node returns every outcome, including outcomes unique to one input. Baseline values are zero when comparison is off.

For custom rules, create a Blueprint or native subclass of `UESQLSimulation` and select it in the class picker or pass it to **Run SQL Simulation**.

1. Override **Prepare** (`Prepare_Implementation` in C++). Read the desired tables with **Get Row Count**, **Get Cell** and **Get Filtered Rows**. Cache any derived inputs on this simulation instance. Each input gets its own instance. Return success, or return false with a reason.
2. Override **Trial** (`Trial_Implementation`). Construct a Random Stream from **Trial Seed**, run your project logic and return a string outcome such as a reward ID or a score band. The trial index starts at zero. Return false with a message to abort the full comparison.
3. Keep callbacks deterministic and free of side effects. The snapshot exposes reads only. The editor executes project callbacks directly, so they must avoid writes and gameplay side effects themselves.

## Validate relationships

Add a `relationships` array to `columns/parts.json`. This example follows child IDs embedded in JSON and checks a dependency graph.

```json
{
  "table": "parts",
  "columns": { "recipe": { "type": "json", "shape": "object" } },
  "relationships": [
    {
      "column": "recipe",
      "path": "inputs[*].part_id",
      "target": "parts",
      "graph": "assembly",
      "max_depth": 12,
      "max_children": 24,
      "roots": ["machine"]
    }
  ]
}
```

- Omit `path` for a plain SQL column. Dot segments address JSON object members and `[*]` expands each array element. `optional: true` allows SQL NULL, null JSON values and missing members. The validator reports a bad target with its source row and exact path, including the failing array index.
- Both tables need a single integer or text primary key. Matching is exact and preserves the distinction between numbers and strings. Use strings for large identifiers in JSON. Keep composite references in SQLite foreign keys.
- Omit `graph` for simple existence checks. Rules sharing a graph name across tables form one directed graph. Cycles fail with a path. Optional limits bound depth in edges and outgoing references per row, counting repeated links. Specify each limit once or use the same positive value across the group.
- Optional `roots` identify rows of the declaring table. When any roots are present all participating rows must be reachable from them. The Blueprint rule's roots are strings. Integer roots can be declared in metadata.

**Check draft relationships** runs persisted rules. **Validate SQL Relationships** also accepts temporary rules for a one-off check. The [authoring CLI](Tools/README.md) exposes the same check via `relationships` with an optional `rules` array in the request. Temporary rules include a `table` field to identify their source. Persistent checks run during source builds, validated draft edits and publication. Use a single paste or import for related edits that need to pass together.

