# Cook size reports

Export one JSON manifest for each build from the packaging pipeline. Run from `Scripts` with `python perf_sentinel_cook.py current.json --baseline previous.json`. Omitting the baseline produces a size inventory with no deltas. The command writes JSON to stdout and returns a nonzero status for invalid input.

```json
{
  "version": 1,
  "platform": "Win64",
  "packaging": "IoStore",
  "compression": "Oodle",
  "packages": [
    {"package": "/Game/UI/Shared", "bytes": 100, "compressed_bytes": 73, "chunks": [1, 3]},
    {"package": "/Game/Maps/Harbor", "bytes": 200, "chunks": [1]}
  ]
}
```

Use mounted package names without object suffixes or extensions. Use short identifiers for the three build settings and include variants that affect size. All three must match across builds. Supply nonnegative integer byte counts for a whole package and numeric chunk IDs. Unknown compressed size is absent or null. The importer accepts UTF-8 JSON up to 128 MiB.

Shared packages count once per listed chunk and once overall. Multiple rows for the same case-insensitive name merge their chunk lists. Conflicting sizes fail validation. Missing chunk membership contributes to the overall total only. In this example the total is 300 bytes, chunk 1 has 300 bytes and chunk 3 has 100. Total compressed size is unknown because the second package lacks that measurement.

The report compares uncompressed bytes to classify additions, removals, growth and reductions. An absent package contributes zero on that side of the comparison. An existing package with unknown compressed size makes the affected compressed totals and differences null. Container overhead and patch download sizes require separate measurements. Keep the detailed package inventory local.
