# Proposed Analytics Studio ingestion API

**Design review only.** The shipped plugin has no uploader. No URL, credential, upload permission or outbox is created by this proposal. Offline playtests and imported sessions stay local.

## Transport decision

Keep the existing [Foundation HTTP sink](../../UnrealExtendedFoundation/Source/ExtendedFoundation/Private/Analytics/EFAnalyticsSinks.cpp) unchanged for games with their own endpoint. A future service should have a separate opt-in `ExtendedAnalyticsSync` module. It may reuse Foundation's HTTP request primitives. Give one uploader exclusive ownership of each destination. If another sink targets the same destination, disable the new route until the project resolves the overlap.

| Requirement | Foundation HTTP today | Proposed sync module |
|---|---|---|
| Payload | `SendEvents` serializes `FEFAnalyticsEvent::ToJson()` including `userId`. | Accept only newly approved, sanitized v1 events with a project, capture and canonical decimal sequence. |
| Permission | Foundation's consent and `DiscardPending` govern the shared stream. | Require a separate upload grant when the event is produced and again before each send. Losing either permission invalidates the pending partition. |
| Destination and account | `ResendPersisted` reads the configured pending folder and posts saved bodies to the current endpoint. | Bind a fresh bounded outbox to a single endpoint, tenant, project, account scope and grant generation. Retire it on change. Never select by filename alone. |
| Retry | `HandleResponse` retires the full batch on HTTP success. | Validate each acknowledgement and retain only retryable rows. A lost response is safe to replay by immutable event key. |
| Offline sources | The existing HTTP sink owns `Saved/ExtendedAnalytics/Pending`. | Never read that folder, the local journal, a Studio index, a preview, an export or an import for delivery. |

The existing sink cannot meet these requirements by a URL change. Keep the local recorder independent of sync availability. The server must treat uploaded metrics as untrusted observations and never issue currency, purchases or entitlements from them.

## Draft v1 request

Send `POST /v1/events/batches` over HTTPS to the configured origin. Require a revocable ingestion-only credential scoped to the same tenant and project. Do not send credentials in URLs, follow redirects or include raw identities. Use `Content-Type: application/json`, UTF-8 without a BOM and no content encoding.

| Limit | Rule |
|---|---|
| Entire request | At most 256 KiB including the envelope. Reject larger bodies before parsing. |
| Events | 1–100 records, each at most 8,192 encoded bytes. Each request has a single project and one upload partition. |
| Versions | `apiVersion` and `schemaVersion` must both be the integer 1. Each record must match the envelope schema and project. |
| Batch identity | Generate a nonzero random UUID for a new batch. Retry an identical body with its original ID. Assign a fresh ID if the subset or order changes. |
| Event identity | The key is `(projectId, sessionId, sequence)`. Normalize UUIDs to lowercase and keep the sequence as canonical decimal text in 1…9223372036854775807. Neither a batch ID nor a capture ID replaces this key. |
| Record validation | Require the [version 1 fields](EventFormat.md), UTC timestamp, approved names, field allowlist, types and limits. Reject unknown fields, legacy rows, duplicate JSON members and non-finite numbers. Never transmit the local manifest. |

```json
{
  "apiVersion": 1,
  "schemaVersion": 1,
  "batchId": "55555555-5555-4555-8555-555555555555",
  "projectId": "sample-game",
  "events": [
    {
      "schemaVersion": 1,
      "projectId": "sample-game",
      "sessionId": "22222222-2222-4222-8222-222222222222",
      "sequence": "4",
      "captureId": "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa",
      "timestamp": "2026-12-30T10:20:33.000Z",
      "build": "playtest-43",
      "platform": "Linux",
      "environment": "playtest",
      "name": "design_event",
      "attributes": {"category":"tutorial","action":"hint_opened","value":"1","unit":"count"}
    }
  ]
}
```

## Acknowledgements and retries

Return HTTP 200 only after storing the accepted records and their deduplication keys durably. The response is a UTF-8 JSON object of at most 64 KiB. Echo the API version, batch ID and project. Return exactly one result per zero-based input index. Each result echoes the complete event key. Reject the entire envelope before writing if a key is malformed, duplicated in the batch or outside the authorized project.

```json
{
  "apiVersion": 1,
  "batchId": "55555555-5555-4555-8555-555555555555",
  "projectId": "sample-game",
  "results": [
    {
      "index": 0,
      "key": {"projectId":"sample-game","sessionId":"22222222-2222-4222-8222-222222222222","sequence":"4"},
      "status": "accepted"
    }
  ]
}
```

| Per-record status | Meaning and client action |
|---|---|
| `accepted` | First durable write for this key. Retire the row. |
| `duplicate` | Identical approved payload already stored at this key. Retire the row without increasing counts. |
| `rejected` | Permanent. Require one reason from `key_conflict`, `unsupported_schema`, `record_too_large`, `bad_timestamp`, `unapproved_name`, `unapproved_field` or `invalid_value`. Quarantine the row under the same grant and never silently change or renumber it. |
| `retry` | Temporary. Require `busy` or `rate_limited` and an integer `retryAfterSeconds` from 1 through 3600. Retry just those rows with the original event keys. |

Validate the entire result set against the sent batch before retiring anything. A missing, extra, duplicated or mismatched result, invalid state or truncated body leaves all rows pending. Save retirements and retry decisions transactionally. A repeated event key with changed approved content returns `key_conflict` and preserves the original.

For whole-request errors return `apiVersion` and a short machine-readable `error` without echoing raw data. HTTP 400, 409, 413, 415 and 422 indicate invalid input, batch ID reuse with changed content, size, encoding and schema errors respectively. Quarantine permanent input failures. Split an oversized batch with new batch IDs while preserving every event key. Pause on 401 or 403 and require renewed authorization. For timeouts, lost responses, 408, 429 or 5xx, retain unacknowledged rows and retry with bounded exponential backoff and jitter, honoring any longer `Retry-After`. Recheck permission and partition identity before every attempt. Never move a pending row to another project, endpoint, account or grant.

Before a pilot, test replay after a lost response, revoke permission while a request is pending, and verify that account and endpoint changes isolate the outbox. Define retention, deletion, credential rotation, quotas and operational alerts. Keep stored local sessions ineligible for upload.
