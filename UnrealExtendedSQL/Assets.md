# Load assets from query results

The [SQL asset resolver](Source/ExtendedSQL/Public/ESQLAssets.h) takes SQL text values and streams their Unreal objects on request. Queries return data without waiting for content. Choose a trusted column containing top-level object paths such as `/Game/Icons/T_Map.T_Map`. For a Blueprint class, supply its generated class path, e.g. `/Game/Units/BP_Scout.BP_Scout_C`. Native paths such as `/Script/Engine.Actor` also work.

Before packaging, register the profile directory in **Extended SQL Cooking** and run [Validate SQL Cook Profiles](Source/ExtendedSQLEditor/Public/ESQLCook.h) from an Editor Utility Blueprint. For paths created at runtime, include the packages in your own cook rules.

## Blueprint

1. Connect **Read Named Query** to **Preload SQL Asset Column**. Enter the output field's stable pin ID. For a single field, connect **Read SQL Field by ID** to **Load SQL Asset** instead.
2. Split **Options**. Set **Expected Class** to the required object type, for example Texture2D. For a class path, enable **Class Reference** and set **Expected Class** to the required base class. Set **Scope** to a name your caller owns, for example `InventoryPanel`.
3. Read **Assets** in input order on both completion pins. A single field uses element zero. Each entry exposes **Object**, **Asset Class** for a class request, the normalized **Path**, and its own **Result**. SQL NULL is a successful empty entry. A malformed, missing or incompatible field fails that entry and sends the batch to **On Failure** with the first error. Successful entries remain usable.
4. Use **Get ESQLAssetSubsystem** (the game instance subsystem) to call **Find Cached SQL Asset**. Call **Release SQL Asset Scope** when the panel closes. Release also cancels pending calls for that scope. Use **Cancel** on an individual async action to stop just its request.

## C++

Call on the game thread. Given a successful `FESQLResult` named `Query` and a `UGameInstance*` named `Game`, this starts one batch with duplicate paths loaded once.

```cpp
#include "ESQLAssets.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"

auto* Resolver = Game->GetSubsystem<UESQLAssetSubsystem>();
FESQLAssetOptions Options;
Options.Scope = TEXT("InventoryPanel");
Options.ExpectedClass = UTexture2D::StaticClass();
const int64 Ticket = Resolver->PreloadColumn(Query, TEXT("icon"), Options,
    [](const TArray<FESQLLoadedAsset>& Fields, const FEFResult& Result)
    {
        for (const auto& Field : Fields)
            if (auto* Texture = Cast<UTexture2D>(Field.Object.Get()))
            {
                // Bind this texture to the corresponding row.
            }
    });
```

Use a stable field ID for named queries and a column name for direct reads. The overload accepting `FESQLRecord` rows also supports the records produced by **Find Resident SQL Row**. Use `Request` with a single `FESQLValue` or `Preload` with a list of values.

Cached and empty requests can complete inline and return zero. An outstanding ticket can be cancelled with `Resolver->Cancel(Ticket)`. Each callback runs once. A weak owner capture prevents delivery to a destroyed widget. Call `Resolver->ReleaseScope(Options.Scope)` to drop the scope's references. Named scopes belong to one game instance and survive session closure and map travel. Other scopes can hold the same assets independently. With the default scope of None, retain the objects yourself in reflected properties before the callback returns.

With Foundation 1.9 or later a batch submits only distinct SQL cache misses to **SQL.Fields** on the game instance. A path already resident in Unreal still completes on a later turn if it missed the SQL cache. Each valid object is retained separately before the temporary Foundation lease is released. Partial errors, cancellation and eviction never keep a whole group pinned. Earlier Foundation releases use the shared preload helper.

## Retention and load priority

From the SQL Asset Subsystem, call **Configure SQL Asset Scope** with a named scope, entry capacity and idle time in seconds. Both limits default to zero, which disables the respective limit. The same scope can be reconfigured while active. In C++, call `Resolver->ConfigureScope(TEXT("inventory"), 64, 30.0)`.

- **Priority** passes through to the Foundation streamable loader on a miss. **Pin** protects successful paths from automatic eviction. **Set SQL Asset Pinned** changes that protection on an existing entry. A later ordinary request leaves an earlier pin intact.
- Capacity evicts the least recently used unpinned path first. Pinned entries count toward capacity and can exceed it. A successful lookup renews the idle time. Idle scopes expire unpinned objects on a quarter-second ticker and reject expired hits immediately.
- **Evict SQL Asset** drops one reference, even a pinned one. It leaves active loads alone, so a pending request can populate that path again. **Release SQL Asset Scope** cancels its requests and removes the settings too. Keep your own strong reference while displaying an asset.
- **Get SQL Asset Cache Stats** reports entries, pins, hits, misses and evictions since the scope was created. Each preload looks up each distinct path once. Explicit cache lookups also affect recency and counters.
