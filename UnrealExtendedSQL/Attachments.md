# On-demand SQL attachments

Use the optional [SQL attachment component](Source/ExtendedSQLNet/Public/ESQLAttachmentComponent.h) for player images, designs or other opaque binary data. The host stores the current version of each key. An authenticated player can request the full value when needed.

The same component supports [guest checkpoints](GuestCheckpoints.md) with a separate policy. Checkpoints work without the attachment store tables.

## Set up the authority

1. Add the DDL from **Attachment Schema** or `FESQLAttachmentStore::Schema()` to your world schema before creating the world. For an existing managed world, include the two tables in a new release. A [durable profile](Bundles.md) can include them in `world.sql`.
2. If players need to see updates, add only `sql_attachment_index` to the resident set and define a [projection policy](Policies.md) for the permitted keys and columns. Publish `attachment_key`, `revision` and optionally `byte_count`. Keep the payload table `sql_attachment_data` and stamp private. Avoid tracking payload rows in the change history.
3. Add a replicated **ESQL Attachment Component** to your owning PlayerController class. Choose the authority's open profile ID in its defaults. Native owners can instead call `SetAttachmentSession(Session.ToSharedRef())` and continue pumping that session. Both sides need the same replicated component.
4. Override **Authorize Attachment** on the server or set the native component's `NativePolicy`. The default denies every request. Verify the authenticated controller, key, operation and project limits independently of the metadata policy. Downloads first ask permission with size zero and the requested revision. The server checks again before sending each part, including cache confirmations. Uploads check before requesting bytes and before submitting the write. Use **Validate Attachment Upload** to inspect the assembled payload before storage. This optional check accepts any format by default.

For credentials scoped to one database, set `NativeSessionPolicy` on the host. It receives the actual serving session along with the controller, key, direction, revision and size. Compare the session to the grant's originating session on every call. A denial ends the transfer even when `NativePolicy` or a Blueprint override would approve it. A successful session policy supplies authorization by itself on the default component. Any existing custom authorization must also agree. Checkpoints use their own policy.

## Request data

Bind **On Attachment Progress** and **On Attachment Finished** before starting. Native code can use `OnAttachmentFinishedNative.AddLambda` or `AddUObject`. A nonzero request ID identifies progress and the terminal result. A zero return means local refusal and has no callback. Local calls, denials and queue refusals may complete immediately.

- **Download Attachment** takes a key and revision. Zero requests the current version. A positive revision must match exactly. Success returns the bytes and revision. A second request for the last download sends its stamp to the authority, which checks it in the same SQL query. The `From Cache` flag means no payload crossed the network. Clear the one-entry cache when switching users.
- **Upload Attachment** sends bytes with a base revision. Zero creates a key. A positive value updates the matching version. A competing edit returns `Conflict`. Refresh the latest value before retrying. A timeout or disconnect after submission can leave the write committed. Reconcile against the host before retrying.
- Watch the metadata separately. A write result confirms the host transaction. The projected revision can reach other clients later. Already delivered bytes cannot be revoked.

The store also exposes `AppendPut` to add both writes to a native SQL command and `Fetch` to build a parameterized read. Every successful write increments the revision and creates a fresh stamp. Use stable case-sensitive keys of 1–128 characters. Avoid reusing a retired key for a different object.

## Limits

Each component supports one operation at a time. After a timeout the host takes back work that the writer has not started, and admits the next operation once the writer has let go of the last one. It pulls 8 KiB reliable parts, at most one per tick, with a 20-second idle timeout. The host admits up to eight starts per one-second window per component and bounds replies to excessive starts. The default payload cap is 512 KiB. Supply already encoded bytes for large media. For larger payloads up to 8 MiB, increase the component setting on both sides and the SQL session's `MaxValueBytes` and `MaxResultBytes` with room for row overhead. Bound storage quotas and decode costs in the project's server policy.

The [automation test](Source/ExtendedSQLNet/Private/Tests/ESQLAttachmentTests.cpp) exercises the standalone controller RPC path and a real SQL session. The [loopback probe](Tests/NetworkProbe.py) starts two remote clients. After map travel, Ada uploads a 16,421-byte payload and verifies the download and its cached re-read. Bo must receive a denial for the same key. Test your project's own authentication, rate limits and connection loss before release.
