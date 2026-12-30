// Copyright Moon Punch Games. All Rights Reserved.

#include "Messages/EFGameplayTrace.h"

#if !UE_BUILD_SHIPPING

#include "Messages/EFGameplayTraceInternal.h"
#include "Messages/EFGameplayAction.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Policies/CondensedJsonPrintPolicy.h"

namespace EFGameplayTrace
{
	namespace Private
	{
		struct FRun
		{
			FString Name;
			int32 Attempt;
			int32 Step;
		};
		TMap<TWeakObjectPtr<const UGameInstance>, FRun> Runs;
		uint64 LastId = 0;
		FContinuation Active;

		const UGameInstance* OwnerOf(const UObject* Context)
		{
			if (!IsValid(Context)) return nullptr;
			if (const auto* Game = Cast<UGameInstance>(Context)) return Game;
			if (const UWorld* World = Context->GetWorld())
			{
				if (const auto* Game = World->GetGameInstance()) return Game;
			}
			return Context->GetTypedOuter<UGameInstance>();
		}
		bool bEmitting = false;

		const TCHAR* Mode(const UWorld* World)
		{
			if (!World) return TEXT("Unknown");
			switch (World->GetNetMode())
			{
			case NM_Standalone: return TEXT("Standalone");
			case NM_ListenServer: return TEXT("ListenServer");
			case NM_DedicatedServer: return TEXT("DedicatedServer");
			case NM_Client: return TEXT("Client");
			default: return TEXT("Unknown");
			}
		}
	}

	FOnRecord& OnRecord()
	{
		static FOnRecord Delegate;
		return Delegate;
	}

	bool IsEnabled()
	{
		return IsInGameThread() && !Private::bEmitting && OnRecord().IsBound();
	}

	uint64 NewId()
	{
		return IsEnabled() ? ++Private::LastId : 0;
	}

	uint64 CurrentId()
	{
		return IsEnabled() ? Private::Active.Id : 0;
	}

	static FContinuation OriginOf(const UGameInstance* Owner, uint64 Id)
	{
		FContinuation Result;
		Result.Game = Owner;
		Result.Id = Id;
		if (Owner)
		{
			if (const Private::FRun* Run = Private::Runs.Find(Owner))
			{
				Result.Playtest = Run->Name;
				Result.Attempt = Run->Attempt;
				Result.Step = Run->Step;
			}
		}
		return Result;
	}

	FContinuation Capture(const UObject* Context, uint64 ExplicitId)
	{
		if (!IsEnabled()) return {};
		const UGameInstance* Owner = Context ? Private::OwnerOf(Context) : Private::Active.Game.Get();
		if (!IsValid(Owner)) return {};
		const bool bInherit = Private::Active.Id && Private::Active.Game.Get() == Owner &&
			(!ExplicitId || ExplicitId == Private::Active.Id);
		FContinuation Result = bInherit ? Private::Active : OriginOf(Owner, ExplicitId ? ExplicitId : NewId());
		Result.Operation = NewId();
		Result.Started = FPlatformTime::Seconds();
		return Result;
	}

	FScope::FScope(const FContinuation& Origin)
	{
		check(IsInGameThread());
		Previous = MoveTemp(Private::Active);
		Private::Active = Origin.Game.IsValid() ? Origin : FContinuation{};
	}

	FScope::~FScope()
	{
		Private::Active = MoveTemp(Previous);
	}

	void FContinuation::Emit(const TCHAR* Stage, EEFTraceOutcome Outcome, const FString& Detail, const UObject* Source) const
	{
		if (!Id || !IsEnabled() || !Game.IsValid()) return;
		FScope Scope(*this);
		Record(Game.Get(), Id, Stage, Outcome, Detail, Source);
	}

	void SetPlaytest(const UGameInstance* Owner, const FString& RunId, int32 Attempt, int32 Step)
	{
		if (!IsInGameThread() || !IsValid(Owner)) return;
		for (auto It = Private::Runs.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid()) It.RemoveCurrent();
		}
		Private::Runs.Add(Owner, Private::FRun{RunId.Left(256), Attempt, Step});
	}

	void GetPlaytest(const UGameInstance* Owner, FString& RunId, int32& Attempt, int32& Step)
	{
		check(IsInGameThread());
		const auto& Active = Private::Active;
		const FContinuation Origin = Owner && Active.Id && Active.Game.Get() == Owner ? Active : OriginOf(Owner, 0);
		RunId = Origin.Playtest;
		Attempt = Origin.Attempt;
		Step = Origin.Step;
	}

	void ClearPlaytest(const UGameInstance* Owner)
	{
		if (IsInGameThread() && Owner) Private::Runs.Remove(Owner);
	}

	const TCHAR* Label(EEFTraceOutcome Outcome)
	{
		switch (Outcome)
		{
		case EEFTraceOutcome::Accepted: return TEXT("Accepted");
		case EEFTraceOutcome::Changed: return TEXT("Changed");
		case EEFTraceOutcome::Skipped: return TEXT("Skipped");
		case EEFTraceOutcome::Duplicate: return TEXT("Duplicate");
		case EEFTraceOutcome::Rejected: return TEXT("Rejected");
		default: return TEXT("Info");
		}
	}

	void Record(const UObject* Context, uint64 TraceId, const TCHAR* Stage, EEFTraceOutcome Outcome,
		const FString& Detail, const UObject* Source, const UObject* Asset)
	{
		if (!TraceId || !IsEnabled() || !Stage) return;
		TGuardValue<bool> Guard(Private::bEmitting, true);
		const UWorld* World = IsValid(Context) ? Context->GetWorld() : nullptr;
		const UGameInstance* Owner = Private::OwnerOf(Context);
		if (!World && Owner) World = Owner->GetWorld();
		FEFGameplayTraceEntry E;
		E.Id = TraceId;
		E.Time = FDateTime::UtcNow().ToString(TEXT("%H:%M:%S.%s"));
		E.World = GetNameSafe(World);
		E.NetMode = Private::Mode(World);
		E.Context = IsValid(Context) ? Context->GetPathName(World).Left(1024) : TEXT("None");
		E.Stage = FString(Stage).Left(128);
		E.Outcome = Outcome;
		E.Detail = Detail.Left(2048);
		if (IsValid(Asset) && Asset->IsAsset()) E.Asset = Asset->GetPathName();
		if (IsValid(Source))
		{
			const UClass* Class = Source->GetClass();
			if (Class->HasAnyClassFlags(CLASS_CompiledFromBlueprint))
			{
				// Use a package path, never an absolute filename. ClassGeneratedBy is editor-only.
				const FString Package = Class->GetOutermost()->GetName();
				E.Blueprint = Package + TEXT(".") + FPackageName::GetShortName(Package);
			}
			while (Class && !Class->HasAnyClassFlags(CLASS_Native)) Class = Class->GetSuperClass();
			if (Class) E.NativeClass = Class->GetPathName();
		}
		const FContinuation& Active = Private::Active;
		if (Owner && Active.Id == TraceId && Active.Game.Get() == Owner)
		{
			E.Playtest = Active.Playtest;
			E.Attempt = Active.Attempt;
			E.Step = Active.Step;
			E.Operation = Active.Operation;
			if (E.Operation) E.ElapsedMs = FMath::Max(0., (FPlatformTime::Seconds() - Active.Started) * 1000.);
		}
		else if (Owner)
		{
			if (const Private::FRun* Run = Private::Runs.Find(Owner))
			{
				E.Playtest = Run->Name;
				E.Attempt = Run->Attempt;
				E.Step = Run->Step;
			}
		}
		OnRecord().Broadcast(Owner, E);
	}

	void Describe(const UObject* Context, uint64 Id, const FEFGameplayAction& Action, const UObject* Source,
		EEFTraceOutcome Outcome, const TCHAR* Reason)
	{
		if (!Id) return;
		const AActor* Actor = IsValid(Action.Instigator.Get()) ? Action.Instigator.Get() : nullptr;
		const AActor* Target = IsValid(Action.Target.Get()) ? Action.Target.Get() : nullptr;
		Record(Context, Id, TEXT("Action"), Outcome, FString::Printf(
			TEXT("%s  %s  Instigator=%s  Target=%s  Authority=%s  Tags=[%s]  Context=%s  Amount=%g  Publisher=%s  Sequence=%s"),
			*Action.ActionTag.ToString(), Reason, *GetNameSafe(Actor), *GetNameSafe(Target),
			Actor && Actor->HasAuthority() ? TEXT("yes") : TEXT("no"), *Action.SourceTags.ToStringSimple(),
			*Action.ContextName.ToString(), Action.Magnitude, *Action.PublisherId.ToString(), *LexToString(Action.Sequence)),
			IsValid(Source) ? Source : Actor);
	}

	FDispatch::FDispatch(const UObject* Context, const FEFGameplayAction* Action, const UObject* Source)
	{
		Parent = MoveTemp(Private::Active);
		Id = Action ? NewId() : 0;
		Private::Active = Id ? OriginOf(Private::OwnerOf(Context), Id) : FContinuation{};
		if (Id) Describe(Context, Id, *Action, Source, EEFTraceOutcome::Info, TEXT("Dispatch"));
	}

	FDispatch::~FDispatch()
	{
		Private::Active = MoveTemp(Parent);
	}

	FString ToJson(const TArray<FEFGameplayTraceEntry>& Entries, int32 Dropped)
	{
		FString Out;
		auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("version"), 1);
		Writer->WriteValue(TEXT("dropped"), Dropped);
		Writer->WriteArrayStart(TEXT("events"));
		for (const FEFGameplayTraceEntry& E : Entries)
		{
			Writer->WriteObjectStart();
			// JSON number consumers may only keep 53 bits.
			Writer->WriteValue(TEXT("id"), LexToString(E.Id));
			if (E.Operation)
			{
				Writer->WriteValue(TEXT("operation"), LexToString(E.Operation));
				Writer->WriteValue(TEXT("elapsedMs"), E.ElapsedMs);
			}
			Writer->WriteValue(TEXT("time"), E.Time);
			Writer->WriteValue(TEXT("world"), E.World);
			Writer->WriteValue(TEXT("netMode"), E.NetMode);
			Writer->WriteValue(TEXT("context"), E.Context);
			Writer->WriteValue(TEXT("stage"), E.Stage);
			Writer->WriteValue(TEXT("outcome"), FString(Label(E.Outcome)));
			Writer->WriteValue(TEXT("detail"), E.Detail);
			Writer->WriteValue(TEXT("blueprint"), E.Blueprint);
			Writer->WriteValue(TEXT("nativeClass"), E.NativeClass);
			Writer->WriteValue(TEXT("asset"), E.Asset);
			Writer->WriteValue(TEXT("playtest"), E.Playtest);
			Writer->WriteValue(TEXT("attempt"), E.Attempt);
			Writer->WriteValue(TEXT("step"), E.Step);
			Writer->WriteObjectEnd();
		}
		Writer->WriteArrayEnd();
		Writer->WriteObjectEnd();
		Writer->Close();
		return Out;
	}

	bool FromJson(const FString& Json, TArray<FEFGameplayTraceEntry>& Entries, int32& Dropped)
	{
		if (Json.IsEmpty() || Json.Len() > MaxFileBytes) return false;
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root) return false;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		int32 Count = 0;
		const auto ReadInt = [](const FJsonObject& Object, const TCHAR* Name, int32& Out)
		{
			double Number = 0;
			if (!Object.HasTypedField<EJson::Number>(Name) || !Object.TryGetNumberField(Name, Number) ||
				!FMath::IsFinite(Number) || Number < 0 || Number > MAX_int32) return false;
			Out = static_cast<int32>(Number);
			return Number == Out;
		};
		int32 Version = 0;
		if (!ReadInt(*Root, TEXT("version"), Version) || Version != 1 ||
			!ReadInt(*Root, TEXT("dropped"), Count) ||
			!Root->TryGetArrayField(TEXT("events"), Values) || Values->Num() > MaxRows) return false;

		TArray<FEFGameplayTraceEntry> Parsed;
		Parsed.Reserve(Values->Num());
		for (const auto& Value : *Values)
		{
			if (!Value || Value->Type != EJson::Object) return false;
			const auto Obj = Value->AsObject();
			const auto Read = [&Obj](const TCHAR* Key, FString& Field, int32 Limit = 2048)
			{
				return Obj->HasTypedField<EJson::String>(Key) && Obj->TryGetStringField(Key, Field) &&
					Field.Len() <= Limit;
			};
			FEFGameplayTraceEntry& E = Parsed.AddDefaulted_GetRef();
			FString Id, Status;
			if (!Read(TEXT("id"), Id, 20) || !LexTryParseString(E.Id, *Id) || !E.Id || LexToString(E.Id) != Id ||
				!Read(TEXT("time"), E.Time, 32) || !Read(TEXT("world"), E.World) ||
				!Read(TEXT("netMode"), E.NetMode, 32) || !Read(TEXT("context"), E.Context, 1024) ||
				!Read(TEXT("stage"), E.Stage, 128) || E.Stage.IsEmpty() || !Read(TEXT("outcome"), Status, 24) ||
				!Read(TEXT("detail"), E.Detail) || !Read(TEXT("blueprint"), E.Blueprint) ||
				!Read(TEXT("nativeClass"), E.NativeClass) || !Read(TEXT("asset"), E.Asset) ||
				!Read(TEXT("playtest"), E.Playtest, 256) || !ReadInt(*Obj, TEXT("attempt"), E.Attempt) ||
				!ReadInt(*Obj, TEXT("step"), E.Step)) return false;
			if (Obj->HasField(TEXT("operation")) || Obj->HasField(TEXT("elapsedMs")))
			{
				FString Operation;
				if (!Read(TEXT("operation"), Operation, 20) || !LexTryParseString(E.Operation, *Operation) ||
					!E.Operation || LexToString(E.Operation) != Operation ||
					!Obj->HasTypedField<EJson::Number>(TEXT("elapsedMs")) || !Obj->TryGetNumberField(TEXT("elapsedMs"), E.ElapsedMs) ||
					!FMath::IsFinite(E.ElapsedMs) || E.ElapsedMs < 0.) return false;
			}
			bool bKnown = false;
			for (EEFTraceOutcome Kind : {EEFTraceOutcome::Info, EEFTraceOutcome::Accepted, EEFTraceOutcome::Changed,
				EEFTraceOutcome::Skipped, EEFTraceOutcome::Duplicate, EEFTraceOutcome::Rejected})
			{
				if (Status == Label(Kind))
				{
					bKnown = true;
					E.Outcome = Kind;
					break;
				}
			}
			if (!bKnown) return false;
		}
		Entries = MoveTemp(Parsed);
		Dropped = Count;
		return true;
	}
}
#endif
