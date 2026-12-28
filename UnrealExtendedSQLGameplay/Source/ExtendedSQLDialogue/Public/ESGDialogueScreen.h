// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGIntentComponent.h"
#include "ESGDialogueScreen.generated.h"

UENUM(BlueprintType)
enum class EESGDialogueAnswer : uint8 { Choose, Continue, Accept, Decline, Leave };

/** One line as one listener gets it. The words are always here, so a missing voice falls back to them. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLDIALOGUE_API FESGDialogueLine
{
	GENERATED_BODY()
	/** Names this line for this listener and this body of the speaker. When a voice has finished loading, ask
	 * Is Dialogue Line Current with it before it plays. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Occurrence;
	/** Key of the text, and the finished text in the culture of the screen when the dialogue brings its own texts. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Text;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Caption;
	/** Name of the speaker in the dialogue, and who stands behind it now. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Speaker;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString SpeakerId;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") int64 Generation = 0;
	/** The body of the speaker is gone. Show the words, there is nobody to speak them. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") bool SpeakerLost = false;
	/** A reply that a player chose, spoken on the way to the next line. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Player;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") int64 Step = 0;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FESGData Words;
	/** What the author put into "shows": portrait, voice, camera, lip movement, anything the project knows. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FESGData Shows;
	/** Of a loose line. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Channel;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") int64 Priority = 0;
};

/** One button of the menu as this player sees it. Its place in the list is the number that Answer Dialogue takes. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLDIALOGUE_API FESGDialogueOption
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Edge;
	/** Key of the text on the button, and the finished text when the dialogue brings its own texts. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Button;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Caption;
	/** Shown, but not to be pressed now. Reason is the key of the text that says why, ReasonCaption the finished text. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") bool Locked = false;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Reason;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString ReasonCaption;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FESGData Words;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FESGData Shows;
};

/** Everything that dialogue_view says to one player, by name. Fields that do not belong to the phase are empty. */
USTRUCT(BlueprintType)
struct EXTENDEDSQLDIALOGUE_API FESGDialogueView
{
	GENERATED_BODY()
	/** False before the first answer of the host, and when the player may not see the talk any more. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") bool Known = false;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Session;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Dialogue;
	/** waiting, confirming, service, reconciling, settled, suspended, closed or left. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Phase;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") int64 Step = 0;
	/** How a closed talk ended. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Outcome;
	/** The reply that led here, if somebody spoke one, and the present line. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") TArray<FESGDialogueLine> Lines;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") TArray<FESGDialogueOption> Options;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") bool CanContinue = false;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") bool Leads = false;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") bool Observer = false;
	/** leader, anyone or vote, and the own ballot so far. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Decides;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Vote;
	/** World time in milliseconds, or zero without a deadline. Get Dialogue Seconds Left counts down to it. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") int64 EndsAt = 0;
	/** The speaker for whom the talk waits, or what an empty menu waits for. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Paused;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString WaitsFor;
	/** This player is asked to agree to Consent. PriceKey is empty where no money is involved. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") bool AsksConsent = false;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FESGDialogueOption Consent;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString PriceKey;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") int64 Amount = 0;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") bool Affordable = false;
	/** The service that has the word, for its controller, and what it answered. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Service;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Operation;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Result;
	/** Why a service said no or why the talk is held, as far as players may know. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Reason;
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") FString Receipt;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FESGDialogueScreenView, const FESGView&, View);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FESGDialogueScreenLine, const FESGDialogueLine&, Line);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FESGDialogueScreenStop, const FString&, Occurrence);

/**
 * One talk on the screen of one player, or without a session the loose lines around the player. Keep it in a
 * variable while the widget is open and close it with the widget. It follows the view of the host, says when a line
 * begins, changes and stops, and sends answers that follow from exactly what is shown.
 */
UCLASS(BlueprintType)
class EXTENDEDSQLDIALOGUE_API UESGDialogueScreen final : public UObject
{
	GENERATED_BODY()
public:
	/** Client. Channel is the component on the player's own controller. Culture may be a name of the engine such as fr-CA.
	 * Returns nothing if the channel is missing or a name cannot be used. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Gameplay|Dialogue", meta=(AdvancedDisplay="Culture"))
	static UESGDialogueScreen* OpenDialogueScreen(UESGIntentComponent* Channel, const FString& Session, const FString& Culture = TEXT("en"));
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Gameplay|Dialogue")
	void CloseDialogueScreen();

	/** Client. Option counts the options of the view from zero, locked ones too. Returns the ID of the request, or an
	 * invalid one when the view does not offer this answer now. The result arrives in On Dialogue Receipt. */
	UFUNCTION(BlueprintCallable, Category="Extended SQL|Gameplay|Dialogue")
	FGuid AnswerDialogue(EESGDialogueAnswer Answer, int32 Option = 0);
	/** False for a line that was replaced or stopped meanwhile. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Dialogue")
	bool IsDialogueLineCurrent(const FString& Occurrence) const;
	/** The latest content. Its Known is false before the first answer and when the player may not see it any more. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Dialogue")
	FESGView GetDialogueView() const { return Current; }
	/** The same with a name for every field. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Dialogue")
	FESGDialogueView GetDialogue() const { return ReadDialogueView(Current); }
	/** Any view of dialogue_view, for example the one that On Dialogue View brings. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Dialogue")
	static FESGDialogueView ReadDialogueView(const FESGView& View);
	/** Seconds until the deadline for a countdown, or -1 without one. The host decides when it is reached. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Dialogue")
	float GetDialogueSecondsLeft() const;

	/** Host. The plan for an answer of a player's client, empty for every other decision. Return it from Build Gameplay Plan. */
	UFUNCTION(BlueprintPure, Category="Extended SQL|Gameplay|Dialogue")
	static FString MakeDialoguePlan(const FESGIntent& Intent);

	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGDialogueScreenView OnDialogueView;
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGDialogueScreenLine OnLineStarted;
	/** The same line with other words, for example after a price changed. */
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGDialogueScreenLine OnLineChanged;
	/** Stop everything that belongs to this line. */
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGDialogueScreenStop OnLineStopped;
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGIntentReply OnDialogueReceipt;
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnLine, const FESGDialogueLine&);
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnStop, const FString&);
	FOnLine OnNativeStarted, OnNativeChanged;
	FOnStop OnNativeStopped;

	/** Take over a view that reached this machine in another way. The channel calls it by itself. */
	void Accept(const FESGView& View);

private:
	void Receive(const FString& Question, const FESGView& View);
	void Answered(FGuid Request, const FESGReceipt& Receipt);
	FGuid Send(const FString& Verb, int32 Selection);
	static TArray<FESGDialogueLine> Lines(const FJsonObject& View);

	TWeakObjectPtr<UESGIntentComponent> Link;
	FString Asked, Talk;
	FESGView Current;
	/** The lines on the screen in the order in which they began, and what the listeners know of each. */
	struct FShown
	{
		FString Key, Content;
		bool bTold = false, bAltered = false;
	};
	TArray<FShown> Active;
	/** Counts the views, so that an answer which arrives while the last one is still being told takes over. */
	int64 Rounds = 0;
	double KnownAt = 0;
	TSet<FGuid> Sent;
	/** A departure that has to be sent again, because the talk went on meanwhile. The caller knows it by its first ID. */
	void LeaveAgain();
	FGuid Leaving, LeavingNow;
	int64 LeaveVersion = 0;
	int32 LeaveTries = 0;
	bool bLeavesNext = false;
};
