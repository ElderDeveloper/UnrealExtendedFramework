// Copyright Moon Punch Games. All Rights Reserved.

#include "Assets/EFAssetLoading.h"

#include "ExtendedFoundationModule.h"

namespace EFAssetLoadingPrivate
{
	/** One streamable manager for every Extended plugin; independent of the project's asset manager setup. */
	FStreamableManager& GetStreamableManager()
	{
		static FStreamableManager Manager;
		return Manager;
	}
}

TSharedPtr<FStreamableHandle> EFAssets::Preload(TArray<FSoftObjectPath> Paths, TFunction<void()> OnLoaded)
{
	return Preload(MoveTemp(Paths), MoveTemp(OnLoaded), FStreamableManager::DefaultAsyncLoadPriority);
}

TSharedPtr<FStreamableHandle> EFAssets::Preload(TArray<FSoftObjectPath> Paths, TFunction<void()> OnLoaded, TAsyncLoadPriority Priority)
{
	Paths.RemoveAll([](const FSoftObjectPath& Path) { return Path.IsNull(); });
	if (Paths.Num() == 0)
	{
		if (OnLoaded)
		{
			OnLoaded();
		}
		return nullptr;
	}

	FStreamableDelegate Delegate;
	if (OnLoaded)
	{
		Delegate = FStreamableDelegate::CreateLambda([Callback = MoveTemp(OnLoaded)]() { Callback(); });
	}
	return EFAssetLoadingPrivate::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths), MoveTemp(Delegate), Priority);
}

#if !UE_BUILD_SHIPPING
namespace EFAssetLoadingPrivate
{
	FEFAssetSyncStats Stats;
}

EFAssets::FOnSyncLoad& EFAssets::OnSyncLoad()
{
	static FOnSyncLoad Observers;
	return Observers;
}

FEFAssetSyncStats EFAssets::GetSyncStats()
{
	check(IsInGameThread());
	return EFAssetLoadingPrivate::Stats;
}

void EFAssets::RecordSyncLoad(const FSoftObjectPath& Path, const TCHAR* Context, bool bSuccess, double Ms)
{
	if (!IsInGameThread()) return;
	auto& Stats = EFAssetLoadingPrivate::Stats;
	++Stats.Attempts;
	if (bSuccess) ++Stats.Successes;
	else ++Stats.Failures;
	Stats.TotalMs += Ms;
	static bool bNotifying = false;
	if (!bNotifying && OnSyncLoad().IsBound())
	{
		TGuardValue<bool> Guard(bNotifying, true);
		OnSyncLoad().Broadcast(FEFAssetSyncEvent{Path, Context ? Context : TEXT("Unknown"), bSuccess, Ms});
	}
}
#endif

void EFAssets::ReportSynchronousLoad(const FSoftObjectPath& Path, const TCHAR* Context)
{
#if !UE_BUILD_SHIPPING
	static TSet<FSoftObjectPath> Reported;
	if (IsInGameThread() && !Reported.Contains(Path))
	{
		Reported.Add(Path);
		++EFAssetLoadingPrivate::Stats.ReportedPaths;
		UE_LOG(LogExtendedFoundation, Log, TEXT("%s requested %s synchronously. Preload it (EFAssets::Preload) to avoid a hitch."),
			Context ? Context : TEXT("Unknown"), *Path.ToString());
	}
#endif
}
