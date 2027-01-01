// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSession.h"

#if ESQL_WITH_PLATFORM_SAVES

/** One signed-in user. All calls and completions run on the game thread and may complete inline.
 * A provider must reply exactly once, retain submitted bytes until done, and distinguish an absent
 * key from an unavailable store. Only confirmed corruption may be reported as Damaged. */
class EXTENDEDSQL_API IESQLSaveProvider
{
public:
	using FRead = TFunction<void(EESQLStatus, TArray<uint8>)>;
	using FWritten = TFunction<void(EESQLStatus)>;
	virtual ~IESQLSaveProvider() = default;
	virtual bool IsCurrent() const = 0;
	virtual void Read(const FString& Key, int32 MaxBytes, FRead Done) = 0;
	virtual void Write(const FString& Key, TSharedRef<TArray<uint8>> Bytes, FWritten Done) = 0;

	/** Capture a login generation in IsSignedIn. A later login by the same player must not match. */
	static TSharedPtr<IESQLSaveProvider> ForUser(int32 UserIndex, TFunction<bool()> IsSignedIn);
};

struct EXTENDEDSQL_API FESQLPlatformSlot
{
	/** Stable opaque player key, also required on platforms that share a local storage namespace. */
	FString UserKey;
	FString SlotId;
	FESQLWorldPlan Plan;
	/** Total limit on one uncompressed generation including SQL, optional paired data and header. */
	int32 MaxBytes = 16 * 1024 * 1024;
	bool bPaired = false;
	FESQLLimits Limits;
	TArray<FESQLResidentSpec> Resident;
	TArray<FString> Tracked;
	int64 MaxResidentBytes = 32 * 1024 * 1024;
};

struct EXTENDEDSQL_API FESQLPlatformResult
{
	FESQLResult Result;
	/** Confirmed on success. On OutcomeUnknown inspect the slot to reconcile this attempted ID. */
	FGuid Generation;
	int64 Sequence = 0;
	FString WorldId;
	int32 Version = 0;
	bool bDeleted = false;
	bool bHasPairedData = false;
	bool bDamagedCopy = false;
	/** Open only. Retain and tick the session. Validate paired data before applying it to the game. */
	TSharedPtr<FESQLSession> Session;
	TArray<uint8> PairedData;
	FESQLUpgradeReport Upgrade;
};

/** Game-thread handle for one logical slot. Keep the handle for subsequent saves.
 * Each operation checks the user and serializes access to both physical generations in this process. */
class EXTENDEDSQL_API FESQLPlatformSave
{
public:
	using FCompletion = TFunction<void(FESQLPlatformResult)>;
	FESQLPlatformSave(TSharedRef<IESQLSaveProvider> Provider, FESQLPlatformSlot Slot);
	/** An absent or deleted slot is created in memory only when explicitly requested. */
	void Open(bool bCreateIfMissing, FCompletion Done);
	/** Capture the session returned by Open. Supply a game object exactly when bPaired was set. */
	void Save(FCompletion Done, USaveGame* Game = nullptr);
	/** Read generation metadata for a known slot without opening a world. */
	void Inspect(FCompletion Done);
	/** Cover both copies with verified deletion markers. Requires the last observed generation. */
	void Delete(FGuid ExpectedGeneration, FCompletion Done);
	/** Collection may already have committed. A submitted write can still finish after cancellation. */
	void Cancel();

private:
	TSharedRef<struct FESQLPlatformState> State;
};

#endif
