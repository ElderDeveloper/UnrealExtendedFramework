// Copyright Moon Punch Games. All Rights Reserved.

#include "Messages/EFGameplayTrace.h"

#if !UE_BUILD_SHIPPING

#include "Messages/EFGameplayTraceInternal.h"
#include "Messages/EFGameplayAction.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Engine/LocalPlayer.h"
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
		Result.Origin.ChainId = Id;
		Result.Origin.Scope = Owner ? TEXT("Game") : TEXT("Process");
		if (Owner)
		{
			Result.Origin.Instance = LexToString(Owner->GetUniqueID());
			Result.World = GetNameSafe(Owner->GetWorld());
			Result.NetMode = Private::Mode(Owner->GetWorld());
			if (const Private::FRun* Run = Private::Runs.Find(Owner))
			{
				Result.Playtest = Run->Name;
				Result.Attempt = Run->Attempt;
				Result.Step = Run->Step;
			}
		}
		return Result;
	}

	static FString PlayerScope(const UGameInstance* Game, const UObject* Source)
	{
		if (!Game || !IsValid(Source)) return {};
		const ULocalPlayer* Local = Cast<ULocalPlayer>(Source);
		if (!Local)
		{
			const auto* Controller = Cast<APlayerController>(Source);
			if (!Controller)
			{
				if (const auto* Pawn = Cast<APawn>(Source)) Controller = Cast<APlayerController>(Pawn->GetController());
				else if (const auto* Actor = Cast<AActor>(Source)) Controller = Cast<APlayerController>(Actor->GetOwner());
			}
			if (!IsValid(Controller) || Controller->GetGameInstance() != Game) return {};
			Local = Controller->GetLocalPlayer();
			if (!Local) return TEXT("Remote");
		}
		for (int32 Index = 0; Index < Game->GetLocalPlayers().Num(); ++Index)
			if (Game->GetLocalPlayers()[Index] == Local) return FString::Printf(TEXT("Local.%d"), Index);
		return {};
	}

	FContinuation Capture(const UObject* Context, uint64 ExplicitId)
	{
		if (!IsEnabled()) return {};
		const UGameInstance* Owner = Context ? Private::OwnerOf(Context) : Private::Active.Game.Get();
		if (!IsValid(Owner)) return {};
		const bool bInherit = Private::Active.Id && Private::Active.Game.Get() == Owner &&
			(!ExplicitId || ExplicitId == Private::Active.Id);
		FContinuation Result = bInherit ? Private::Active : OriginOf(Owner, ExplicitId ? ExplicitId : NewId());
		if (!bInherit) Result.Origin.Player = PlayerScope(Owner, Context);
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

	void RecordLocal(ELocalScope Scope, const TCHAR* Module, const TCHAR* Stage, EEFTraceOutcome Outcome)
	{
		if (!IsEnabled() || !Module || !Stage || !*Module || !*Stage) return;
		FEFGameplayTraceEntry Row;
		Row.Origin.ChainId = Row.Id = NewId();
		Row.Origin.Scope = Scope == ELocalScope::Editor ? TEXT("Editor") : TEXT("Process");
		Row.Origin.OwnerModule = FString(Module).Left(128);
		Row.Stage = FString(Stage).Left(128);
		Row.Outcome = Outcome;
		Row.Time = FDateTime::UtcNow().ToString(TEXT("%H:%M:%S.%s"));
		TGuardValue<bool> Guard(Private::bEmitting, true);
		OnRecord().Broadcast(nullptr, Row);
	}

	// Third-party diagnostics are opaque by default. Bus observations contain schema metadata
	// and delivery counters only. Legacy producers supply their own bounded decision summaries.
	static FString ObservationDetail(const FString& Stage, const FString& Detail)
	{
		if (Stage == TEXT("Playtest.Finish"))
		{
			int32 Space;
			return Detail.FindChar(TEXT(' '), Space) ? Detail.Left(Space) : Detail.Left(32);
		}
		if (Stage == TEXT("Action") || Stage == TEXT("Bus") || Stage.StartsWith(TEXT("Playtest.")) ||
			Stage.StartsWith(TEXT("Quest.")) || Stage.StartsWith(TEXT("SQL.")) ||
			Stage.StartsWith(TEXT("Save.")) || Stage.StartsWith(TEXT("Cloud.")))
		{
			FString Text = Detail.Left(2048);
			// Old rows can include a source object, a free-form objective label or a producer ID.
			for (const TCHAR* Marker : { TEXT("  Instigator="), TEXT(" Label=") })
			{
				const int32 At = Text.Find(Marker);
				if (At >= 0) Text.LeftInline(At);
			}
			const int32 Publisher = Text.Find(TEXT(" Publisher="));
			if (Publisher >= 0)
			{
				const int32 Sequence = Text.Find(TEXT(" Sequence="), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
				Text = Text.Left(Publisher) + (Sequence > Publisher ? Text.Mid(Sequence) : FString());
			}
			return Text;
		}
		return {};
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
		// Never retain an instance path. It can embed a player or account name.
		E.Context = IsValid(Context) ? Context->GetClass()->GetName().Left(1024) : TEXT("None");
		E.Stage = FString(Stage).Left(128);
		E.Outcome = Outcome;
		E.Detail = ObservationDetail(E.Stage, Detail);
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
		if (Active.Id == TraceId && Active.Game.Get() == Owner)
		{
			E.Origin = Active.Origin;
			E.World = Active.World;
			E.NetMode = Active.NetMode;
			E.Playtest = Active.Playtest;
			E.Attempt = Active.Attempt;
			E.Step = Active.Step;
			E.Operation = Active.Operation;
			if (E.Operation) E.ElapsedMs = FMath::Max(0., (FPlatformTime::Seconds() - Active.Started) * 1000.);
		}
		else
		{
			const auto Origin = OriginOf(Owner, TraceId);
			E.Origin = Origin.Origin;
			E.Playtest = Origin.Playtest;
			E.Attempt = Origin.Attempt;
			E.Step = Origin.Step;
		}
		// A preflight rejection happens before the bus allocates a publication.
		if (Owner && E.Stage == TEXT("Action") && E.Origin.Channel.IsEmpty())
		{
			E.Origin.Channel = EFGameplayActions::Channel.GetTag().ToString();
			E.Origin.PayloadType = FEFGameplayAction::StaticStruct()->GetName();
			E.Origin.OwnerModule = TEXT("ExtendedFoundation");
		}
		if (!Owner) E.Origin.Scope = TEXT("Process");
		if (E.Origin.Player.IsEmpty()) E.Origin.Player = PlayerScope(Owner, Context);
		if (E.Origin.Player.IsEmpty() && Source != Context) E.Origin.Player = PlayerScope(Owner, Source);
		if (E.Origin.PublisherClass.IsEmpty() && IsValid(Source))
			E.Origin.PublisherClass = Source->GetClass()->GetName().Left(1024);
		if (E.Stage != TEXT("Bus")) E.Origin.Delivered = INDEX_NONE;
		OnRecord().Broadcast(Owner, E);
	}

	void Describe(const UObject* Context, uint64 Id, const FEFGameplayAction& Action, const UObject* Source,
		EEFTraceOutcome Outcome, const TCHAR* Reason)
	{
		if (!Id) return;
		const AActor* Actor = IsValid(Action.Instigator.Get()) ? Action.Instigator.Get() : nullptr;
		Record(Context, Id, TEXT("Action"), Outcome, FString::Printf(
			TEXT("%s  %s  Authority=%s  Amount=%g  Sequence=%s"),
			*Action.ActionTag.ToString(), Reason, Actor && Actor->HasAuthority() ? TEXT("yes") : TEXT("no"),
			Action.Magnitude, *LexToString(Action.Sequence)), IsValid(Source) ? Source : Actor);
	}

	FDispatch::FDispatch(const UObject* Context, const FEFGameplayAction* Action, const UObject* Source,
		const FGameplayTag& Channel, const UScriptStruct* Payload, FName Module, int64 Publication, int64 ParentPublication)
	{
		Parent = MoveTemp(Private::Active);
		Id = NewId();
		const auto* Owner = Private::OwnerOf(Context);
		// The parent scope also covers an async reply. Never infer ownership from the current PIE window.
		const bool bRelated = Owner && Parent.Id && Parent.Game.Get() == Owner;
		auto& Current = Private::Active;
		Current = OriginOf(Owner, Id);
		auto& Meta = Current.Origin;
		if (bRelated)
		{
			Meta.ChainId = Parent.Origin.ChainId ? Parent.Origin.ChainId : Parent.Id;
			Current.Playtest = Parent.Playtest;
			Current.Attempt = Parent.Attempt;
			Current.Step = Parent.Step;
			Current.World = Parent.World;
			Current.NetMode = Parent.NetMode;
			if (!ParentPublication) ParentPublication = Parent.Origin.PublicationId;
		}
		Meta.PublicationId = Publication;
		Meta.ParentPublicationId = ParentPublication;
		Meta.Channel = Channel.IsValid() ? Channel.ToString().Left(1024) : FString();
		Meta.PayloadType = Payload ? Payload->GetName().Left(1024) : FString();
		Meta.OwnerModule = Module.IsNone() ? FString() : Module.ToString().Left(128);
		const UObject* Instigator = Action ? Action->Instigator.Get() : nullptr;
		const UObject* Publisher = IsValid(Source) ? Source : Instigator;
		Meta.Player = PlayerScope(Owner, IsValid(Instigator) ? Instigator : Publisher);
		if (Meta.Player.IsEmpty() && bRelated) Meta.Player = Parent.Origin.Player;
		if (IsValid(Publisher)) Meta.PublisherClass = Publisher->GetClass()->GetName().Left(1024);
		if (Action) Describe(Context, Id, *Action, Source, EEFTraceOutcome::Info, TEXT("Dispatch"));
	}

	void FDispatch::SetDelivered(int32 Count)
	{
		check(Private::Active.Id == Id);
		Private::Active.Origin.Delivered = Count;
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
			const auto& Meta = E.Origin;
			if (Meta.ChainId)
			{
				// v1 readers ignore these optional fields. Keep 64-bit identities lossless.
				Writer->WriteValue(TEXT("originVersion"), 1);
				Writer->WriteValue(TEXT("chainId"), LexToString(Meta.ChainId));
				Writer->WriteValue(TEXT("publicationId"), LexToString(Meta.PublicationId));
				Writer->WriteValue(TEXT("parentPublicationId"), LexToString(Meta.ParentPublicationId));
				Writer->WriteValue(TEXT("scope"), Meta.Scope);
				Writer->WriteValue(TEXT("instance"), Meta.Instance);
				Writer->WriteValue(TEXT("player"), Meta.Player);
				Writer->WriteValue(TEXT("channel"), Meta.Channel);
				Writer->WriteValue(TEXT("ownerModule"), Meta.OwnerModule);
				Writer->WriteValue(TEXT("publisherClass"), Meta.PublisherClass);
				Writer->WriteValue(TEXT("payloadType"), Meta.PayloadType);
				if (Meta.Delivered != INDEX_NONE) Writer->WriteValue(TEXT("delivered"), Meta.Delivered);
			}
			if (E.Operation)
			{
				Writer->WriteValue(TEXT("operation"), LexToString(E.Operation));
				Writer->WriteValue(TEXT("elapsedMs"), E.ElapsedMs);
			}
			Writer->WriteValue(TEXT("time"), E.Time);
			Writer->WriteValue(TEXT("world"), E.World);
			Writer->WriteValue(TEXT("netMode"), E.NetMode);
			Writer->WriteValue(TEXT("context"), Meta.ChainId ? E.Context : FString());
			Writer->WriteValue(TEXT("stage"), E.Stage);
			Writer->WriteValue(TEXT("outcome"), FString(Label(E.Outcome)));
			Writer->WriteValue(TEXT("detail"), ObservationDetail(E.Stage, E.Detail));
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

	FString ToBoundedJson(TArray<FEFGameplayTraceEntry> Entries, int32& Dropped)
	{
		// Bound work before encoding. A worst-case row may expand considerably under UTF-8 and JSON escaping.
		auto Discard = [&](int32 Count)
		{
			Entries.RemoveAt(0, Count, EAllowShrinking::No);
			Dropped = Dropped > MAX_int32 - Count ? MAX_int32 : Dropped + Count;
		};
		if (Entries.Num() > MaxRows) Discard(Entries.Num() - MaxRows);
		for (;;)
		{
			FString Json = ToJson(Entries, Dropped);
			if (FTCHARToUTF8(*Json).Length() <= MaxFileBytes) return Json;
			Discard(FMath::Max(1, Entries.Num() / 2));
		}
	}

	bool FromJson(const FString& Json, TArray<FEFGameplayTraceEntry>& Entries, int32& Dropped)
	{
		if (Json.IsEmpty() || Json.Len() > MaxFileBytes || FTCHARToUTF8(*Json).Length() > MaxFileBytes) return false;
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
			E.Origin.Scope = TEXT("Game"); // Legacy v1 recordings only carried game observations.
			if (Obj->HasField(TEXT("originVersion")))
			{
				auto& Meta = E.Origin;
				int32 OriginVersion = 0;
				auto ReadId = [&Read](const TCHAR* Key, auto& Number)
				{
					FString Text;
					return Read(Key, Text, 20) && LexTryParseString(Number, *Text) && LexToString(Number) == Text;
				};
				if (!ReadInt(*Obj, TEXT("originVersion"), OriginVersion) || OriginVersion != 1 ||
					!ReadId(TEXT("chainId"), Meta.ChainId) || !Meta.ChainId ||
					!ReadId(TEXT("publicationId"), Meta.PublicationId) || Meta.PublicationId < 0 ||
					!ReadId(TEXT("parentPublicationId"), Meta.ParentPublicationId) || Meta.ParentPublicationId < 0 ||
					!Read(TEXT("scope"), Meta.Scope, 16) ||
					(Meta.Scope != TEXT("Game") && Meta.Scope != TEXT("Editor") && Meta.Scope != TEXT("Process")) ||
					!Read(TEXT("instance"), Meta.Instance, 32) || !Read(TEXT("player"), Meta.Player, 32) ||
					!Read(TEXT("channel"), Meta.Channel, 1024) || !Read(TEXT("ownerModule"), Meta.OwnerModule, 128) ||
					!Read(TEXT("publisherClass"), Meta.PublisherClass, 1024) || !Read(TEXT("payloadType"), Meta.PayloadType, 1024) ||
					(Obj->HasField(TEXT("delivered")) && !ReadInt(*Obj, TEXT("delivered"), Meta.Delivered))) return false;
			}
			else if (Obj->HasField(TEXT("chainId")) || Obj->HasField(TEXT("publicationId")) || Obj->HasField(TEXT("scope"))) return false;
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
