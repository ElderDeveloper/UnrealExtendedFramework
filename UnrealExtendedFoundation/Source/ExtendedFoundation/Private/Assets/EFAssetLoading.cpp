// Copyright Moon Punch Games. All Rights Reserved.

#include "Assets/EFAssetLoading.h"

#include "ExtendedFoundationModule.h"
#include "Assets/EFAssetDiagnosticsInternal.h"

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
#if !UE_BUILD_SHIPPING
	if (EFAssetLoadingPrivate::Observed())
	{
		FEFAssetLoadEvent E;
		const bool bDetailed = EFAssets::OnAssetEvent().IsBound();
		E.Scope = TEXT("Process");
		E.Owner = TEXT("Unknown");
		E.Stage = TEXT("Preload");
		E.Code = TEXT("Submitted");
		E.Priority = Priority;
		for (const FSoftObjectPath& Path : Paths)
		{
			if (Path.IsNull()) continue;
			++E.TotalItems;
			if (bDetailed && E.Items.Num() < E.MaxRows) E.Items.AddDefaulted_GetRef().Path = Path.ToString().Left(1024);
		}
		if (E.TotalItems) EFAssetLoadingPrivate::Emit(nullptr, MoveTemp(E));
	}
#endif
	return EFAssetLoadingPrivate::Submit(MoveTemp(Paths), MoveTemp(OnLoaded), Priority);
}

TSharedPtr<FStreamableHandle> EFAssetLoadingPrivate::Submit(TArray<FSoftObjectPath> Paths,
	TFunction<void()> OnLoaded, TAsyncLoadPriority Priority)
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
	if (EFAssetLoadingPrivate::Observed())
	{
		FEFAssetLoadEvent E;
		E.Scope = TEXT("Process");
		E.Owner = TEXT("Unknown");
		E.Stage = TEXT("Sync");
		E.DurationMs = Ms;
		E.Code = bSuccess ? TEXT("Ready") : TEXT("NotFound");
		E.TotalItems = 1;
		if (EFAssets::OnAssetEvent().IsBound())
		{
			E.Group = Context ? FString(Context).Left(256) : FString();
			auto& Row = E.Items.AddDefaulted_GetRef();
			Row.Code = E.Code;
			Row.Path = Path.ToString().Left(1024);
		}
		EFAssetLoadingPrivate::Emit(nullptr, MoveTemp(E));
	}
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
