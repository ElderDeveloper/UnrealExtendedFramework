// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLStatement.h"
#include "ESQLSharedStorage.generated.h"

/** One stored copy of a shared world. Its file never changes after the upload. */
USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLSharedCopy
{
	GENERATED_BODY()

	/** Also names the stored file. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	FGuid Id;
	/** Counts up by one with every copy. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	int64 Sequence = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	int64 Epoch = 0;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	int64 Revision = 0;
	/** World release. A game with an older release cannot open the copy. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	int32 Version = 0;
	/** Size of the stored file. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	int32 Bytes = 0;
	/** For menus. This is the clock of the PC that saved. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	FDateTime SavedUtc = FDateTime(0);

	bool IsValid() const { return Id.IsValid(); }
};

/** What every member can read about a shared world. Names and join text come from other players. */
USTRUCT(BlueprintType)
struct EXTENDEDSQL_API FESQLSharedState
{
	GENERATED_BODY()

	/** Empty until the first copy has been stored. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	FString WorldId;
	/** Newest first. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	TArray<FESQLSharedCopy> Copies;
	/** Valid while a PC holds the right to host. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	FGuid Reservation;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	FString HostId;
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	FString HostName;
	/** What a friend needs to join the host, such as a lobby ID. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	FString Join;
	/** A host that stays silent for longer than this can be replaced. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	int32 LeaseSeconds = 0;
	/** The newest copy holds everything that the last host has played. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	bool bComplete = false;
	/** Highest request epoch that any host was given. */
	UPROPERTY(BlueprintReadOnly, Category="Extended SQL|Shared World")
	int64 Epoch = 0;

	bool IsHosted() const { return Reservation.IsValid(); }
	const FESQLSharedCopy* Newest() const { return Copies.IsEmpty() ? nullptr : &Copies[0]; }

	// The rest belongs to the hosting method.
	/** Different after every write. A host that is alive keeps changing it. */
	FGuid Stamp;
	/** File of an upload that has not finished. */
	FGuid Pending;
	/** Files that nobody needs any more. */
	TArray<FGuid> Discard;
};

/** What to do about a world that another PC hosts. */
UENUM(BlueprintType)
enum class EESQLSharedTakeOver : uint8
{
	/** Report the host, so that the player can join it. */
	Never,
	/** Wait until the host has been silent for its whole lease, as after a crash. */
	WhenSilent,
	/** The player knows that the host is gone. Whatever it has not stored yet is lost for the shared world. */
	Now
};

struct EXTENDEDSQL_API FESQLSharedClaim
{
	/** New for every attempt. */
	FGuid Reservation;
	/** Earlier reservations of this PC. They are replaced without waiting. */
	TArray<FGuid> Mine;
	FString HostId, HostName, Join;
	int32 LeaseSeconds = 180;
	EESQLSharedTakeOver TakeOver = EESQLSharedTakeOver::Never;
	/** This PC still has the world of this earlier reservation and goes on with it. Without bNewEpoch the epoch stays, because nothing
	 * that was accepted got lost. Fails with bLost if anybody else has hosted since. */
	FGuid Continues;
	/** Ask for a new request epoch in any case, as when going back to an older copy. */
	bool bNewEpoch = false;
};

struct EXTENDEDSQL_API FESQLSharedReply
{
	FESQLResult Result;
	/** Newest state that the call has seen, also when it failed. */
	FESQLSharedState State;
	/** InUse on a claim with WhenSilent: seconds until the silent host can be replaced. */
	double WaitSeconds = 0;
	/** The reservation no longer exists. Nothing of its holder is stored any more. */
	bool bLost = false;
};

/**
 * Decides which PC may host one shared world and which copy is the newest. FESQLStorageHosting is the included method. A project
 * server that hands out the right to host implements this interface instead.
 *
 * Game thread. Every call answers exactly once and may answer inline. Done can be empty. After a change of the signed-in player answer
 * AccessDenied.
 */
class EXTENDEDSQL_API IESQLSharedHosting
{
public:
	using FDone = TFunction<void(FESQLSharedReply)>;
	using FBytes = TFunction<void(EESQLStatus, TArray<uint8>)>;
	virtual ~IESQLSharedHosting() = default;

	/** Read the current state. A world without any state is a success with an empty one. */
	virtual void Look(FDone Done) = 0;
	/** Take the right to host. The state in the reply has the epoch that this host has to play in. It is higher than the one of the
	 * newest copy whenever a host may have accepted requests that no copy holds. */
	virtual void Reserve(const FESQLSharedClaim& Claim, FDone Done) = 0;
	/** Show that the host is alive and what others need to join it. */
	virtual void Renew(const FGuid& Reservation, const FString& Join, FDone Done) = 0;
	virtual void Fetch(const FESQLSharedCopy& Copy, int32 MaxBytes, FBytes Done) = 0;
	/** Store a new newest copy. Its sequence follows the newest one in the last state. All or nothing for other members. */
	virtual void Publish(const FGuid& Reservation, const FString& WorldId, const FESQLSharedCopy& Copy,
		TSharedRef<const TArray<uint8>> Bytes, FDone Done) = 0;
	/** Give the right to host back. Complete is true only if the newest copy holds everything that was played. */
	virtual void Release(const FGuid& Reservation, bool bComplete, FDone Done) = 0;
};

/**
 * Where the data of one shared world is kept. This is all that an online service has to supply: one small text that is replaced only if
 * nobody else has changed it, and a few files. Access for the members is the business of the service.
 *
 * Game thread. Every call answers exactly once, after a timeout of its own at the latest, and may answer inline.
 */
class EXTENDEDSQL_API IESQLSharedStorage
{
public:
	struct FRecord
	{
		FString Text;
		/** Names exactly this content. Opaque, such as a profile version, an update time or an ETag. */
		FString Version;
		/** Seconds since the last write by the clock of the service, or negative if it does not tell. */
		double AgeSeconds = -1;
	};
	using FRead = TFunction<void(EESQLStatus, FRecord)>;
	using FWritten = TFunction<void(EESQLStatus, FString Version)>;
	using FBytes = TFunction<void(EESQLStatus, TArray<uint8>)>;
	using FDone = TFunction<void(EESQLStatus)>;
	virtual ~IESQLSharedStorage() = default;

	/** NotFound before the first write. Version is then what WriteRecord needs to create the record. */
	virtual void ReadRecord(FRead Done) = 0;
	/** Replace the record if its version is still Expected. InUse: somebody else was faster and nothing was written.
	 * OutcomeUnknown: no answer, it may have been written. The text stays below 1,500 characters. */
	virtual void WriteRecord(const FString& Expected, const FString& Text, FWritten Done) = 0;
	virtual void ReadFile(const FString& Name, int32 MaxBytes, FBytes Done) = 0;
	/** Names are new for every file, use letters, digits and underscores and stay below 64 characters. */
	virtual void WriteFile(const FString& Name, TSharedRef<const TArray<uint8>> Bytes, FDone Done) = 0;
	/** A file that does not exist is a success. */
	virtual void DeleteFile(const FString& Name, FDone Done) = 0;
};

/** The included hosting method. One PC hosts at a time, the others join it or follow later. Needs nothing but storage. */
class EXTENDEDSQL_API FESQLStorageHosting final : public IESQLSharedHosting
{
public:
	using FClock = TFunction<double()>;
	/** Keeps between two and six copies. */
	explicit FESQLStorageHosting(TSharedRef<IESQLSharedStorage> Storage, int32 KeepCopies = 3, FClock Clock = {});
	virtual void Look(FDone Done) override;
	virtual void Reserve(const FESQLSharedClaim& Claim, FDone Done) override;
	virtual void Renew(const FGuid& Reservation, const FString& Join, FDone Done) override;
	virtual void Fetch(const FESQLSharedCopy& Copy, int32 MaxBytes, FBytes Done) override;
	virtual void Publish(const FGuid& Reservation, const FString& WorldId, const FESQLSharedCopy& Copy,
		TSharedRef<const TArray<uint8>> Bytes, FDone Done) override;
	virtual void Release(const FGuid& Reservation, bool bComplete, FDone Done) override;

private:
	TSharedRef<struct FESQLStorageHostingState> State;
};

/**
 * Shared storage in a folder, for trying shared worlds without any online service: several copies of the game on one PC, or PCs that
 * see the same network folder. Anyone with access to the folder can change the world. Not for a shipped game.
 */
class EXTENDEDSQL_API FESQLFolderStorage final : public IESQLSharedStorage
{
public:
	/** Absolute path. Created with the first write. */
	explicit FESQLFolderStorage(FString Folder);
	virtual void ReadRecord(FRead Done) override;
	virtual void WriteRecord(const FString& Expected, const FString& Text, FWritten Done) override;
	virtual void ReadFile(const FString& Name, int32 MaxBytes, FBytes Done) override;
	virtual void WriteFile(const FString& Name, TSharedRef<const TArray<uint8>> Bytes, FDone Done) override;
	virtual void DeleteFile(const FString& Name, FDone Done) override;

private:
	FString Folder;
};
