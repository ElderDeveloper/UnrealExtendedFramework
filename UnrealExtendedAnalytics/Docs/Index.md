# Local library and SQLite index

**Open session** and **Folder** produce an in-memory [preview](EventFormat.md). Review the project, fields, exclusions and time range before choosing **Add to library** on a closed recording. Acceptance includes every approved event in the preview, even when dashboard filters hide some rows. Analytics Studio leaves the selected files where they are. Repeating the same acceptance verifies the stored bytes and reuses that batch.

**Library** reads the project's sealed recordings and previously accepted copies. **Rebuild index** regenerates the disposable database from those sources. Both operations run on the editor worker. If SQLite is busy, retry after other editor maintenance finishes. If the database cannot be opened or written, direct preview remains available.

## File access

Studio asks Foundation's optional JSON file policy for permission on the game thread. **Folder** checks the normalized directory before listing it. Linked folders and the managed store are excluded. Each preview file and export destination then receives its own full-path check. Without an installed policy, Studio still enforces its path, link and size checks.

**Library** requests read and write access to the managed root, including for queries that can rebuild the cache or finish pending erasures. That decision covers the entire store. The worker does not call the policy for individual journals, database files or copies. Deny the root if the project cannot authorize the whole store. The [runtime recorder](Recording.md) uses its own recording permissions and fixed storage paths independently of the editor policy.

On POSIX, the editor restricts its private directories to the owner. If an existing `.studio` or `Erased` directory lacks owner read, write or traversal permission, the affected operation fails. Studio leaves those restrictions in place. After an authorized owner restores access, reopen **Library** to retry pending cleanup.

## Storage and ownership

All paths below are relative to the project's `Saved/UnrealExtendedAnalytics/`. Keep this root private, outside source control and save synchronization.

| Location | Owner and purpose |
|---|---|
| `<project>/Sessions/<capture>/manifest.json` | Runtime seal. The reader verifies the exact version, project, capture, file count and total record count. |
| `<project>/Sessions/<capture>/000001.jsonl` and following segments | Runtime rows. A valid seal determines the consecutive segment numbers. No filename in source data can redirect a read. Active captures, checkpoints and partial files are skipped. |
| `.studio/copies/<batch>/*.jsonl` | Canonical, explicitly accepted events. Each file belongs to one project, session and window. The directory tree is the durable list of accepted sources. |
| `.studio/index.sqlite` | Disposable editor cache. `index.next` is a private rebuild. `writer.sqlite` coordinates editor writers and contains no event history. |
| `.studio/deleted/*.gone` | Durable project/session exclusion records created by editor erasure. |
| `<project>/Erased/*.erased` | Runtime capture exclusions, including revocation and retention. |
| `.studio/captures/*.session` | Minimal capture-to-session ledger for identifying overlapping legacy imports when a runtime tombstone has no session ID. |
| `.studio/deletion.state` | Receipt of cache invalidation. It cannot authorize a source or bypass an exclusion. |

The library uses the same field policy as preview. Accepted events must round-trip through the reader exactly before any batch files are created. Unknown values, raw source lines, user IDs and external paths stay out of the database. Role aliases apply during legacy preview. Stored copies already use canonical names. Removing a custom event from the approved list can prevent an older library from loading. Check the policy and affected sources if validation fails.

The worker stages the entire approved batch in `.studio/pending` and renames it into the source list after the files have been written and synchronized. A crash before publication leaves staging files for the next operation to remove. Once a batch is published, cancelling a subsequent database rebuild can leave that authorized copy in the library. A refresh will discover it.

## Identity and interpretation

Every event key consists of project, session and signed 64-bit sequence. Source membership remains separate. For each key, the highest available authority wins in the following order.

1. Sealed local journal.
2. Accepted version 1 copy.
3. Accepted unversioned Foundation File copy.

Lower-priority occurrences count as superseded. The winning event supplies all fields. No information is merged from another copy. Exact repeats at the highest authority count as duplicates. If any equal-authority winners disagree, all occurrences at that rank are quarantined and counted as conflicts. Lower-priority data cannot fill the gap. Direct preview has no managed-source authority and can reject conflicts before acceptance.

The database includes project, source, membership, window, event, dimension and attempt tables. Each source checkpoint is the byte offset immediately after its last complete line. A sealed source with an incomplete row fails validation. The worker validates every source afresh, including on cache reads. It compares source membership, checkpoints, seal metadata and ordered payloads before publishing. A valid replacement with the same size and modification time is still detected. This conservative check trades extra read time for reliable invalidation.

Attempts require a level and attempt ID in one capture. Only a later terminal can resolve a start. Coverage from a managed seal is withheld when a capture ID is ambiguous, accepted extras extend that window or its selected row count differs from the recorded count. See [reporting](Reporting.md) for cohort and duration rules.

## Erasure and recovery

Erasing a selected library session affects **every managed window of that project and session**, including overlapping accepted copies. A session marker is recorded before file removal. The editor invalidates affected caches and SQLite sidecars, publishes capture tombstones and removes the matching sealed segments and copies. It leaves active writes alone. An affected active recording will be excluded and cleaned up after it seals. Stop or revoke active recording through the host to prevent further writes.

Runtime capture tombstones exclude the matching capture and suppress legacy copies for its known session. The ledger can recover ownership for previously indexed journals. An empty marker for a capture never seen by the editor cannot establish a legacy session identity. Use editor session erasure for such history. Other independently owned recordings, external exports, provider data and backups have separate deletion policies. File removal gives no physical overwrite guarantee.

The editor checks for tombstone changes during the worker operation and before publishing a snapshot. An interrupted cleanup repeats on the next library operation. A failed deletion must be retried after resolving the file or permission issue. Keep the exclusion records in place when rebuilding or restoring history. The library assumes an app-private, writable local filesystem. It rejects linked managed entries and never follows external references supplied in recordings. A hostile process modifying the local filesystem concurrently is outside this trust boundary.

## Bounds and verification

- A library operation admits up to **200,000 physical records, 128 MiB of source rows and 8,192 source segments**, including duplicates and superseded records. Directory enumeration is also bounded. An overflow withholds the entire result. Preview has smaller [limits](EventFormat.md).
- Queries read events in pages of 512 using the integer row ID. The final, bounded snapshot is held in memory. A worker checks cancellation between records and during paging. SQLite busy steps have four attempts with short, bounded waits.
- SQLite uses a real write lease and an explicit transaction for a fresh schema, rows, source memberships and checkpoints. Failure rolls back. A quick integrity check and a validated query precede publication. Statements and connections close before replacing a cache. A failure during replacement can leave no cache, which a later refresh can rebuild. Schema, mapping and metric versions start at 1 and are checked separately. A mismatch, missing row, duplicate row or non-integer rule version triggers a rebuild. The editor never rewrites the original recordings to migrate its cache.
- Run `python3 Scripts/validate.py` from the plugin directory on a Linux host with C++20 and SQLite 3. The [index tests](../Tests/IndexTests.cpp) exercise both source orders, partial overlap, conflicts, rejected private fields, same-size replacement, truncation, contention, cancellation, crash recovery, deletion and 100,000 events with a concurrent revoke. The host test adapter links the system SQLite library. The Unreal Editor build uses SQLiteCore. Verify its file permissions, locking, shutdown and replacement behavior in a real editor host before release.
