// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Assets/EFAssetInspectorBridge.h"
#include "Assets/EFAssetDiagnostics.h"

#if !UE_BUILD_SHIPPING
class SWidget;

namespace EFAssetInspector
{
	extern const FName TabId;
	using FAuditPage = TSharedRef<SWidget> (*)(const FString& Root, const FEFAssetInspectorSelection* Selection, TFunction<bool(const FString&)>& Focus);
	void RegisterTab(FAuditPage MakePage = nullptr);
	void UnregisterTab();

	enum class EPage { Requests, Leases, Sync, Dependencies };
	using FRow = TSharedPtr<const FEFAssetLoadEvent>;

	/** Captured events are a bounded ring. Current state comes from the service, never from replay. */
	class FHistory
	{
	public:
		static constexpr int32 MaxEvents = 2048;
		static constexpr int32 MaxItems = 8192;
		void Append(const FEFAssetLoadEvent& Event);
		void Clear();
		void UpdateLive(TArray<FEFAssetLoadEvent> State);
		bool HasLive() const { return !Live.IsEmpty(); }
		int32 Num() const { return Count; }
		int32 Dropped() const { return Discarded; }
		TArray<FEFAssetLoadEvent> Snapshot() const;
		TMap<FGuid, FString> Sessions() const;
		TArray<FRow> Filter(EPage Page, const FString& Search, TOptional<FGuid> Session) const;

	private:
		const FRow& At(int32 Index) const { return Entries[(Oldest + Index) % MaxEvents]; }
		TArray<FRow> Entries, Live;
		int32 Oldest = 0, Count = 0, Items = 0, Discarded = 0;
	};
}
#endif
