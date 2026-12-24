# Catalog packs

Use [FESQLPacks](Source/ExtendedSQL/Public/ESQLPacks.h) during a loading barrier. Supply a trusted base catalog, its world release plan, and one **typed** `FESQLPack` per enabled addition. The composer copies the base image privately. It writes a fresh standalone database only after the final consistency check. Keep the base and every in-use image immutable. Allocate a distinct absolute output path for each build.

```cpp
#include "ESQLPacks.h"

FESQLPack Winter;
Winter.Id = TEXT("winter");
Winter.Version = 3;
Winter.Order = 20;
Winter.Changes.Add(FESQLPackChange{
    TEXT("mission"), {FESQLValue::Text(TEXT("beacon"))}, EESQLPackEdit::Set,
    {{TEXT("reward"), FESQLValue::Integer(150)}}});

TArray<FESQLPack> Enabled = {Winter};
FESQLPackReport Report;
FESQLResult Result = FESQLPacks::Compose(BasePlan, Enabled, FreshCatalogPath, Report);
```

Check `Result.IsSuccess()` before inspecting the report. A successful build can still exclude an optional pack. Review `Excluded`, `Conflicts` and `Skipped` and block publication if a required addition failed. The conflict list contains both values and is for local author review. Keep it out of diagnostics sent to other players. On acceptance, set both the world's `FESQLWorldPlan::CatalogPath` and the session's `FESQLProfile::CatalogPath` to the fresh image. Existing sessions keep their original image. Use the base catalog's logical digest and `Report.Fingerprint` as the separate catalog and pack identities in the co-op handshake. A fingerprint identifies content, it does not authenticate a publisher.

## Compatibility and ordering

- IDs use lower-case snake case. Duplicate pack IDs fail the build. `Needs` specifies inclusive version ranges. At each step the lowest order and then lowest binary ID wins among ready packs. A missing, incompatible, cyclic or rejected prerequisite excludes its dependents. An invalid pack rolls back to the verified prefix, including the manifest and rename history.
- A row uses primary-key order. The first component is a text ID. `Add` requires the pack's own namespace, for example `winter:ice`, and every non-key column without a declared default. `Set` changes only named fields. `Remove` takes a key and no fields. Targeting a row already gone records a skipped edit. Neither keys nor generated columns are writable fields. All values use the runtime's bound parameters.
- Use simple ID foreign keys to reference definitions. The composer resolves base and earlier pack renames before validating each pack. Pack renames apply to a single text key and must remain in the owner's namespace. Supply the full old-to-new mapping on every upgrade. An empty new ID is an explicit removal governed by the world's reference policy. Increment the version whenever contents change. The world refuses a downgrade or a changed digest at an already played version.
- Foreign keys must resolve by the end of each pack. Include cross-pack prerequisites explicitly. The loader disables trigger and cascade effects on its private copy, so pack data must be complete without them. The catalog must fit `MaxImageMB`. The current limit is 256 packs, 100,000 changes and 100,000 renames per pack. Use the trusted project’s delivery and asset validation process. This API accepts structured data only. It does not ingest raw mod scripts, discover assets, deliver packs over the network or provide a mapped fallback for oversized images.

## Removing and restoring content

If a previously played pack is absent, `FESQLWorld::Prepare` or `FESQLSlot::Prepare` returns `PackMissing` before publishing a candidate. Show the player `MissingPacks` in the upgrade report. They can install the pack, cancel, or explicitly approve each missing ID in `FESQLWorldPlan::AllowMissingPacks` for this open. Keep the previous generation until that decision. Only a known missing namespace receives this exception. A normal unknown reference still fails the open.

During play without the pack, query through the current catalog to hide unavailable definitions. Keep the saved rows and use non-destructive seeds. `WaitingReferences` lists deferred IDs. Reopen with the pack installed and clear the per-open approvals. The world checks the stored version and digest and repairs any explicit pack renames before checking references again. For rollback to a prior pack version restore the matching pre-upgrade world and archived catalog together.

The [native fixture](Source/ExtendedSQL/Private/Tests/ESQLWorldTests.cpp) runs as `UnrealExtendedSQL.World.ContentPacks`. It tests shuffled discovery, dependency exclusions, field conflicts, compatibility, a failed foreign key, save and play without an installed pack, reinstall and a subsequent rename.
