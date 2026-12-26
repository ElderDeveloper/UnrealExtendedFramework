// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGPlan.h"

/** The project authenticates the player and attests each payload and the source fence.
 * Departure and Return run in Origin. Admission, Visit, Export and Inspect run in Destination. */
enum class EESGTransferStage : uint8 { Depart, Admit, Visit, Export, Return, Inspect };

struct EXTENDEDSQLRULES_API FESGTransfer
{
	EESGTransferStage Stage = EESGTransferStage::Inspect;
	FString Player, Character, Origin, Destination, TransferId, Catalog;
	FString Request, Payload;
	int64 Checkpoint = 0;
	int64 ProfileRevision = 0;
	int64 Writer = 0;
	int64 Sequence = 0;
	int64 Now = 0;
	int64 ExpectedRevision = -1;
	bool bPreview = false;
};

struct EXTENDEDSQLRULES_API FESGTransferPolicy
{
	/** Check authenticated identity, source attestation, catalog, versions and payload. */
	TFunction<bool(const FESGTransfer&)> Trust;
	/** Pure host adapter. Read an isolated scope snapshot, fill outbound records or
	 * migrate inbound records and build checked local Rules actions. No side effects.
	 * Record fields are owner, kind, version, data, optional refs and attachment revision.
	 * The plan can be empty when the durable visit record alone is sufficient. */
	TFunction<bool(const FESGTransfer&, const FJsonObject& State, FJsonObject& Records, FJsonObject& Plan)> Prepare;
	/** Runs on every result, including replay. Deny when viewer access has changed. */
	TFunction<bool(const FESGTransfer&)> Disclose;
	/** Optional closed list of portable kinds. Older inputs must migrate in Prepare.
	 * Prepared records must exactly match the listed versions. */
	TMap<FString, int32> Versions;
	/** Optional additional check on Admit and Return. Provide the authenticated
	 * source's committed Depart or Export result. No network or SQL work here. */
	TFunction<bool(const FESGTransfer&, FESGResult& Source)> CommittedSource;
	/** Optional owner of personal claim settlement on Return. Build a checked
	 * plan for each unpaid claim. This runs after Prepare's actions, in the same
	 * transaction. When supplied, Prepare must leave the claims for this hook. */
	TFunction<bool(const FESGTransfer&, const FJsonObject& Claim, FJsonObject& Plan)> SettleClaim;
};

namespace ESG
{
	/** Submit one guarded step. Pump the supplied session as for ESG::Submit. */
	EXTENDEDSQLRULES_API void SubmitTransfer(TSharedRef<FESQLSession> Session, FESGTransfer Transfer,
		FESGTransferPolicy Policy, TFunction<void(FESGResult)> Reply);
}
