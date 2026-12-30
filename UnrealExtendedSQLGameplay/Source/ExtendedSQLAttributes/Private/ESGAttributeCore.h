// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGPlan.h"
#include "ESGValidation.h"

/** What the source files of this module share. Rows are read with Obj and changed through Ensure. */
namespace ESGAttributes
{
	using namespace ESG;
	using FList = TArray<TSharedPtr<FJsonValue>>;

	/** Longest path from an input to its last reader, caps included. */
	static constexpr int32 MaxPath = 32;
	/** Stands for "no bound" in a stored limit. No amount may be larger. */
	static constexpr double NoBound = 1.e100;

	inline bool Safe(double X) { return FMath::IsFinite(X) && FMath::Abs(X) <= NoBound; }
	inline bool Pool(const FJsonObject& D) { return Str(D, TEXT("kind")) == TEXT("pool"); }
	inline double MinValue(const FJsonObject& D) { return Num(D, TEXT("minimum"), Pool(D) ? 0.0 : -NoBound); }
	/** Payment units per point. Zero for a measurement without a smallest unit. */
	inline double UnitScale(const FJsonObject& D) { return Bool(D, TEXT("whole")) ? 1. : Num(D, TEXT("scale")); }
	inline bool Bounded(const FJsonObject& D) { return D.HasField(TEXT("maximum")) || D.HasField(TEXT("cap_id")); }
	/** A guest asks, or a plan runs that a guest requested. */
	inline bool Restricted(const FESGContext& C) { return C.bResolvedIntent || C.VisibleQuestions; }
	/** A misspelled field of a definition would silently change its meaning. Notes begin with an underline. */
	inline bool Known(const FJsonObject& Row, std::initializer_list<const TCHAR*> Names)
	{
		for (const auto& Pair : Row.Values)
		{
			bool bKnown = FString(*Pair.Key).StartsWith(TEXT("_"));
			for (const TCHAR* Name : Names) bKnown = bKnown || FString(*Pair.Key).Equals(Name, ESearchCase::CaseSensitive);
			if (!bKnown) return false;
		}
		return true;
	}

	double Round(const FJsonObject& D, double X);
	double ShareOf(const FJsonObject& D);

	/** Place of a mistake in a set of definitions, for tools and logs: the attribute, what is wrong about it, and the way there. */
	struct FProblem
	{
		FString Field, Detail;
		TArray<FString> Path;
	};

	/** Amounts that one operation moved besides the steps that report themselves. */
	struct FMoves
	{
		struct FMove
		{
			FString Attribute, Cause;
			double Before = 0;
			TArray<FString> Sources;
		};
		TArray<FMove> List;
		/** Attributes that the operation addresses itself, and the word for it. */
		TSet<FString> Direct;
		FString Cause, Source;

		void Note(const FString& Attribute, double Before, const TCHAR* Why);
	};
	/** Report the moves of pools, or of everything, and forget the reported ones. Only attributes that tell their
	 * changes speak. A pool that its cap emptied always does, because something may have to die. */
	void Publish(FESGContext& C, const FString& OwnerId, const FJsonObject& Owner, FMoves& Moves, bool bPoolsOnly = false, bool bOnlyEmpty = false);

	enum class EPass : uint8
	{
		/** A new owner exactly as its definitions say. */
		Check,
		/** The same owner with the bonuses of its first moment. */
		Fill,
		/** Later changes. A limit below the floor clamps to the floor, so no debuff can make an owner unusable. */
		Play
	};
	/** Recalculate one owner, or only the readers of the dirty attributes. */
	bool Resolve(FESGContext& C, FJsonObject& Owner, EPass Pass, TSet<FString>* Dirty = nullptr, FMoves* Moves = nullptr, FProblem* Problem = nullptr);
	/** Recalculate a stored owner and everybody whose formulas read one of the changed values. The outermost call reports the
	 * moves of those others. */
	bool Recalculate(FESGContext& C, const FString& OwnerId, TSet<FString>* Dirty, FMoves& Moves, int32 Depth = 0, TArray<TPair<FString,FMoves>>* Others = nullptr);
	/** Calculate everybody again who reads a value of this owner, after its definitions or its presence have changed. */
	bool WakeReaders(FESGContext& C, const FString& OwnerId);
	/** The scope as a reader has to see it now. A bonus or a reservation that is over counts no more, although nobody has
	 * settled its end yet. Null when nothing is over. */
	TSharedPtr<FJsonObject> Present(const FESGContext& C, const TArray<FString>& Asked);

	/** The rows of all owners, or null in a scope without attributes. */
	const FJsonObject* OwnerRows(const FESGContext& C);
	const FJsonObject* FieldOf(const FJsonObject& Owner, const FString& Name);
	/** Why the addressed owner cannot be used, or nothing. */
	FString Departed(const FESGContext& C, const FJsonObject& A);
	/** The addressed owner for reading. The generation and revision of the call must match. bWaiting also finds an owner that
	 * waits for its set, for work that only takes something back. */
	const FJsonObject* SeeOwner(FESGContext& C, const FJsonObject& A, bool bWaiting = false);
	/** The same owner for a change. What ended meanwhile is settled first. */
	FJsonObject* FindOwner(FESGContext& C, const FJsonObject& A, bool bWaiting = false);

	/** Who reads what inside one owner. */
	void IndexReaders(FJsonObject& Owner);
	bool ValidFormula(const FJsonObject& Formula);
	bool ValidSelector(const FJsonObject& D);
	/** False when the contributions to one value have no valid result. */
	bool Folds(const FJsonObject& Owner, const FString& Name);
	/** Whole payment units above the minimum that no reservation holds. */
	bool Spendable(FESGContext& C, const FJsonObject& D, int64& Out);

	/** Check a set of definitions and prepare it for its first calculation. */
	bool Admit(FESGContext& C, FJsonObject& Fields, FProblem* Problem = nullptr);
	/** Replace the complete list of one source. Rows of older saves that an authored step of another feature wrote
	 * under the name of that feature belong to the author now. */
	bool Contribute(FESGContext& C, FJsonObject& Owner, const FJsonObject& A, const FString& Provider, TSet<FString>& Targets, bool& bChanged);
	/** A feature whose authored steps once ran under its own name. */
	bool AuthoredFeature(const FString& Name);

	/** Check a price and sum it by pool in the order of its lines. */
	bool Price(FESGContext& C, const FJsonObject& Owner, const FJsonObject& A, TArray<FString>& Order, TMap<FString,int64>& Totals);
	/** End one reservation and give its units back. Why is empty when a payment consumes it. */
	void Release(FESGContext& C, const FString& OwnerId, FJsonObject& Owner, const FString& Hold, const FString& Why);
	/** Cancel reservations that a loss, a payment or a smaller cap no longer leaves room for. */
	void GiveWay(FESGContext& C, const FString& OwnerId, FJsonObject& Owner);
	/** Remember the earliest world time at which something here ends by itself. */
	void WakeBy(FESGContext& C, int64 Due);
	/** A confirmation that grows too old ends like a bonus does, so that everybody who watches the value hears of it. */
	void WatchFresh(FESGContext& C, FJsonObject& Owner);
	/** End the contributions and reservations of one owner that are over. */
	bool Expire(FESGContext& C, const FString& OwnerId);

	/** May this viewer know the amount? A definition without an audience gives Default. */
	bool MaySee(const FESGContext& C, const FString& OwnerId, const FJsonObject& Owner, const FJsonObject& D, bool Default);
	/** False while a provider has not confirmed this value or one of its inputs, or while the confirmation is too old. */
	bool Confirmed(const FESGContext& C, const FJsonObject& Owner, const FString& Name, int32 Depth = 0);

	/** Tell the partners of an owner which of their values it reads, or take that back. Readers receives its linked values.
	 * While a world opens a partner may still lack a value under its new name. Then bLater is set and Wire comes again. */
	bool Wire(FESGContext& C, const FString& OwnerId, bool bAdd, TSet<FString>& Readers, bool* bLater = nullptr);
	/** Retire the bonds of an ID whose relations say so. */
	void ForgetBonds(FESGContext& C, const FString& Id);
	/** Settle bonds whose tier falls or rises by time alone, at most Limit of them. Next receives the following deadline. */
	bool AdvanceBonds(FESGContext& C, int32& Limit, int64& Next);
	/** Give a new owner what its character has brought from another world. */
	bool Unpack(FESGContext& C, const FString& OwnerId);
	/** Adopt the definitions that a catalog holds now. Uses the rules of attribute_sync. */
	bool Adopt(FESGContext& C, const FString& OwnerId, TSharedRef<FJsonObject> Next, const FJsonObject& Policy, const FJsonObject& Stamp);
}
