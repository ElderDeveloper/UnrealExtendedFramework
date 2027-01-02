# Share a world between friends

A shared world belongs to several players. One of them hosts it at a time and the others join that PC. When the host leaves, the world goes to online storage and any other member can go on with it, even if the first host is asleep.

Extended SQL does this without knowing the online service. It decides who may host, stores and loads the copies, updates older copies to the current release and keeps the requests of guests answered once from one host to the next. Two small C++ interfaces connect it to the outside. Both can be replaced later without touching worlds, gameplay or saves:

| Interface | Question | Included |
|---|---|---|
| [`IESQLSharedStorage`](Source/ExtendedSQL/Public/ESQLSharedStorage.h) | Where is the data kept? | `FESQLFolderStorage`, a folder for trying it out |
| [`IESQLSharedHosting`](Source/ExtendedSQL/Public/ESQLSharedStorage.h) | Who may host, and which copy is the newest? | `FESQLStorageHosting`, which needs nothing but storage |

No online service is included. Hosting needs native file storage, so it works on Win64. The feature is experimental. Test it with your service and your players before you ship it.

## What the players get

| Situation | Result |
|---|---|
| The host leaves | Everything is stored. The next host goes on at the same point. |
| The host's game crashes | The same PC goes on with its own file and loses nothing, if nobody else has hosted since. |
| A friend does not want to wait | It can replace a host that stays silent for the whole lease, three minutes by default, or at once if the player says so. It starts from the last stored copy, which is usually at most five minutes old. |
| The crashed host comes back later | It gets the friend's world. Its own progress is kept on its PC as a leftover, which can be opened instead or deleted. |
| The host loses its connection | Play goes on. The world is stored when the connection is back, unless somebody else has taken over. |
| Two players open it at the same moment | One of them hosts. The other one gets the name of the host and what it needs to join. |
| A friend has an older version of the game | It cannot open a world that a newer version has stored, and leaves it unchanged. |

Two PCs can never both store their own version of the world. A replaced host cannot store anything any more and gets `Lost`.

## Try it without a service

Any PC or PIE instance that sees the same folder is a member. Anyone with access to the folder can change the world, so do not ship this.

1. Prepare a durable [SQL profile](Bundles.md) such as `farm`. Nothing has to change in it.
2. Get the **ESQL Shared World Subsystem** and call **Use SQL Shared World Folder** once.
3. Bind **On Shared World Changed**. Fill an **ESQL Shared World Setup** with the profile, a shared ID that is the same for every member, the account ID and name of the local player and what the others need to join. Call **Open SQL Shared World**.
4. On **Opened**, start the map and let the others join. The world is the session of the profile, so every other node works as usual. On **Open Failed** with **Hosted By Other**, join the host with **State → Join**. If that host is gone, set **Take Over** to **When Silent** or **Now** and open the world again.
5. Call **Set SQL Shared World Join** once the lobby or the address exists. The text can have 128 characters.
6. Call **Leave SQL Shared World** to stop and wait for **Left**, also before the game quits. It closes the profile.

**Offline** tells the host that the storage does not answer. Once the lease is over, a friend can replace it. **Lost** means that somebody has: end the session and join the new host. A failed save or leave is repeated by itself.

Use **Look At SQL Shared World** for a menu. The answer comes with **On Shared World Seen**.

## Open one from C++

```cpp
#include "ESQLSharedWorldSubsystem.h"

auto* Shared = GameInstance->GetSubsystem<UESQLSharedWorldSubsystem>();
Shared->SetStorage([](const FString& SharedId) -> TSharedPtr<IESQLSharedStorage>
{
    return MakeShared<FMyStorage>(SharedId);
});
Shared->OnSharedWorldChangedNative.AddUObject(this, &UMyGameInstance::SharedWorldChanged);

FESQLSharedWorldSetup Setup;
Setup.ProfileId = TEXT("farm");
Setup.SharedId = FarmId;
Setup.PlayerId = AccountId;
Setup.PlayerName = DisplayName;
const FESQLResult Started = Shared->Open(Setup);
```

`Open` takes the same check as [`UESQLSubsystem::OpenCheckedBundle`](Bundles.md). For [SQL Gameplay](../UnrealExtendedSQLGameplay/README.md) set `Setup.Releases` to `ESG::Releases()` and pass `&ESG::CheckCatalog`.

Without staged profiles or a game instance use [`FESQLSharedWorld`](Source/ExtendedSQL/Public/ESQLSharedWorld.h). It takes a release plan, a private folder and the hosting method, and returns the session that the caller updates.

## Connect an online service

A service has to keep one short text and a few files per world, and let only the members reach them. Implement `IESQLSharedStorage` for it:

| Function | Contract |
|---|---|
| `ReadRecord` | The text with a version that names exactly this content. `NotFound` before the first write. Add the age if the service tells it, so that nobody has to watch a silent host for the whole lease. |
| `WriteRecord` | Replace the text only if its version is still the expected one. Answer `InUse` if it is not. Answer `OutcomeUnknown` if the write may have arrived. The text stays below 1,500 characters. |
| `ReadFile`, `WriteFile`, `DeleteFile` | Files with new names for every copy, never changed after the upload. Deleting a file that is gone is a success. |

Call every callback exactly once on the game thread, after a timeout of your own at the latest. It may come before the function returns. After the player has signed out answer `AccessDenied`, and call `SetStorage` again for the next one.

The conditional write is what keeps two hosts apart. A service that only offers "last write wins" is not enough. In PlayFab this is an object of a group with an expected profile version, in Firestore a transaction. Check how many files the service keeps per group. While a copy is uploaded, a world has one file more than the copies that it keeps. It deletes the oldest ones itself.

A missing or late answer never damages a world. The same change is tried again, and a copy counts only once the record names it.

```cpp
class FMyStorage final : public IESQLSharedStorage
{
public:
    explicit FMyStorage(FString InSharedId) : SharedId(MoveTemp(InSharedId)) {}

    virtual void ReadRecord(FRead Done) override
    {
        MyService::ReadText(SharedId, [Done](EMyAnswer Answer, FString Text, FString Version)
        {
            if (Answer == EMyAnswer::Missing) return Done(EESQLStatus::NotFound, {});
            if (Answer != EMyAnswer::Ok) return Done(EESQLStatus::TimedOut, {});
            Done(EESQLStatus::Completed, {MoveTemp(Text), MoveTemp(Version)});
        });
    }

    virtual void WriteRecord(const FString& Expected, const FString& Text, FWritten Done) override
    {
        MyService::ReplaceText(SharedId, Expected, Text, [Done](EMyAnswer Answer, FString Version)
        {
            Done(Answer == EMyAnswer::Ok ? EESQLStatus::Completed : Answer == EMyAnswer::Changed ? EESQLStatus::InUse :
                Answer == EMyAnswer::Silence ? EESQLStatus::OutcomeUnknown : EESQLStatus::StorageFailed, MoveTemp(Version));
        });
    }

    // ReadFile, WriteFile and DeleteFile in the same way.
private:
    FString SharedId;
};
```

Run your adapter through the same steps as [the included test](Source/ExtendedSQL/Private/Tests/ESQLSharedStorageTests.cpp).

## Choose who hosts in another way

`FESQLStorageHosting` keeps the reservation of the host in the record. To let a project server decide instead, implement `IESQLSharedHosting` and pass it with `SetHosting`. Each reservation is a new ID. Storing, renewing and releasing name it, and a reservation that somebody else has replaced answers with `bLost`.

The method also hands out the [request epoch](Ledger.md). Raise it whenever the last host may have accepted requests that no copy holds. Otherwise a guest could repeat a request and get the answer of a different one. A host that comes back to its own file keeps the epoch.

## Rules for the game

- **Leave before quitting.** Wait for `Left`. Without it the others wait for the lease and go on from the last automatic copy. A loop that waits for it at exit has to call `Tick` of the [`FESQLSharedWorld`](Source/ExtendedSQL/Public/ESQLSharedWorld.h), which `FindSharedWorld` returns.
- **Raise the world release** when a catalog update removes or renames something that worlds refer to. Otherwise a friend with the old catalog could open and store the newer world. See [release discipline](Worlds.md#release-discipline).
- **Count played time.** Clocks of two PCs differ. Advance growth, prices and timers by the time that the world was played, not by the clock of the host.
- **Share only with friends.** The host has the whole world on its PC and can change it. Keep purchases, ranks and anything of value on a server.
- **Check the paired object.** It was written by another player. Validate its contents before you use them.
- **Keep `Saved/ExtendedSQL` out of cloud backups.** After a crash the game goes on with its own file, so nothing may have put an older one in its place.
- Guests have to leave the session of the host before they can host themselves.

## Game objects beside SQL

Set **Paired Save Game** to store an object of your own with every copy. Keep it up to date while the world is played. A shared world is stored either always or never with one.

An object only fits the state that it was saved with. After a crash such a world therefore goes back to the last complete save, which is about **Save Seconds** old at most, also on the PC that hosted it. A world without an object keeps every committed change. Load the object with **Load SQL Shared World Object** after **Opened**. If a game update or a newcomer has changed the world on the way in, **Updated** is true and the object is from before that.

Closing the profile without **Leave** also ends hosting. What happened after the last save is then not stored, and **Left** says so in its message. Worlds without an object store everything in both cases.

## Share a world that was played alone

Close the world. Set **Source Path** to the path from **Get SQL Durable Profile Path** and open the shared world once. That world stays as it is. The shared world is a new one that starts from its content. For a world with a game object use the folder of its [save slot](Slots.md) instead.

**Leftovers** lists worlds on this PC with progress that never reached the shared one. Use one of them as **Source Path** to go on from there, or delete it with **Remove SQL Shared World Leftover**. **Copy** goes back to an older stored copy. Both start a new request epoch.

## Cost and limits

- A copy is a compressed world file. It is stored when the host leaves, every five minutes while something has changed, and on request. Three copies are kept by default, two to six are possible.
- The record is written about once a minute while somebody hosts.
- One copy can hold 64 MiB before compression, including the game object. **Max MB** raises this up to 256. The image budget of the profile, `budgets.image_mb`, limits the world as well.
- Saving copies the world between two groups of commands. Checking, packing and the upload run beside the game. Loading and updating a world run on a worker as well.
- The world has one host. Guests see it through [SQLNet](Networking.md) or your own replication. There is no migration of a running session to another host.
- Platforms without native files cannot host. They can still read the state, for example to join a host through your own replication.

## Verification

`UnrealExtendedSQL.Portable.SharedStorage` covers the record, the hosting method and the stored files with a service that loses answers. `UnrealExtendedSQL.Persistence.SharedWorld` hands a world between several PCs in one process, including crashes, take-overs, updates and paired objects.
