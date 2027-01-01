// Copyright Moon Punch Games. All Rights Reserved.

#include "Analytics/EFAnalyticsSubsystem.h"

#include "Analytics/EFAnalyticsSettings.h"
#include "EFAnalyticsSinks.h"
#include "Dom/JsonObject.h"
#include "ExtendedFoundationModule.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "JsonObjectConverter.h"
#include "Messages/EFMessageCatalog.h"
#include "Misc/App.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Status/EFServiceStatus.h"
#include "Subsystems/EFSubsystems.h"
#include "UObject/UnrealType.h"

namespace EFAnalyticsMessages
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(ConsentChanged, "Extended.Analytics.ConsentChanged", "Local consent policy changed. No data or forwarding.");
}

namespace EFAnalyticsPrivate
{
	constexpr int32 MaxRecentEvents = 100;
	constexpr int32 MaxEventNameLength = 128;

	int32 LogEvents = 0;
	FAutoConsoleVariableRef CVarLogEvents(
		TEXT("Extended.Analytics.Log"),
		LogEvents,
		TEXT("1 logs every analytics event as it is recorded, whether or not it is sent anywhere."));

	const TCHAR* ConsentToString(EEFAnalyticsConsent Consent)
	{
		switch (Consent)
		{
		case EEFAnalyticsConsent::Granted: return TEXT("Granted");
		case EEFAnalyticsConsent::Denied:  return TEXT("Denied");
		default:                           return TEXT("Unknown");
		}
	}

	/** A JSON value as one attribute: text as is, whole numbers without a fraction, objects and arrays as JSON. */
	FString JsonValueToAttribute(const TSharedPtr<FJsonValue>& Value)
	{
		if (!Value.IsValid())
		{
			return FString();
		}
		switch (Value->Type)
		{
		case EJson::String:
			return Value->AsString();
		case EJson::Boolean:
			return Value->AsBool() ? TEXT("true") : TEXT("false");
		case EJson::Number:
		{
			const double Number = Value->AsNumber();
			const double Rounded = FMath::RoundToDouble(Number);
			if (Number == Rounded && FMath::Abs(Number) < 9007199254740992.0)
			{
				return LexToString(static_cast<int64>(Rounded));
			}
			return FString::SanitizeFloat(Number);
		}
		case EJson::Object:
		case EJson::Array:
		{
			FString Text;
			const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
			FJsonSerializer::Serialize(Value, FString(), Writer);
			return Text;
		}
		default:
			return FString();
		}
	}

	template <typename TElement>
	void TrimOldest(TArray<TElement>& Array, int32 MaxCount)
	{
		if (MaxCount >= 0 && Array.Num() > MaxCount)
		{
			Array.RemoveAt(0, Array.Num() - MaxCount);
		}
	}
}

UEFAnalyticsSubsystem* UEFAnalyticsSubsystem::Get(const UObject* WorldContextObject)
{
	return EF::GetGameInstanceSubsystem<UEFAnalyticsSubsystem>(WorldContextObject);
}

FString UEFAnalyticsSubsystem::GetConsentFilePath()
{
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("ExtendedAnalytics"), TEXT("Consent.txt"));
}

void UEFAnalyticsSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UEFMessageSubsystem>();

	const UEFAnalyticsSettings* Settings = UEFAnalyticsSettings::Get();
	Consent = Settings->bRequireConsent ? EEFAnalyticsConsent::Unknown : EEFAnalyticsConsent::Granted;
	LoadConsent();

	SessionId = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphensLower);
	if (Settings->bIncludeBuildAttributes)
	{
		GlobalAttributes.Add(TEXT("project"), FApp::GetProjectName());
		GlobalAttributes.Add(TEXT("build"), FApp::GetBuildVersion());
		GlobalAttributes.Add(TEXT("config"), LexToString(FApp::GetBuildConfiguration()));
		GlobalAttributes.Add(TEXT("platform"), FPlatformProperties::IniPlatformName());
		GlobalAttributes.Add(TEXT("engine"), FEngineVersion::Current().ToString(EVersionComponent::Patch));
	}

	CreateBuiltInSinks();
	BindForwardedMessages();

	FlushTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UEFAnalyticsSubsystem::TickFlush),
		FMath::Max(Settings->FlushIntervalSeconds, 0.5f));

	TWeakObjectPtr<UEFAnalyticsSubsystem> WeakThis(this);
	StatusHandle = FEFServiceStatusRegistry::Register(TEXT("Analytics"), [WeakThis]
	{
		FEFServiceStatus Status;
		const UEFAnalyticsSubsystem* This = WeakThis.Get();
		if (!This || !UEFAnalyticsSettings::Get()->bEnabled)
		{
			Status.State = EEFServiceState::Unavailable;
			Status.Summary = TEXT("disabled");
			return Status;
		}

		const int32 SinkCount = This->Sinks.Num();
		Status.State = SinkCount == 0 ? EEFServiceState::NotConfigured
			: This->IsCollecting() ? EEFServiceState::Ready : EEFServiceState::Degraded;
		Status.Summary = FString::Printf(TEXT("consent %s, %d sink(s), %d event(s) pending"),
			EFAnalyticsPrivate::ConsentToString(This->Consent), SinkCount, This->GetPendingEventCount());
		for (const FSinkEntry& Entry : This->Sinks)
		{
			if (Entry.Sink.IsValid())
			{
				const FString Description = Entry.Sink->DescribeStatus();
				Status.Details.Add(Entry.Sink->GetSinkName().ToString(), FString::Printf(TEXT("%s%s%s"),
					Entry.Sink->IsReady() ? TEXT("ready") : TEXT("not ready"),
					Entry.Waiting.Num() ? *FString::Printf(TEXT(", %d waiting"), Entry.Waiting.Num()) : TEXT(""),
					Description.IsEmpty() ? TEXT("") : *(TEXT("; ") + Description)));
			}
		}
		return Status;
	});

	StartSession();
}

void UEFAnalyticsSubsystem::Deinitialize()
{
	EndSession();

	FEFServiceStatusRegistry::Unregister(StatusHandle);
	StatusHandle = 0;
	if (FlushTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(FlushTickerHandle);
		FlushTickerHandle.Reset();
	}
	for (FEFMessageListenerHandle& Handle : ForwardedMessageHandles)
	{
		Handle.Unregister();
	}
	ForwardedMessageHandles.Reset();
	ForwardedMessageRoots.Reset();
	Sinks.Reset();
	Super::Deinitialize();
}

// Session

void UEFAnalyticsSubsystem::StartSession()
{
	bSessionActive = true;
	SessionStartSeconds = FPlatformTime::Seconds();
	SessionStartUtc = FDateTime::UtcNow();
	if (UEFAnalyticsSettings::Get()->bRecordSessionEvents)
	{
		RecordEvent(TEXT("session_start"), TMap<FString, FString>());
	}
}

void UEFAnalyticsSubsystem::EndSession()
{
	if (!bSessionActive)
	{
		return;
	}
	bSessionActive = false;

	if (UEFAnalyticsSettings::Get()->bRecordSessionEvents)
	{
		TMap<FString, FString> Attributes;
		Attributes.Add(TEXT("durationSeconds"), LexToString(FMath::RoundToInt64(FPlatformTime::Seconds() - SessionStartSeconds)));
		RecordEvent(TEXT("session_end"), Attributes);
	}

	const int32 AwaitingCount = AwaitingConsent.Num();
	if (AwaitingCount > 0)
	{
		UE_LOG(LogExtendedFoundation, Log, TEXT("Analytics: %d event(s) recorded without a consent decision were not sent."), AwaitingCount);
		AwaitingConsent.Reset();
	}
	DeliverBatch(/*bShuttingDown*/ true);
}

// Sinks

void UEFAnalyticsSubsystem::CreateBuiltInSinks()
{
	const UEFAnalyticsSettings* Settings = UEFAnalyticsSettings::Get();

	if (Settings->bLogSink)
	{
		AddSink(MakeShared<FEFAnalyticsLogSink>());
	}

	if (Settings->bFileSink)
	{
		const FString Folder = FPaths::Combine(FPaths::ProjectSavedDir(), Settings->FileSinkFolder.IsEmpty() ? FString(TEXT("Analytics")) : Settings->FileSinkFolder);
		const FString FileName = FString::Printf(TEXT("%s_%s.jsonl"), *FDateTime::UtcNow().ToString(TEXT("%Y%m%d-%H%M%S")), *SessionId.Left(8));
		AddSink(MakeShared<FEFAnalyticsFileSink>(FPaths::Combine(Folder, FileName)));
	}

	if (!Settings->HttpEndpoint.IsEmpty())
	{
		FEFAnalyticsHttpSink::FConfig Config;
		Config.Endpoint = Settings->HttpEndpoint;
		Config.Headers = Settings->HttpHeaders;
		Config.TimeoutSeconds = Settings->HttpTimeoutSeconds;
		Config.MaxRetries = Settings->HttpMaxRetries;
		Config.bPersistUnsent = Settings->bPersistUnsentHttpBatches;
		Config.MaxPersistedBatches = Settings->MaxPersistedHttpBatches;
		Config.PendingFolder = FEFAnalyticsHttpSink::GetDefaultPendingFolder();

		const TSharedRef<FEFAnalyticsHttpSink> HttpSink = MakeShared<FEFAnalyticsHttpSink>(Config);
		AddSink(HttpSink);
		// A sink AddSink refused (DisabledSinks) dies here; resending through it would post the saved
		// batches on every run and never delete them, since its answers are dropped.
		if (IsCollecting() && !IsSinkDisabled(HttpSink->GetSinkName()))
		{
			HttpSink->ResendPersisted();
		}
	}
}

bool UEFAnalyticsSubsystem::IsSinkDisabled(FName SinkName) const
{
	return UEFAnalyticsSettings::Get()->DisabledSinks.Contains(SinkName);
}

void UEFAnalyticsSubsystem::AddSink(TSharedRef<IEFAnalyticsSink> Sink)
{
	const FName SinkName = Sink->GetSinkName();
	if (IsSinkDisabled(SinkName))
	{
		UE_LOG(LogExtendedFoundation, Log, TEXT("Analytics: sink %s is listed in DisabledSinks; it is not used."), *SinkName.ToString());
		return;
	}

	RemoveSink(SinkName);
	FSinkEntry& Entry = Sinks.AddDefaulted_GetRef();
	Entry.Sink = Sink;
	UE_LOG(LogExtendedFoundation, Log, TEXT("Analytics: sink %s added."), *SinkName.ToString());
}

void UEFAnalyticsSubsystem::RemoveSink(FName SinkName)
{
	Sinks.RemoveAll([SinkName](const FSinkEntry& Entry) { return !Entry.Sink.IsValid() || Entry.Sink->GetSinkName() == SinkName; });
}

bool UEFAnalyticsSubsystem::HasSink(FName SinkName, const IEFAnalyticsSink* Expected) const
{
	for (const FSinkEntry& Entry : Sinks)
	{
		if (Entry.Sink.IsValid() && (!Expected || Entry.Sink.Get() == Expected) && Entry.Sink->GetSinkName() == SinkName)
		{
			return true;
		}
	}
	return false;
}

TArray<TSharedRef<IEFAnalyticsSink>> UEFAnalyticsSubsystem::GetSinks() const
{
	TArray<TSharedRef<IEFAnalyticsSink>> Result;
	for (const FSinkEntry& Entry : Sinks)
	{
		if (Entry.Sink.IsValid())
		{
			Result.Add(Entry.Sink.ToSharedRef());
		}
	}
	return Result;
}

int32 UEFAnalyticsSubsystem::GetPendingEventCount() const
{
	int32 Count = Batch.Num() + AwaitingConsent.Num();
	for (const FSinkEntry& Entry : Sinks)
	{
		Count += Entry.Waiting.Num();
	}
	return Count;
}

// Recording

void UEFAnalyticsSubsystem::RecordEvent(const FString& Name, const TMap<FString, FString>& Attributes)
{
	FString TrimmedName = Name.TrimStartAndEnd();
	if (TrimmedName.IsEmpty())
	{
		UE_LOG(LogExtendedFoundation, Warning, TEXT("Analytics: an event without a name was ignored."));
		return;
	}
	if (TrimmedName.Len() > EFAnalyticsPrivate::MaxEventNameLength)
	{
		TrimmedName.LeftInline(EFAnalyticsPrivate::MaxEventNameLength);
	}

	FEFAnalyticsEvent Event;
	Event.Name = MoveTemp(TrimmedName);
	Event.Attributes = GlobalAttributes;
	Event.Attributes.Append(Attributes);
	Event.TimestampUtc = FDateTime::UtcNow();
	Event.SessionId = SessionId;
	Event.UserId = UserId;
	Event.Sequence = NextSequence++;
	Enqueue(MoveTemp(Event));
}

void UEFAnalyticsSubsystem::RecordStructEvent(const FString& Name, const UScriptStruct* Struct, const void* StructData)
{
	TMap<FString, FString> Attributes;
	if (Struct && StructData)
	{
		const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
		if (FJsonObjectConverter::UStructToJsonObject(Struct, StructData, Json))
		{
			for (const auto& Pair : Json->Values)
			{
				Attributes.Add(FString(Pair.Key), EFAnalyticsPrivate::JsonValueToAttribute(Pair.Value));
			}
		}
	}
	RecordEvent(Name, Attributes);
}

void UEFAnalyticsSubsystem::Enqueue(FEFAnalyticsEvent&& Event)
{
	RecentEvents.Add(Event);
	EFAnalyticsPrivate::TrimOldest(RecentEvents, EFAnalyticsPrivate::MaxRecentEvents);
	if (EFAnalyticsPrivate::LogEvents != 0)
	{
		UE_LOG(LogExtendedFoundation, Display, TEXT("Analytics #%lld %s (%d attribute(s))"), Event.Sequence, *Event.Name, Event.Attributes.Num());
	}
	// A listener may deny and re-grant consent synchronously. Never resurrect the in-flight row.
	const uint64 Revision = DeliveryRevision;
	const bool bBlocked = !UEFAnalyticsSettings::Get()->bEnabled || Consent == EEFAnalyticsConsent::Denied;
	{
		TGuardValue<bool> Guard(bEmittingAnalytics, true);
		OnEventRecorded.Broadcast(Event);
	}

	const UEFAnalyticsSettings* Settings = UEFAnalyticsSettings::Get();
	if (bBlocked || Revision != DeliveryRevision || !Settings->bEnabled || Consent == EEFAnalyticsConsent::Denied)
	{
		return;
	}
	if (Settings->bRequireConsent && Consent == EEFAnalyticsConsent::Unknown)
	{
		AwaitingConsent.Add(MoveTemp(Event));
		EFAnalyticsPrivate::TrimOldest(AwaitingConsent, Settings->MaxEventsAwaitingConsent);
		return;
	}

	Batch.Add(MoveTemp(Event));
	if (Batch.Num() >= FMath::Max(Settings->MaxBatchSize, 1))
	{
		DeliverBatch(false);
	}
}

void UEFAnalyticsSubsystem::InvalidateCapture()
{
	if (!bInvalidatingCapture)
	{
		TGuardValue<bool> Guard(bInvalidatingCapture, true);
		OnCaptureInvalidated.Broadcast();
	}
}

bool UEFAnalyticsSubsystem::CanDeliver(uint64 Revision)
{
	if (Revision != DeliveryRevision) return false;
	if (!UEFAnalyticsSettings::Get()->bEnabled)
	{
		// A project toggle closes admission. Leave independently persisted sink data alone.
		++DeliveryRevision;
		Batch.Reset();
		AwaitingConsent.Reset();
		for (FSinkEntry& Entry : Sinks) Entry.Waiting.Reset();
		InvalidateCapture();
		return false;
	}
	return IsCollecting();
}

void UEFAnalyticsSubsystem::Flush()
{
	TGuardValue<bool> Guard(bEmittingAnalytics, true);
	const uint64 Revision = DeliveryRevision;
	DeliverBatch(false);
	if (!CanDeliver(Revision)) return;
	for (const auto& Sink : GetSinks())
	{
		if (!CanDeliver(Revision)) break;
		const FName Name = Sink->GetSinkName();
		if (HasSink(Name, &Sink.Get()) && Sink->IsReady() && CanDeliver(Revision) && HasSink(Name, &Sink.Get()))
		{
			Sink->Flush(false);
		}
	}
}

bool UEFAnalyticsSubsystem::TickFlush(float DeltaTime)
{
	DeliverBatch(false);
	return true;
}

void UEFAnalyticsSubsystem::DeliverBatch(bool bShuttingDown)
{
	TGuardValue<bool> Guard(bEmittingAnalytics, true);
	const uint64 Revision = DeliveryRevision;
	if (!CanDeliver(Revision)) return;
	TArray<FEFAnalyticsEvent> ToSend = MoveTemp(Batch);
	Batch.Reset();

	// Snapshot strong references. A callback may remove or replace any registration.
	for (const auto& Sink : GetSinks())
	{
		if (!CanDeliver(Revision)) break;
		DeliverToSink(Sink, ToSend, bShuttingDown, Revision);
	}
}

void UEFAnalyticsSubsystem::DeliverToSink(const TSharedRef<IEFAnalyticsSink>& Sink,
	const TArray<FEFAnalyticsEvent>& NewEvents, bool bShuttingDown, uint64 Revision)
{
	const FName Name = Sink->GetSinkName();
	if (!HasSink(Name, &Sink.Get())) return;
	const bool bReady = Sink->IsReady();
	if (!CanDeliver(Revision)) return;

	// Never hold a reference into Sinks across a virtual call.
	FSinkEntry* Entry = Sinks.FindByPredicate([&Sink](const FSinkEntry& Item) { return Item.Sink.Get() == &Sink.Get(); });
	if (!Entry) return;
	const UEFAnalyticsSettings* Settings = UEFAnalyticsSettings::Get();
	if (!bReady)
	{
		Entry->Waiting.Append(NewEvents);
		const int32 Overflow = Entry->Waiting.Num() - FMath::Max(Settings->MaxEventsWaitingPerSink, 0);
		if (Overflow > 0)
		{
			UE_LOG(LogExtendedFoundation, Warning, TEXT("Analytics: sink %s is not ready; dropped its %d oldest waiting event(s)."), *Name.ToString(), Overflow);
			EFAnalyticsPrivate::TrimOldest(Entry->Waiting, FMath::Max(Settings->MaxEventsWaitingPerSink, 0));
		}
		if (bShuttingDown && Entry->Waiting.Num() > 0)
		{
			UE_LOG(LogExtendedFoundation, Log, TEXT("Analytics: sink %s never became ready; %d event(s) were not sent."), *Name.ToString(), Entry->Waiting.Num());
		}
		return;
	}

	TArray<FEFAnalyticsEvent> All = MoveTemp(Entry->Waiting);
	Entry->Waiting.Reset();
	All.Append(NewEvents);

	const int32 BatchSize = FMath::Max(Settings->MaxBatchSize, 1);
	for (int32 Start = 0; Start < All.Num(); Start += BatchSize)
	{
		if (!CanDeliver(Revision) || !HasSink(Name, &Sink.Get())) return;
		const TArray<FEFAnalyticsEvent> Chunk(All.GetData() + Start, FMath::Min(BatchSize, All.Num() - Start));
		Sink->SendEvents(Chunk);
	}

	if (bShuttingDown && CanDeliver(Revision) && HasSink(Name, &Sink.Get()))
	{
		Sink->Flush(true);
	}
}

// Consent

bool UEFAnalyticsSubsystem::IsCollecting() const
{
	const UEFAnalyticsSettings* Settings = UEFAnalyticsSettings::Get();
	return Settings->bEnabled && Consent != EEFAnalyticsConsent::Denied && (!Settings->bRequireConsent || Consent == EEFAnalyticsConsent::Granted);
}

void UEFAnalyticsSubsystem::SetConsent(EEFAnalyticsConsent NewConsent)
{
	if (NewConsent == Consent)
	{
		return;
	}
	const uint64 Revision = ++ConsentRevision;
	Consent = NewConsent;
	UE_LOG(LogExtendedFoundation, Log, TEXT("Analytics: consent is now %s."), EFAnalyticsPrivate::ConsentToString(Consent));

	if (Consent != EEFAnalyticsConsent::Granted)
	{
		// A detached batch can outlive a nested revoke/grant pair. Invalidate that delivery
		// even if a subsequent permission check would see Granted again.
		if (Consent == EEFAnalyticsConsent::Denied || UEFAnalyticsSettings::Get()->bRequireConsent)
		{
			++DeliveryRevision;
		}
		if (Consent == EEFAnalyticsConsent::Denied)
		{
			AwaitingConsent.Reset();
			Batch.Reset();
			for (FSinkEntry& Entry : Sinks) Entry.Waiting.Reset();
			// Close existing scopes before a sink can re-grant from DiscardPending. Keep the
			// original registrations alive even if an invalidation listener replaces one.
			const auto ToDiscard = GetSinks();
			InvalidateCapture();
			TGuardValue<bool> Guard(bInvalidatingCapture, true);
			for (const auto& Sink : ToDiscard) Sink->DiscardPending();
		}
		else
		{
			InvalidateCapture();
		}
	}
	else if (AwaitingConsent.Num() > 0)
	{
		Batch.Append(MoveTemp(AwaitingConsent));
		AwaitingConsent.Reset();
		DeliverBatch(false);
	}

	// A sink may have changed the decision while discarding or delivering its queue.
	if (Revision != ConsentRevision) return;
	SaveConsent();
	OnConsentChanged.Broadcast(Consent);
	if (Revision != ConsentRevision) return;
	if (auto* Bus = UEFMessageSubsystem::Get(this))
		Bus->PublishFrom(this, EFAnalyticsMessages::ConsentChanged, FInstancedStruct());
}

void UEFAnalyticsSubsystem::LoadConsent()
{
	if (!UEFAnalyticsSettings::Get()->bRememberConsent)
	{
		return;
	}
	FString Saved;
	if (FFileHelper::LoadFileToString(Saved, *GetConsentFilePath()))
	{
		Saved.TrimStartAndEndInline();
		if (Saved.Equals(TEXT("Granted"), ESearchCase::IgnoreCase))
		{
			Consent = EEFAnalyticsConsent::Granted;
		}
		else if (Saved.Equals(TEXT("Denied"), ESearchCase::IgnoreCase))
		{
			Consent = EEFAnalyticsConsent::Denied;
		}
	}
}

void UEFAnalyticsSubsystem::SaveConsent() const
{
	if (!UEFAnalyticsSettings::Get()->bRememberConsent)
	{
		return;
	}
	if (Consent == EEFAnalyticsConsent::Unknown)
	{
		IFileManager::Get().Delete(*GetConsentFilePath(), false, true, true);
		return;
	}
	FFileHelper::SaveStringToFile(FString(EFAnalyticsPrivate::ConsentToString(Consent)), *GetConsentFilePath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

// Attributes

void UEFAnalyticsSubsystem::SetUserId(const FString& InUserId)
{
	if (MatchesUserId(InUserId)) return;
	UserId = InUserId;
	// Keep the session, queues and other destinations intact. Only local account-bound
	// scopes need to be closed, including a switch away and back with no event in between.
	InvalidateCapture();
}

bool UEFAnalyticsSubsystem::MatchesUserId(const FString& ExpectedUserId) const
{
	return ExpectedUserId.Len() == UserId.Len() &&
		FMemory::Memcmp(*UserId, *ExpectedUserId, UserId.Len() * sizeof(TCHAR)) == 0;
}

void UEFAnalyticsSubsystem::SetGlobalAttribute(const FString& Key, const FString& Value)
{
	if (Key.IsEmpty())
	{
		return;
	}
	if (Value.IsEmpty())
	{
		GlobalAttributes.Remove(Key);
	}
	else
	{
		GlobalAttributes.Add(Key, Value);
	}
}

// Message forwarding

bool UEFAnalyticsSubsystem::IsMessageForwarded(FGameplayTag Channel) const
{
	return Channel != EFAnalyticsMessages::ConsentChanged.GetTag() &&
		ForwardedMessageRoots.ContainsByPredicate([Channel](FGameplayTag Root) { return Channel.MatchesTag(Root); });
}

void UEFAnalyticsSubsystem::BindForwardedMessages()
{
	UEFMessageSubsystem* Messages = GetGameInstance() ? GetGameInstance()->GetSubsystem<UEFMessageSubsystem>() : nullptr;
	if (!Messages)
	{
		return;
	}

	// Collapse the subscriptions, never the events. Adding a parent after a child must work too.
	for (FGameplayTag Channel : UEFAnalyticsSettings::Get()->ForwardedMessageChannels)
	{
		if (!Channel.IsValid() || Channel == EFAnalyticsMessages::ConsentChanged.GetTag() || IsMessageForwarded(Channel)) continue;
		ForwardedMessageRoots.RemoveAll([Channel](FGameplayTag Root) { return Root.MatchesTag(Channel); });
		ForwardedMessageRoots.Add(Channel);
	}

	TWeakObjectPtr<UEFAnalyticsSubsystem> WeakThis(this);
	for (FGameplayTag Channel : ForwardedMessageRoots)
	{
		ForwardedMessageHandles.Add(Messages->RegisterListener(Channel, [WeakThis](FGameplayTag ActualChannel, const FInstancedStruct& Payload)
		{
			if (UEFAnalyticsSubsystem* This = WeakThis.Get())
			{
				This->HandleForwardedMessage(ActualChannel, Payload);
			}
		}, EEFMessageMatch::PartialMatch, nullptr, this));
	}
}

void UEFAnalyticsSubsystem::HandleForwardedMessage(FGameplayTag Channel, const FInstancedStruct& Payload)
{
	// An ancestor subscription must never export a permission change.
	if (Channel == EFAnalyticsMessages::ConsentChanged.GetTag()) return;
	// An observer or a sink can synchronously post diagnostic messages. Never feed these back.
	if (bEmittingAnalytics) return;
	TGuardValue<bool> Guard(bEmittingAnalytics, true);
	const FEFMessageContract* Contract = EFMessages::Find(Channel.GetTagName());
	// An earlier listener can unload a provider during this dispatch. Its registered message
	// must never fall through to unrestricted project conversion after the contract disappears.
	const auto* Bus = UEFMessageSubsystem::Get(this);
	const auto* Publication = Bus ? Bus->GetCurrentMessage() : nullptr;
	if (!Publication || Publication->OwnerModule != (Contract ? Contract->Owner : NAME_None)) return;
	if (!Contract)
	{
		// Projects that opted in before the catalog keep their original conversion.
		RecordStructEvent(Channel.ToString(), Payload.GetScriptStruct(), Payload.GetMemory());
		return;
	}

	// Project only the declared fields, before conversion. Serializing the whole struct first
	// would visit object references and private nested values, even for a name-only channel.
	TMap<FString, FString> Attributes;
	if (Payload.IsValid() && Contract->Resolve && !Contract->AnalyticsFields.IsEmpty())
	{
		const UScriptStruct* Type = Contract->Resolve();
		if (!Type || !Payload.GetScriptStruct()->IsChildOf(Type)) return;
		for (FName Field : Contract->AnalyticsFields)
		{
			FProperty* Property = FindFProperty<FProperty>(Type, Field);
			if (!Property || Property->ArrayDim != 1) continue;
			const void* Value = Property->ContainerPtrToValuePtr<void>(Payload.GetMemory());
			const FString Key = FJsonObjectConverter::StandardizeCase(Property->GetName());
			if (const auto* Struct = CastField<FStructProperty>(Property))
			{
				if (Struct->Struct == FGameplayTag::StaticStruct())
				{
					Attributes.Add(Key, static_cast<const FGameplayTag*>(Value)->ToString());
				}
			}
			else if (CastField<FBoolProperty>(Property) || CastField<FNumericProperty>(Property) ||
				CastField<FEnumProperty>(Property) || CastField<FNameProperty>(Property) || CastField<FStrProperty>(Property))
			{
				const auto Json = FJsonObjectConverter::UPropertyToJsonValue(Property, Value, 0, 0);
				if (Json.IsValid()) Attributes.Add(Key, EFAnalyticsPrivate::JsonValueToAttribute(Json));
			}
		}
	}
	RecordEvent(Channel.ToString(), Attributes);
}
