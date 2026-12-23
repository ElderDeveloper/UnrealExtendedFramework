# Map query records to structs

Use **Map SQL Rows to Struct Array** on the success pin of **Read Named Query**. Connect the output to a typed array variable to select a Blueprint user-defined struct or a reflected C++ struct. Use **Map SQL Row to Struct** for a single record, including **Find Resident SQL Row**. Branch on the returned bool and show the error for failed conversions. The array error includes the zero-based row number.

To write, connect a struct to **Bind SQL Struct**. Pass **Inputs** to a named query, command or **Make ESQL Named Command** after success. The mapper only converts values. The registered contract still checks parameters, permissions and types.

## Names and defaults

- With **Fields** empty, `DisplayName` matches `display_name`, `bIsReady` matches `is_ready`, and an authored Blueprint member such as `Unit Price` matches `unit_price`. Exact authored names work too. Stable IDs take precedence over column aliases. Reverse bindings use snake_case.
- With **Fields** populated, only the listed properties participate. Keys are authored property names. Values are exact stable IDs for reading or parameter names without a leading colon for binding. If the record has no stable IDs, the mapper uses column names. Set separate read and write options when those names differ.
- Extra columns are ignored. Missing properties in automatic mode fail unless **Allow Missing** is on. Ambiguities, invalid explicit mappings and incompatible values fail. Native output remains unchanged on failure.
- Each read starts with fresh struct defaults. **Null Uses Default** preserves them on SQL NULL. An `FESQLValue` property retains the exact top-level SQL cell, including NULL. A NULL soft reference clears the path.

## Native example

For native authoring, annotate individual properties with `UPROPERTY(meta=(ESQLField="quote_id"))`. In an editor utility, connect the struct to **Capture SQL Mapping Metadata** or call `UESQLMapping::FromMetadata(FQuote::StaticStruct(), Options, Error)`. Save the returned options on a data asset included in the cook. Runtime mapping uses the serialized **Overrides** and **Nested Overrides** and automatically matches unannotated properties. You can also author these options directly in Blueprint. A non-empty **Fields** projection takes precedence over **Overrides** at the top level.

Include `ESQLMapping.h`. Given a reflected `FQuote` with `UPROPERTY` members `FString Symbol` and `int64 UnitPrice`, use the following in a successful read callback.

```cpp
auto Rows = UESQLRead::TakeRecords(Answer);
TArray<FQuote> Quotes;
FString Error;
if (!UESQLMapping::ReadMany(Rows, Quotes, Error) || Quotes.IsEmpty()) return;

FESQLMappingOptions Write;
Write.Fields.Add(TEXT("Symbol"), TEXT("symbol"));
Write.Fields.Add(TEXT("UnitPrice"), TEXT("amount"));
FESQLNamedCommand Command;
Command.Command = TEXT("set_price");
if (!UESQLMapping::Bind(Quotes[0], Command.Inputs, Error, Write)) return;
Session->WriteBatch({Command}, [](FESQLResult Result) { /* handle completion */ });
```

Use `UESQLMapping::Read(Row, Quote, Error, Options)` for one row. Reflection callers can pass a matching `UScriptStruct` and initialized storage to `ReadRecord` or `BindRecord`.

## Collections and nested fields

Use **Nested Overrides** for JSON member names. The key is a dotted path of authored property names. Follow structs, array or set elements and map values without adding an index or map key. The value is the exact JSON name for the final property. For a map named `Entries` containing structs with `int64 Quantity` and an array named `Details`, use `Options.NestedOverrides.Add(TEXT("Entries.Quantity"), TEXT("amount"))`. In Blueprint add the same key and value to the **Nested Overrides** pin. This maps the following SQL text to a single entry keyed by `ore`.

```json
[["ore",{"amount":"9223372036854775807","details":[]}]]
```

Map keys use automatic names. On write the mapper sorts map pairs by serialized key and set elements by serialized value. Arrays retain their order. Duplicate keys or set members after conversion fail the read, including case variants of the same `FName`. Invalid nested paths fail even on an empty collection.

Nested signed integers outside the exact JSON range of ±9,007,199,254,740,991 use decimal strings. An authored JSON number beyond that range was already rounded when it was parsed, so an `FESQLValue` member refuses it. A nested `FESQLValue` distinguishes these integers from ordinary text with a wrapper such as `{"$sql":"integer","value":"9223372036854775807"}`. It also wraps reals as `real` with 17 significant digits and blobs as `blob` with base64 data.

## Storage rules

| Property | SQL storage |
| --- | --- |
| Integer or bool | In-range integer. `uint64` accepts no negative number. A bool accepts only 0 or 1. |
| Float or double | Finite real, or an integer that the property can hold exactly. Writes a real. |
| Enum | Authored name or defined integer. Writes the authored name. |
| FString, FName, FText | Text. FText uses the [SQL text helpers](Gameplay.md). |
| Gameplay tag | Registered tag name. |
| Soft object or class reference, soft path | Valid top-level path or NULL. Use [asset loading](Assets.md) to resolve it later. |
| Byte array | Blob. |
| Nested reflected struct or array | Foundation JSON object or array with the same automatic field rules. A gameplay tag container rebuilds its parent tags. |
| Map | JSON array of two-element arrays, one per key and value. |
| Set | JSON array of distinct elements. |

Skip transient, deprecated and editor-only properties. Hard object references and fixed C++ arrays require a separate conversion. Only select writable data fields. Keep hard object references out of the selected projection.
