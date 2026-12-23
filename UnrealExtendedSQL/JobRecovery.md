# Timed job retries and recovery

Use this option when a blocked job should eventually let the next item run. A delivery failure can be inspected and retried after reopening the save. Ordinary [timed queues](Flow.md#schedule-persistent-jobs) keep their original schema and default behavior.

## Configure a queue

1. Keep **SQL Job Schema** unchanged. Add **SQL Failed Job Schema** to the world schema in a new release for existing managed worlds. Declare both `world.sql_jobs` and `world.sql_failed_jobs` resident with a `queue_id` list. Keep the failure table private because it includes payloads and error messages.
2. Set the retry options on **Run SQL Job Queue**. A finite limit requires the companion table. Missing or incompatible resident layouts fail at activation.
3. Bind **On Event** and **On Failure**. The native equivalents are the queue's `OnJob` delegate and the `Stopped` event. Activate native queues after binding.

| Setting | Default | Behavior |
| --- | --- | --- |
| Max Retries | -1 | Unlimited. Zero archives the first failed completion. A positive value counts retries after the original attempt. |
| Retry Seconds | 2 | Delay before the first retry. Must be positive. |
| Retry Multiplier | 1 | Delay multiplier after each subsequent failure. One keeps a fixed delay. |
| Max Retry Seconds | 0 | Zero disables the cap. A positive limit must be at least Retry Seconds. |

For example, set Max Retries to 3, Retry Seconds to 2, Retry Multiplier to 2 and Max Retry Seconds to 5. A refusal schedules a retry after 2 seconds. Further failures schedule 4 and then 5 seconds. The fourth failure moves the job into `sql_failed_jobs`.

```cpp
#include "ESQLJobs.h"

// Append the two schema helpers once when building a new world's schema.
FString Schema = UESQLJobQueue::SQLJobSchema() + UESQLJobQueue::SQLFailedJobSchema();

FESQLQueueOptions Options;
Options.Queue = TEXT("production");
Options.CompleteCommand = TEXT("deliver");
Options.MaxRetries = 3;
Options.RetrySeconds = 2;
Options.RetryMultiplier = 2;
Options.MaxRetrySeconds = 5;
auto* Queue = UESQLJobQueue::RunQueue(GameInstance, ProfileId, Options);
Queue->OnJob.AddUObject(this, &ThisClass::HandleJob);
Queue->Activate();
```

The completion command must take two text parameters, `job_id` and `payload`. Refused and constraint responses and a busy database enter the retry policy. A full request queue or a suspend refuses the attempt before it starts, so the job stays due and goes out with a later update. A malformed command, a storage failure or an uncertain transaction outcome stops the queue. Fix the underlying problem and reopen the queue before proceeding. Cancellation failures reject the cancellation without consuming the delivery retry budget.

## Inspect and recover

Use **Get SQL Jobs** to check the active head's **Attempts** and **Retry Remaining Seconds**. Attempts count unsuccessful completions. Delays follow the queue's normal manual clock or active real time and honor pause. The saved attempt count determines the delay after a restart. The current delay starts over and offline time is excluded.

A failed project command rolls back. Archiving and removing the head then share one transaction. The **Failed** event arrives after that transaction commits and includes the original failure result. If archiving fails, the head remains in the queue and **On Failure** reports the storage error. Without room in the request queue the head stays due and repeats its last attempt.

**Get Failed SQL Jobs** lists this queue's failures oldest first with payload, original duration, elapsed time, attempts, UTC timestamp, failure kind, SQLite code and reason. Keep the returned **Failure Id** for any recovery action. It identifies one failure even if the same job ID later fails again.

- After fixing the cause, use **Retry Failed SQL Job** or `Queue->RetryFailedSQLJob(FailureId)`. The job returns to the tail with its original payload and elapsed time, and a fresh retry budget. Enable **Restart Clock** to run the full duration again. Wait for **Recovered** to confirm requeueing and **Completed** to confirm delivery.
- **Discard Failed SQL Job** or `Queue->DiscardFailedSQLJob(FailureId)` deletes the failed entry without invoking the project's completion or cancellation commands. Wait for **Discarded**.
- A false return means no operation started. A stale or foreign failure ID cannot select another entry. The queue rejects duplicate active job IDs and reserves a failed job's ID until recovery or discard. If a submitted recovery fails, **Rejected** reports the result and the archive remains intact.

See the [recovery test](Source/ExtendedSQL/Private/Tests/ESQLJobFailureTests.cpp) for manual clock advances, a snapshot round trip and explicit retry and discard.
