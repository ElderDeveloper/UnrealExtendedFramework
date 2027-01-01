// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPlatformSave.h"

#if ESQL_WITH_PLATFORM_SAVES

#include "Async/Async.h"
#include "HAL/PlatformMisc.h"
#include "PlatformFeatures.h"
#include "SaveGameSystem.h"

namespace ESQL::PlatformIO
{
	static bool ValidKey(const FString& Key)
	{
		if (Key.IsEmpty() || Key.Len() > 64) return false;
		for (const TCHAR C : Key)
			if ((C < 'a' || C > 'z') && (C < 'A' || C > 'Z') && (C < '0' || C > '9') && C != '_') return false;
		return true;
	}

	// ISaveGameSystem specifies game-thread completions. Keep project code on that
	// thread even when a platform extension completes on its own worker.
	template<class F>
	static void OnGameThread(F&& Task)
	{
		if (IsInGameThread()) Task();
		else AsyncTask(ENamedThreads::GameThread, MoveTemp(Task));
	}

	// Copies of a platform callback share one completion. Consume it before
	// invoking any external code, including the signed-in predicate.
	template<class F>
	static F Take(F& Pending)
	{
		F Callback = MoveTemp(Pending);
		Pending = F();
		return Callback;
	}

	class FProvider final : public IESQLSaveProvider, public TSharedFromThis<FProvider>
	{
	public:
		FProvider(ISaveGameSystem* InSystem, int32 InIndex, FPlatformUserId InUser, TFunction<bool()> InSignedIn)
			: System(InSystem), Index(InIndex), User(InUser), SignedIn(MoveTemp(InSignedIn)) {}

		bool IsCurrent() const override
		{
			return IsInGameThread() && SignedIn() && FPlatformMisc::GetPlatformUserForUserIndex(Index) == User &&
				IPlatformFeaturesModule::Get().GetSaveGameSystem() == System;
		}

		void Read(const FString& Key, int32 MaxBytes, FRead Done) override
		{
			check(IsInGameThread());
			if (!Done) return;
			if (!ValidKey(Key) || MaxBytes <= 0) return Done(EESQLStatus::InvalidArgument, {});
			if (!IsCurrent()) return Done(EESQLStatus::AccessDenied, {});

			// LoadGameAsync only returns a bool. Query existence first so a failed
			// load can never authorize creation over an inaccessible save.
			System->DoesSaveGameExistAsync(*Key, User,
				[Self = AsShared(), Key, MaxBytes, Pending = MakeShared<FRead>(MoveTemp(Done))]
				(const FString& Name, FPlatformUserId Owner, ISaveGameSystem::ESaveExistsResult Result)
			{
				OnGameThread([Self, Key, MaxBytes, Pending, Name, Owner, Result]()
				{
					auto Reply = Take(*Pending);
					if (!Reply) return;
					if (!Self->Matches(Key, Name, Owner)) return Reply(EESQLStatus::AccessDenied, {});
					using EExists = ISaveGameSystem::ESaveExistsResult;
					switch (Result)
					{
					case EExists::DoesNotExist: return Reply(EESQLStatus::NotFound, {});
					case EExists::Corrupt: return Reply(EESQLStatus::Damaged, {});
					case EExists::OK: return Self->Load(Key, MaxBytes, MoveTemp(Reply));
					default: return Reply(EESQLStatus::StorageFailed, {});
					}
				});
			});
		}

		void Write(const FString& Key, TSharedRef<TArray<uint8>> Bytes, FWritten Done) override
		{
			check(IsInGameThread());
			if (!Done) return;
			if (!ValidKey(Key) || Bytes->IsEmpty()) return Done(EESQLStatus::InvalidArgument);
			if (!IsCurrent()) return Done(EESQLStatus::AccessDenied);
			// Keep the exact submitted buffer alive until the platform answers.
			struct FWrite
			{
				TSharedRef<TArray<uint8>> Data;
				FWritten Callback;
			};
			const auto Pending = MakeShared<FWrite>(FWrite{MoveTemp(Bytes), MoveTemp(Done)});
			System->SaveGameAsync(false, *Key, User, Pending->Data,
				[Self = AsShared(), Key, Pending]
				(const FString& Name, FPlatformUserId Owner, bool bWritten)
			{
				OnGameThread([Self, Key, Pending, Name, Owner, bWritten]()
				{
					auto Reply = Take(Pending->Callback);
					if (!Reply) return;
					// After submission even a failed completion may have changed storage.
					Reply(bWritten && Self->Matches(Key, Name, Owner) ? EESQLStatus::Completed : EESQLStatus::OutcomeUnknown);
				});
			});
		}

	private:
		ISaveGameSystem* const System;
		const int32 Index;
		const FPlatformUserId User;
		const TFunction<bool()> SignedIn;

		bool Matches(const FString& Key, const FString& Name, FPlatformUserId Owner) const
		{
			return Owner == User && Name.Equals(Key, ESearchCase::CaseSensitive) && IsCurrent();
		}

		void Load(const FString& Key, int32 MaxBytes, FRead Done)
		{
			System->LoadGameAsync(false, *Key, User,
				[Self = AsShared(), Key, MaxBytes, Pending = MakeShared<FRead>(MoveTemp(Done))]
				(const FString& Name, FPlatformUserId Owner, bool bLoaded, const TArray<uint8>& Data)
			{
				// The platform owns Data. Bound the first plugin allocation before
				// retaining any bytes past this callback.
				const bool bOver = Data.Num() > MaxBytes;
				TArray<uint8> Copy;
				if (bLoaded && !bOver && Owner == Self->User && Name.Equals(Key, ESearchCase::CaseSensitive)) Copy = Data;
				OnGameThread([Self, Key, Pending, Name, Owner, bLoaded, bOver, Copy = MoveTemp(Copy)]() mutable
				{
					auto Reply = Take(*Pending);
					if (!Reply) return;
					if (!Self->Matches(Key, Name, Owner)) return Reply(EESQLStatus::AccessDenied, {});
					if (!bLoaded) return Reply(EESQLStatus::StorageFailed, {});
					if (bOver) return Reply(EESQLStatus::TooLarge, {});
					Reply(EESQLStatus::Completed, MoveTemp(Copy));
				});
			});
		}
	};
}

TSharedPtr<IESQLSaveProvider> IESQLSaveProvider::ForUser(int32 UserIndex, TFunction<bool()> IsSignedIn)
{
	if (!IsInGameThread() || UserIndex < 0 || !IsSignedIn || !IsSignedIn()) return nullptr;
	ISaveGameSystem* System = IPlatformFeaturesModule::Get().GetSaveGameSystem();
	if (!System || (UserIndex != 0 && !System->DoesSaveSystemSupportMultipleUsers())) return nullptr;
	const FPlatformUserId User = FPlatformMisc::GetPlatformUserForUserIndex(UserIndex);
	if (!User.IsValid()) return nullptr;
	return MakeShared<ESQL::PlatformIO::FProvider>(System, UserIndex, User, MoveTemp(IsSignedIn));
}

#endif
