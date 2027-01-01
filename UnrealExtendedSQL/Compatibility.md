# Diagnose catalog mismatches

The host and guest can compare a short list of public tables when a join fails with `catalog`. Keep the normal [join fingerprints](Networking.md#prepare-the-world), including the complete catalog and row numbering. Diagnostics never change admission, streaming, or the lobby tag.

1. On each side, run **Fingerprint SQL Tables** for a profile and an explicit list of public resident tables, or **Fingerprint SQL Catalog Image** for an absolute path to a trusted local catalog. The image uses the read-only profile's standard limits and resident table requirements. Compute once during loading and cache the result for that catalog version. Both helpers run synchronously.
2. Supply the manifest to **Set Catalog Diagnostics** before native channel binding, or assign `FESQLJoin::Diagnostics`. The latter takes precedence. Keep diagnostics empty to disable exchange.
3. Subscribe to **On Catalog Mismatch** on the guest channel. Native callers can read `FESQLGuest::CatalogReport`. If **Compared** is true, use **Missing On Guest**, **Extra On Guest** and **Changed** to display table names. If the report is unavailable or all lists are empty, show the normal catalog mismatch. The problem may be outside the selected tables.
4. For offline comparisons, call **Compare SQL Tables** on any two manifests. A missing or invalid manifest produces **Compared** false.

With Foundation 1.17, local game UI can also listen to `Extended.SQL.CatalogMismatch` using `FESQLCatalogMismatchMessage` from `ESQLCompatibility.h`. A rejected guest channel sends one notification with the comparison flag and missing, extra and changed table counts. If the manifest is unavailable the flag is false and the counts are zero. The detailed table lists remain on the owning channel.

```cpp
#include "ESQLChannel.h"

// After assembling Identity, before BindHost or BindGuest.
FString Error;
if (!UESQLCompatibility::FingerprintSQLCatalog(
    CatalogPath, {TEXT("rules"), TEXT("prices")}, Identity.Diagnostics, Error))
{
    UE_LOG(LogTemp, Warning, TEXT("Catalog diagnostics unavailable. %s"), *Error);
}
```

## Interpret a difference

**Fingerprint SQL Catalog Image** computes separate digests from the trusted local file. When both sides use it, **Compared Schema** is true. Each list names the affected public tables. A table may appear in several lists.

| Report field | What differs |
| --- | --- |
| Changed Definitions | The table's stored `CREATE TABLE` statement, including constraints, types, defaults and generated columns |
| Changed Indexes | Explicitly created indexes and their definitions |
| Changed Triggers | Trigger names or bodies |
| Changed Rows | Typed cell values or row multiplicities |

The comparison uses object names and SQL as stored by SQLite. Equivalent statements with different formatting can differ. Implicit indexes from constraints are covered by the table definition. No view definitions, physical row order or pack metadata are compared.

**Fingerprint SQL Tables** and the native `UESQLCompatibility::FingerprintImages` compute a digest of the table name, column order, primary-key order and all typed cells. Row digests are sorted and duplicate rows count. Every manifest contains that digest. If either side supplies only these digests, **Compared Schema** stays false and **Changed** reports the available row and layout differences. Otherwise **Changed** includes all detected differences.

The authenticated host sends public names and digests only on a catalog rejection. Ordered owner-only RPC fragments of up to 8,192 characters precede the normal rejection. Allow at most 64 distinct snake_case names of up to 64 characters each. The encoded payload is capped at 24,962 ASCII characters. Invalid manifests are skipped in full. Omit private or player-owned tables. Even a digest can reveal that a known data set is present.
