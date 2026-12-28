// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "Components/ActorComponent.h"
#include "ESGBlueprint.h"
#include "ESGView.h"
#include "ESGIntentComponent.generated.h"

namespace ESG::Storage { struct FScope; }
namespace ESG::GuestRequests { struct FWindow; }

/** Only a named verb, an offered target and one bounded selection may cross the connection. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLRULES_API FESGIntent
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") FString Verb;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") FString Target;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") int32 Version = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") int32 Selection = 0;
	/** The state that the player looked at: Offer of the view, or without a view the revision of the whole scope.
	 * Zero together with View stands for what the open view shows when the intent is sent, queued or pinned. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") int64 OfferedRevision = 0;
	/** The question of the view that this decision follows from. It stands while the content is what the player saw,
	 * whatever else happened in the world, also after the window was closed or the player came back. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") FString View;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") FGuid RequestId;
	/** Preserve both fields with a saved intent. The host still selects the session, scope and issuer. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Gameplay") FGuid WorldId;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Gameplay") int64 Epoch = 0;
	/** Two restores of one save share world and epoch, never this. A decision of the other one is only looked up. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Gameplay") FGuid Timeline;
	bool IsValid() const;
};

/** What this client sees of one question. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLRULES_API FESGView
{
	GENERATED_BODY()
	/** False until the host has answered, and again when this player may not see it any more. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") bool Known = false;
	/** Counts the changes of this content since the view was opened. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") int64 Version = 0;
	/** Marks exactly this content. Put it into OfferedRevision of an intent that follows from the view. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") int64 Offer = 0;
	/** World time of the host when it looked, in microseconds. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") int64 WorldTimeUs = 0;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FESGData Data;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FESGViewChanged, const FString&, Question, const FESGView&, View);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FESGIntentReply, FGuid, RequestId, const FESGReceipt&, Receipt);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FESGIntentBinding, bool, Bound);

/**
 * Attach to the owning player controller. A project supplies authenticated scope,
 * intent allowlist, pricing and disclosure. No stored state or plan is replicated.
 * The client sends decisions and opens views. The host answers with receipts and with what this one player
 * may see. Works the same for a guest, a listening host and a single player.
 */
UCLASS(Blueprintable, ClassGroup=(Gameplay), meta=(BlueprintSpawnableComponent))
class EXTENDEDSQLRULES_API UESGIntentComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UESGIntentComponent();

	/** Optional native policy and listener. By default the Blueprint policy refuses every verb. */
	DECLARE_DELEGATE_RetVal_ThreeParams(FString, FBuildPlan, const FString&, const FString&, const FESGIntent&);
	DECLARE_DELEGATE_RetVal_ThreeParams(int32, FPublicAction, const FESGIntent&, const FString&, int32);
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAnswer, FGuid, const FESGReceipt&);
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnBinding, bool);
	FBuildPlan NativePolicy;
	FPublicAction NativePublicAction;
	DECLARE_DELEGATE_RetVal_TwoParams(FString, FPublicValues, const FESGIntent&, const struct FESGReceipt&);
	/** The same as GameplayPublicValues for a native host. The receipt holds the private reason and output. */
	FPublicValues NativePublicValues;
	FOnAnswer OnNativeReceipt;
	FOnBinding OnNativeBinding;

	/** Call after authentication and on every change of scope. An empty player revokes the binding. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay")
	bool BindGameplayPlayer(const FString& Profile, const FString& Scope, const FString& Player);

	/** Pin a new decision before saving it, from On Gameplay Binding on. An existing ticket is never rewritten on reconnect.
	 * False as long as nobody knows which restore of the world is played, for the player of the host perhaps a moment longer.
	 * A ticket without that mark would be carried out in another one. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Gameplay")
	bool PinGameplayIntent(UPARAM(ref) FESGIntent& Intent) const;

	/** Queue up to 16 decisions. Busy retries retain the original head. An uncertain outcome blocks successors until rebind. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Gameplay")
	bool QueueGameplayIntent(const FESGIntent& Intent);

	/** Retry with the same ID, inputs and offered revision. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Gameplay")
	bool SendGameplayIntent(const FESGIntent& Intent);

	/** Ask the host for a view and keep it current, for example {"ask":"quest_journal"}. It stays open when the player
	 * is bound again, for example to another scope, until it is closed. After a lost connection the player has a new
	 * controller and opens the views again. The first answer arrives later. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Gameplay")
	bool OpenGameplayView(const FString& Question);
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Gameplay")
	void CloseGameplayView(const FString& Question);
	/** The latest content on this client. False when the view is not open. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay")
	bool ReadGameplayView(const FString& Question, FESGView& View) const;
	/** Every change on this client, also when a view becomes unknown. */
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGViewChanged OnGameplayView;
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnView, const FString&, const FESGView&);
	FOnView OnNativeView;

	/** Host. Show this player a question of the host's choice, also one that a client may not open, until it is hidden
	 * or the player is bound anew. The answer is still limited to what the provider lets this player see. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay")
	bool ShowGameplayView(const FString& Question);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay")
	void HideGameplayView(const FString& Question);
	/** Host. Ask AllowGameplayView again for every view that the client has open, for example when the player has left
	 * the shop. A view that is not allowed any more becomes unknown. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay")
	void RecheckGameplayViews();

	/** Authority only. May this player's client open the question? By default every view that a feature made for players. */
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Gameplay")
	bool AllowGameplayView(const FString& Player, const FString& Scope, const FString& Question) const;
	/** Authority only. False for a verb whose plan checks everything itself, such as moving or a held button. Its
	 * decisions are then never refused because the state moved on. */
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Gameplay")
	bool GameplayNeedsOffer(const FESGIntent& Intent) const;

	/** Shortest time between two looks at the open views. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category="Gameplay", meta=(ClampMin="0.02")) float ViewInterval = 0.1f;

	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGIntentReply OnGameplayReceipt;
	/** Owning client has applied the new binding and cleared any old pending requests. */
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGIntentBinding OnGameplayBinding;

	/** Authority only. Return an empty string to reject. Recheck the target, verbs and ownership here. */
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Gameplay")
	FString BuildGameplayPlan(const FString& Player, const FString& Scope, const FESGIntent& Intent) const;
	/** Only return a public reason that this viewer may still see. The default never forwards private detail. */
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Gameplay")
	FString GameplayPublicReason(const FESGIntent& Intent, const FString& PrivateReason) const;
	/** Map a private one-based step to an authorized zero-based offer action. Return -1 for private. */
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Gameplay")
	int32 GameplayPublicAction(const FESGIntent& Intent, const FString& PrivateReason, int32 PrivateStep) const;
	/** The values that this player may read in the answer, as a JSON object of up to 4 KB such as {"gold":40}. The client
	 * puts them into a text of its own language. PrivateOutput is the stored answer of an accepted plan and empty for a
	 * refusal. Asked again for every repeated request. The default tells nothing. */
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Gameplay")
	FString GameplayPublicValues(const FESGIntent& Intent, bool Accepted, const FString& PrivateReason, const FString& PrivateOutput) const;
	void EndPlay(const EEndPlayReason::Type Reason) override;
private:
	UFUNCTION(Server, Reliable) void ServerIntent(FGuid Binding, const FESGIntent& Intent);
	UFUNCTION(Server, Reliable) void ServerView(FGuid Binding, int32 Id, const FString& Question);
	UFUNCTION(Client, Reliable) void ClientViewPart(FGuid Binding, int32 Total, int32 At, const TArray<uint8>& Part);
	UFUNCTION(Server, Reliable) void ServerViewSeen(FGuid Binding, int32 Parts);
	/** Host side of one open view. */
	struct FShown
	{
		int32 Id = 0, Look = 0;
		int64 Version = 0, LookedAt = -1;
		FString Key, Text;
		TSharedPtr<FJsonObject> Question, Content;
		bool bAnswered = false, bLive = false;
	};
	/** Client side. */
	struct FSeen
	{
		FString Key;
		FESGView View;
	};
	TArray<FShown> Shown;
	TMap<int32,FSeen> Seen;
	TArray<FString> Wanted;
	TSharedPtr<const ESG::Storage::FScope> ViewRows;
	TArray<TSharedPtr<FJsonValue>> ViewUpdates;
	/** Host: packed updates that wait for the connection. Client: the update that is arriving. */
	TArray<TArray<uint8>> Outgoing;
	TArray<uint8> ViewParts;
	FDelegateHandle ViewPulse;
	double NextLook = 0, NextLiveLook = 0, OpeningsAt = 0, Openings = 0;
	int64 ViewWatch = 0;
	int32 NextViewId = 0, NextShownId = 0, LookPass = 0, ViewChars = 0, OutgoingAt = 0, PartsSent = 0, PartsSeen = 0, PartsReceived = 0;
	bool bViewsDue = false, bViewsReading = false, bLiveLook = false;
	bool HostShows(const FString& Key) const;
	void DecideIntent(FGuid Binding, const FESGIntent& Intent, TSharedRef<ESG::GuestRequests::FWindow> Window, FGuid Timeline);
	void Permit(FShown& View);
	void FlushViews();
	void ApplyViews(const FJsonObject& Pass);
	void WatchViews();
	void UnwatchViews();
	void PumpViews();
	void LookAt(FShown& View);
	void SendViews();
	void AskForView(const FString& Key);
	void Publish(const FString& Key, const FESGView& View);
	UFUNCTION(Client, Reliable) void ClientBound(FGuid Binding, FGuid WorldId, int64 Epoch, FGuid Timeline);
	UFUNCTION(Client, Reliable) void ClientAnswer(FGuid Binding, FGuid RequestId, const FESGReceipt& Result);
	FString ProfileId, StateScope, Issuer;
	void ClearLane();
	void PumpLane();
	bool Dispatch(const FESGIntent& Intent);
	/** Give a new decision the world of this binding. */
	bool Address(FESGIntent& Intent) const;
	FGuid Current, BoundWorld, BoundTimeline;
	/** On the host: how often a decision has found the scope full. After about five seconds it is refused for good. */
	static constexpr int32 MaxCramped = 8;
	TMap<FGuid,int32> Cramped;
	int64 BoundEpoch = 0;
	TArray<FESGIntent> Lane;
	FTimerHandle Backoff;
	int32 BusyCount = 0;
	bool bBlocked = false;
	TSet<FGuid> Pending;
	TWeakPtr<class FESQLSession> BoundSession;
};
