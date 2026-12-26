// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

namespace ESG { struct FWorkerDispatch; struct FNoteIndex; }

/** One isolated host plan. Handlers are synchronous, deterministic, and cannot retain this context. */
struct EXTENDEDSQLRULES_API FESGContext
{
	using FHandler = bool (*)(FESGContext&, const FJsonObject&);
	FString Issuer, Scope, Request, Error, Caller, Module, Operation;
	int32 FailedStep = 0, ActiveStep = 0;
	/** Only a trusted top-level page may commit a prefix of its independently atomic units. */
	const FJsonObject* Page = nullptr;
	/** Resolved intents can exercise an existing permission but cannot issue or change one. */
	bool bResolvedIntent = false;
	TWeakPtr<class FESQLSession> Authority;
	ESG::FWorkerDispatch* Worker = nullptr;
	ESG::FNoteIndex* NoteIndex = nullptr;
	bool bLiveQuestion = false;
	/** Bound only for database plans. Discarded with a rejected plan, rolled back for previews. */
	struct FESQLCommand* ExtraWrites = nullptr;
	/** Exact answers requested by the host, fenced by the writer before settlement. */
	const FJsonObject* SqlAnswers = nullptr;
	FString CallingFeature = TEXT("rules");
	/** Host-authored observation policy. Null is a private authority evaluation. */
	const TArray<FString>* VisibleQuestions = nullptr;
	int64 Now = 0; // world milliseconds
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	TSharedRef<FJsonObject> Output = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> Events;
	FJsonObject& State(const FString& Name);
	bool Fail(const FString& Reason);
	bool Run(const FString& Action, const FJsonObject& Args);
	/** True if this provider is already executing higher in the synchronous call chain. */
	bool IsProviderReentry() const;
	void Emit(const FString& Event, const FJsonObject& Payload);
	/** Transfer a freshly built, unshared payload without a deep copy. */
	void EmitOwned(const FString& Event, TSharedRef<FJsonObject> Payload);
	static bool Register(const FString& Owner, const FString& Action, FHandler Handler);
	static void Unregister(const FString& Owner);
private:
	static constexpr int32 MaxDepth = 16;
	FName CallPath[MaxDepth];
	int32 Depth = 0, Steps = 0;
};

/** Strict reads leave the source untouched. */
namespace ESG
{
	EXTENDEDSQLRULES_API FString Str(const FJsonObject& O, const FString& Key, const FString& Default = {});
	EXTENDEDSQLRULES_API int64 Int(const FJsonObject& O, const FString& Key, int64 Default = 0);
	EXTENDEDSQLRULES_API double Num(const FJsonObject& O, const FString& Key, double Default = 0);
	EXTENDEDSQLRULES_API bool Bool(const FJsonObject& O, const FString& Key, bool Default = false);
	EXTENDEDSQLRULES_API const FJsonObject* Obj(const FJsonObject& O, const FString& Key);
	EXTENDEDSQLRULES_API FJsonObject& Ensure(FJsonObject& O, const FString& Key);
	EXTENDEDSQLRULES_API const TArray<TSharedPtr<FJsonValue>>& Arr(const FJsonObject& O, const FString& Key);
	EXTENDEDSQLRULES_API TSharedRef<FJsonObject> Parse(const FString& Json);
	EXTENDEDSQLRULES_API FString Json(const FJsonObject& O);
	EXTENDEDSQLRULES_API TSharedRef<FJsonObject> Clone(const FJsonObject& O);
	EXTENDEDSQLRULES_API bool Id(const FString& Key);

	/** Append a signed decimal to a reserved plan or event buffer without narrowing world clocks and revisions. */
	inline void AppendInteger(FString& Out, int64 Value)
	{
		if (Value >= MIN_int32 && Value <= MAX_int32) Out.AppendInt(static_cast<int32>(Value));
		else Out += LexToString(Value);
	}
}

namespace ESG
{
	/** Load only selected modules at startup. All registrations and plans run on the game thread. */
	EXTENDEDSQLRULES_API bool Enable(const FString& Name);
	/** Read the module manager without loading an optional feature. */
	EXTENDEDSQLRULES_API bool IsFeatureLoaded(const FString& Name);
	EXTENDEDSQLRULES_API FString OwnerOf(const FString& Action);
	/** True for an installed, versioned data action in this scope. Does not execute it or bind arguments. */
	EXTENDEDSQLRULES_API bool HasDefinedAction(const FESGContext& Context, const FJsonObject& Call);
	EXTENDEDSQLRULES_API bool SafeDepth(const FString& Text);
	EXTENDEDSQLRULES_API bool Decode(const FString& Text, TSharedPtr<FJsonObject>& Out);
}
