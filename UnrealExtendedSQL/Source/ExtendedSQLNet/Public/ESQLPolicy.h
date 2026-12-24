// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLProjection.h"

/** Trusted identity and memberships from the same authority cut as the rows. Empty Player is a spectator. */
struct FESQLViewer
{
	FString Player;
	TMap<FString, FString> Groups;
	/** One text ID per key, preserving case. Only needed for "$owner" mappings. */
	TMap<FESQLKey, TMap<FString, FString>> OwnerGroups;
};

namespace ESQL::Visibility { struct FPlan; }

/** Registered by the project. A worker-safe rule receives only its listed row inputs, in order. */
struct FESQLAudienceRule
{
	FString Id;
	int32 Version = 0;
	TArray<FString> Inputs;
	TFunction<bool(const FESQLViewer&, TConstArrayView<FESQLValue>)> Allows;
};

/** Why a rule does not compile. Field is the place in its file, such as "audience.owner_column", "fields[2]" or "column_audiences.credits". */
struct FESQLPolicyIssue
{
	FString Table, Field, Reason;
};

/** Compile once from trusted release data. A failed compilation invalidates this instance. */
struct EXTENDEDSQLNET_API FESQLPolicy
{
	FString GuestSchema;
	FString Fingerprint;
	TMap<FString, TArray<FString>> Columns, Keys;

	FESQLResult Compile(const FString& WorldSchema, const TArray<FString>& PolicyJson,
		const TArray<FESQLAudienceRule>& Rules = {}, FESQLPolicyIssue* OutIssue = nullptr);
	/** True only for the exact guest DDL emitted by the last successful compile. */
	bool HasGeneratedGuestSchema() const;
	/** Verify a guest read contract against a disposable replica during the build. */
	FESQLResult CheckQuery(const FString& Sql, const FString& ContractJson, const FString& CatalogPath = {}) const;
	/** Pass the same complete, committed image to every viewer. No source value survives a failed projection. */
	FESQLResult Project(const TArray<FESQLTableImage>& Images, const FESQLViewer& Viewer, FESQLProjection& Out) const;
	FESQLResult ProjectPinned(const FESQLResidentCut& Cut, const FESQLViewer& Viewer, FESQLProjection& Out) const;

private:
	friend class FESQLStreamServer;
	friend class FESQLHostStream;
	/** Immutable rows that several cuts share. An empty block may be null. */
	using FBlocks = TArray<TSharedPtr<const FESQLProjection>>;
	/** The newest cut of one viewer. The next one visits only blocks with another version, and the dependents of a
	 * parent whose visible keys changed. */
	struct FView
	{
		/** A store splits bucket I into I and I plus a multiple of this, so a key never changes its block. */
		static constexpr int32 BlockCount = ESQL::FReplicaRows::BucketCount;
		TSharedPtr<const ESQL::Visibility::FPlan> Plan;
		FESQLViewer Viewer;
		/** One list per table, shared as a whole while none of its blocks changes. */
		TArray<TSharedPtr<const FBlocks>> Rows;
		TArray<uint64> TableVersions, BlockVersions;
		TMap<FString, TSet<FESQLKey>> Visible;
		int32 Count = 0, Cells = 0;
		int64 Bytes = 0;
		/** The last update used a policy with other guest tables. No earlier cut is comparable. */
		bool bNewLayout = false;

		void Charge(const FESQLProjection& Block, int32 Sign);
	};
	/** Whether the view already shows this cut, judged by the versions alone. */
	bool IsCurrent(const FESQLResidentCut& Cut, const FESQLViewer& Viewer, const FView& View) const;
	FESQLResult Update(const FESQLResidentCut& Cut, const FESQLViewer& Viewer, FView& View) const;
	/** Take back the decoded rows of a baseline that was streamed without keeping them. */
	static void Adopt(FESQLProjection&& Rows, FView& View);
	/** Whether this cut may hide what an earlier projection showed the same viewer. After is null if the row left the view.
	 * A new value hides nothing, and neither does a deletion from a public table. */
	bool Withholds(const FESQLResidentCut& Cut, const FESQLViewer& Viewer, const FESQLProjectedRow& Before,
		const FESQLProjectedRow* After) const;
	FESQLResult ProjectImpl(const TArray<FESQLTableImage>& Images, const ESQL::FReplicaView* Pinned,
		const FESQLViewer& Viewer, FESQLProjection& Out,
		TFunctionRef<bool(const FESQLProjectedRow&)>* Emit = nullptr, FView* View = nullptr) const;
	friend class FESQLReplica;
	bool GroupGuestRows(const FESQLProjection& Rows, TMap<FString, TArray<const FESQLProjectedRow*>>& Tables,
		bool& bExactStorage) const;
	TSharedPtr<const ESQL::Visibility::FPlan> Plan;
};
