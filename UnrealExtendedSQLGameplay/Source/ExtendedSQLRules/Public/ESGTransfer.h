// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGPlan.h"
#include "ESGBlueprint.h"
#include "ESGView.h"
#include "ESGTransfer.generated.h"

/** The project authenticates the player and attests each payload and the source fence.
 * Depart, Return and Cancel run in Origin. Admit, Visit and Export run in Destination. */
UENUM(BlueprintType)
enum class EESGTransferStage : uint8
{
	Depart, Admit, Visit, Export, Return,
	/** Read the state of the visit without changing it, in Destination or with AtOrigin at home. */
	Inspect,
	/** Take a departed character back at home when the visited world is lost. Its late return is refused. */
	Cancel
};

USTRUCT(BlueprintType)
struct EXTENDEDSQLRULES_API FESGTransfer
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") EESGTransferStage Stage = EESGTransferStage::Inspect;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") FString Player;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") FString Character;
	/** Scope of the home world and of the visited one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") FString Origin;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") FString Destination;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") FString TransferId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") FString Catalog;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") FString Request;
	/** The exported records of the other side, empty for Depart and Export. For Visit any text that stands for the change, so
	 * that a repeated step is known by it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") FString Payload;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") int64 Checkpoint = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") int64 ProfileRevision = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") int64 Writer = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") int64 Sequence = 0;
	/** World milliseconds of the scope that runs the step. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") int64 Now = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") int64 ExpectedRevision = -1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") bool bPreview = false;
	/** Inspect the character at home instead of in the visited world. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") bool AtOrigin = false;
	/** Set for Prepare when an Admit ends an old visit of this character with an Export, and home has called that journey
	 * off. What the character had brought is at home again. What it has found here exists nowhere else, so whoever can tell the
	 * two apart leaves it where it is. */
	UPROPERTY(BlueprintReadOnly, Category="Gameplay") bool CalledOff = false;
};

struct EXTENDEDSQLRULES_API FESGTransferPolicy
{
	/** Check authenticated identity, source attestation, catalog, versions and payload. */
	TFunction<bool(const FESGTransfer&)> Trust;
	/** Pure host adapter. Read an isolated scope snapshot, fill outbound records or
	 * migrate inbound records and build checked local Rules actions. No side effects. Return false to refuse,
	 * with the reason in the field "refused" of the plan.
	 * Record fields are owner, kind, version, data, optional refs and attachment revision. The key of a record is the thing,
	 * so nothing else may have it in any world. Records holds only what may come in: a copy of something that is here already
	 * has been taken out before. The field from belongs to the framework.
	 * The plan can be empty when the durable visit record alone is sufficient. For Cancel the
	 * records are those of the departure, and the plan installs them again as for Return. */
	TFunction<bool(const FESGTransfer&, const FJsonObject& State, FJsonObject& Records, FJsonObject& Plan)> Prepare;
	/** Runs on every result, including replay. Deny when viewer access has changed. */
	TFunction<bool(const FESGTransfer&)> Disclose;
	/** Optional closed list of portable kinds. Older inputs must migrate in Prepare.
	 * Prepared records must exactly match the listed versions. */
	TMap<FString, int32> Versions;
	/** Optional additional check on Admit and Return. Provide the authenticated
	 * source's committed Depart or Export result. No network or SQL work here. For Admit ask the
	 * origin for its present state (Inspect with AtOrigin), so a cancelled departure cannot be admitted. */
	TFunction<bool(const FESGTransfer&, FESGResult& Source)> CommittedSource;
	/** Optional owner of personal claim settlement on Return and Cancel. Build a checked
	 * plan for each unpaid claim. This runs after Prepare's actions, in the same
	 * transaction. When supplied, Prepare must leave the claims for this hook. */
	TFunction<bool(const FESGTransfer&, const FJsonObject& Claim, FJsonObject& Plan)> SettleClaim;
	/** Required for Cancel. Decide whether the departure may be called off and name the evidence, for example
	 * never_admitted from the visited host or player_decision when it does not answer any more. It is stored. What the
	 * character has given away in the visited world meanwhile exists there as well, and what it got there is lost. */
	TFunction<bool(const FESGTransfer&, FString& Evidence)> AllowCancel;
};

/** What one feature lets a character take along, as its definitions declare it. Both functions are native and pure.
 * A false answer refuses the step with the ID in Problem. */
struct EXTENDEDSQLRULES_API FESGPortable
{
	/** Kinds of records with their versions. A kind belongs to one feature. */
	TMap<FString, int32> Kinds;
	/** The kinds among them that can change hands, such as items. The key of such a record is the thing, wherever it goes, and
	 * every world keeps account of it. All other kinds describe the character. Their records are made anew on every journey
	 * and pass as they are. A kind that changes hands and is missing here comes home twice, once with the gift and once with
	 * the giver whose journey was called off. */
	TSet<FString> Things;
	/** Depart and Export. Add what Holder takes out of State. On Export the map still holds what the character brought. */
	bool (*Pack)(const FESGTransfer& Transfer, const FString& Holder, const FJsonObject& State, FJsonObject& Records, FString& Problem) = nullptr;
	/** Add host steps. Depart and Export clear away what has just been packed, where a copy that stays behind could be used
	 * or get into the way, such as a sword with an ID of its own. Admit and Return put the records down in State. Cancel
	 * makes everything usable again at home, with the records of the departure. Things that the character has given away
	 * meanwhile are missing in them. */
	bool (*Install)(const FESGTransfer& Transfer, const FString& Holder, const FJsonObject& State, const FJsonObject& Records,
		TArray<TSharedPtr<FJsonValue>>& Steps, FString& Problem) = nullptr;
	/** Bring the data of a record from an earlier Version to the one in Kinds. Supply it together with a new version, because a
	 * character may be away while the game gets its update. Without it such a character cannot come home. */
	bool (*Update)(const FString& Kind, int32 Version, FJsonObject& Data) = nullptr;
};

namespace ESG
{
	/** One entry per feature, registered in StartupModule. */
	EXTENDEDSQLRULES_API bool RegisterPortable(const FString& Feature, const FESGPortable& Portable);
	EXTENDEDSQLRULES_API void UnregisterPortable(const FString& Feature);
	/** Let every enabled feature pack and install what its definitions declare as portable. Prepare of the project, if it is
	 * set before, runs after them and adds its own records and steps. The things belong to the character, or to the
	 * player if bPlayerHolds says so. Trust, Disclose and CommittedSource stay with the project. */
	EXTENDEDSQLRULES_API void UseDeclaredTravel(FESGTransferPolicy& Policy, bool bPlayerHolds = false);

	/** Submit one guarded step. Pump the supplied session as for ESG::Submit. The same step again returns the
	 * same answer, also under a new request ID. */
	EXTENDEDSQLRULES_API void SubmitTransfer(TSharedRef<FESQLSession> Session, FESGTransfer Transfer,
		FESGTransferPolicy Policy, TFunction<void(FESGResult)> Reply);
}

/** The policy of a project in Blueprint. Every event runs on the host and answers at once. Nothing is allowed
 * until it is implemented. */
UCLASS(Abstract, Blueprintable)
class EXTENDEDSQLRULES_API UESGTransferRules : public UObject
{
	GENERATED_BODY()
public:
	/** Closed list of portable record kinds and their versions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") TMap<FString, int32> Versions;
	/** Turn on to require ReadCommittedSource for Admit and Return. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") bool CheckSource = true;
	/** Turn on to settle personal claims with SettleTransferClaim. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") bool SettleClaims = false;
	/** Turn on to let every feature carry what its definitions declare as portable, instead of PrepareTransfer. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay") bool CarryDeclared = false;
	/** Facts, bags and progress belong to the player's ID instead of the character's. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gameplay", meta=(EditCondition="CarryDeclared")) bool PlayerHolds = false;

	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Gameplay|Transfer")
	bool TrustTransfer(const FESGTransfer& Transfer) const;
	/** Records in: what the other side sent, or what this character carries, without copies of things that are here already.
	 * Records out: what leaves or arrives. */
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Gameplay|Transfer")
	bool PrepareTransfer(const FESGTransfer& Transfer, const FESGData& State, const FString& Records, FString& NewRecords, FString& Plan) const;
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Gameplay|Transfer")
	bool DiscloseTransfer(const FESGTransfer& Transfer) const;
	/** The accepted receipt of the other side for this step. */
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Gameplay|Transfer")
	bool ReadCommittedSource(const FESGTransfer& Transfer, FESGReceipt& Source) const;
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Gameplay|Transfer")
	bool SettleTransferClaim(const FESGTransfer& Transfer, const FESGData& Claim, FString& Plan) const;
	UFUNCTION(BlueprintNativeEvent, Category="Extended SQL|Gameplay|Transfer")
	bool AllowTransferCancel(const FESGTransfer& Transfer, FString& Evidence) const;

	/** The same rules for a native caller. The object must outlive the request. */
	FESGTransferPolicy MakePolicy() const;
};

/** One step of a journey between two worlds. */
UCLASS()
class EXTENDEDSQLRULES_API UESGTransferAction final : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()
public:
	/** Run one guarded step against the world of Profile. Keep Transfer unchanged to repeat it after a lost reply. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Extended SQL|Gameplay",
		meta=(WorldContext="WorldContextObject", BlueprintInternalUseOnly="true"))
	static UESGTransferAction* RunGameplayTransfer(UObject* WorldContextObject, const FString& Profile, const FESGTransfer& Transfer, UESGTransferRules* Rules);
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGReplyPin Completed;
	UPROPERTY(BlueprintAssignable, Category="Gameplay") FESGReplyPin Refused;
	void Activate() override;
private:
	void Deliver(const FESGResult& Result);
	TWeakObjectPtr<UObject> Context;
	FString ProfileId;
	FESGTransfer Step;
	UPROPERTY() TObjectPtr<UESGTransferRules> Policy;
};
