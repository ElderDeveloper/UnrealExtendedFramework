// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAlarm.h"
#include "ESGContext.h"
#include "ESGItemUpkeep.h"
#include "ESGOpening.h"
#include "ESGPlan.h"
#include "ESGTransfer.h"
#include "Modules/ModuleManager.h"

void RegisterESGItems();

class FExtendedSQLItemsModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGItems();
		FESGContext::DeclareEvents(TEXT("items"),TEXT("item_given item_moved item_taken item_used item_gained item_lost item_expired item_deferred item_tidied item_changed item_pin_changed item_preset_worn ")
			TEXT("item_container_defined item_container_changed item_container_removed item_opened item_closed item_access_revoked item_reserved item_released item_hold_expired item_hold_settled ")
			TEXT("item_job_started item_job_claim item_job_failed item_job_collected item_job_cancelled item_job_upgraded item_job_hurried item_job_paused item_job_resumed ")
			TEXT("item_attempt_started item_attempt_success item_attempt_failed item_attempt_protected item_attempt_damaged item_attempt_destroyed item_attempt_forfeited item_attempt_refund_due item_attempt_refunded ")
			TEXT("item_claim_dropped item_carried item_attachment_changed item_attachment_retired item_grants_reconciled item_migrated"));
		// Names of facts and items under another word. "job" is the name of one piece of work here, "use" a list of steps.
		FESGContext::DeclareNames(TEXT("items"),TEXT("currency:fact learned_fact:fact level_fact:fact turns_into:item into:item any:item job:item_job use:step"));
		FESGAlarmSource Due;
		Due.Next = &ESGItems::NextItemWork;
		Due.bReadsOthers = true; // The calendars.
		Due.Plan = [](int32 Limit) { return FString::Printf(TEXT(R"({"do":"item_wake","limit":%d})"),Limit); };
		ESG::RegisterAlarm(TEXT("items"),Due);
		ESG::Opening::Register(TEXT("items"),&ESGItems::OpenItems);
		ESG::Opening::Register(TEXT("item_grants"),&ESGItems::OpenGrants);
		ESG::Retention::Register(TEXT("items"),&ESGItems::PruneItems);
		FESGFollowUp Late;
		Late.Settle = [](FESGContext& C) { return ESGItems::GiveLate(C) && ESGItems::TellRest(C); };
		Late.Watches = {TEXT("attributes"),TEXT("items")};
		// It waits for owners that are new. A hit on somebody who is known already never matters.
		Late.Concerns = [](const FJsonObject&, const FString&) { return false; };
		ESG::RegisterFollowUp(TEXT("items"),Late);
		FESGPortable Cargo;
		Cargo.Kinds = {{TEXT("item"),1},{TEXT("item_bags"),1}};
		Cargo.Things = {TEXT("item")};
		Cargo.Pack = &ESGItems::PackItems;
		Cargo.Install = &ESGItems::InstallItems;
		ESG::RegisterPortable(TEXT("items"),Cargo);
	}

	void ShutdownModule() override
	{
		ESG::UnregisterPortable(TEXT("items"));
		ESG::UnregisterFollowUp(TEXT("items"));
		ESG::Retention::Unregister(TEXT("items"));
		ESG::Opening::Unregister(TEXT("item_grants"));
		ESG::Opening::Unregister(TEXT("items"));
		ESG::UnregisterAlarm(TEXT("items"));
		FESGContext::Unregister(TEXT("items"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLItemsModule, ExtendedSQLItems)
