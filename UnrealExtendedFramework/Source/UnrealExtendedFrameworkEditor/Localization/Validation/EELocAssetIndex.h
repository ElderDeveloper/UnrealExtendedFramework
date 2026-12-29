// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITOR

#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/UObjectGlobals.h"

namespace EELocValidation
{
	/** Discovery runs once. Registry and editor changes invalidate only the affected asset. */
	template<class AssetType, class IndexType>
	class TAssetIndex : public TSharedFromThis<TAssetIndex<AssetType, IndexType>>
	{
	public:
		static const TMap<FSoftObjectPath, IndexType>& Get()
		{
			check(IsInGameThread());
			static const TSharedRef<TAssetIndex> Cache = []()
			{
				TSharedRef<TAssetIndex> NewCache = MakeShared<TAssetIndex>();
				NewCache->Initialize();
				return NewCache;
			}();
			Cache->Refresh();
			return Cache->Indexes;
		}

	private:
		TMap<FSoftObjectPath, IndexType> Indexes;

		void Initialize()
		{
			IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
			Registry.OnAssetAdded().AddSP(this, &TAssetIndex::Queue);
			Registry.OnAssetUpdatedOnDisk().AddSP(this, &TAssetIndex::Queue);
			Registry.OnAssetRemoved().AddSPLambda(this, [this](const FAssetData& Asset) { Remove(Asset.GetSoftObjectPath()); });
			Registry.OnAssetRenamed().AddSPLambda(this, [this](const FAssetData& Asset, const FString& OldPath)
			{
				Remove(FSoftObjectPath(OldPath));
				Queue(Asset);
			});
			FCoreUObjectDelegates::OnObjectPropertyChanged.AddSPLambda(this, [this](UObject* Object, FPropertyChangedEvent&)
			{
				if (auto* Record = Cast<AssetType>(Object))
				{
					const FSoftObjectPath Path(Record);
					if (Indexes.Contains(Path)) { Indexes.Add(Path, IndexType(*Record)); }
				}
			});

			FARFilter Filter;
			Filter.ClassPaths.Add(AssetType::StaticClass()->GetClassPathName());
			Filter.bRecursiveClasses = true;
			TArray<FAssetData> Assets;
			Registry.GetAssets(Filter, Assets);
			for (const FAssetData& Asset : Assets)
			{
				Pending.Add(Asset.GetSoftObjectPath(), Asset);
			}
		}

		void Refresh()
		{
			if (Pending.IsEmpty()) { return; }
			// Asset loads may themselves publish registry events. Iterate a detached queue.
			const TMap<FSoftObjectPath, FAssetData> Batch = MoveTemp(Pending);
			for (const auto& Pair : Batch)
			{
				if (auto* Record = Cast<AssetType>(Pair.Value.GetAsset()))
				{
					Indexes.Add(Pair.Key, IndexType(*Record));
				}
				else
				{
					Indexes.Remove(Pair.Key);
				}
			}
		}

		TMap<FSoftObjectPath, FAssetData> Pending;

		void Queue(const FAssetData& Asset)
		{
			if (Asset.AssetClassPath == AssetType::StaticClass()->GetClassPathName()
				|| (!Indexes.IsEmpty() && Indexes.Contains(Asset.GetSoftObjectPath())))
			{
				Pending.Add(Asset.GetSoftObjectPath(), Asset);
			}
		}

		void Remove(const FSoftObjectPath& Path)
		{
			Pending.Remove(Path);
			Indexes.Remove(Path);
		}
	};
}

#endif // WITH_EDITOR
