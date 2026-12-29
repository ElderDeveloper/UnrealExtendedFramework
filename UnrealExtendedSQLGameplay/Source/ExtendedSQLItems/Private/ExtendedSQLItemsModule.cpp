// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAlarm.h"
#include "ESGContent.h"
#include "ESGContext.h"
#include "ESGItemUpkeep.h"
#include "ESGOpening.h"
#include "ESGPlan.h"
#include "ESGTransfer.h"
#include "Modules/ModuleManager.h"

void RegisterESGItems();
void RegisterESGItemContent();

class FExtendedSQLItemsModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGItems();
		RegisterESGItemContent();
		FESGContext::DeclareEvents(TEXT("items"),TEXT("item_given=item*count item_moved=item*count item_taken=item*count item_used=item*count item_gained=item*count item_lost=item*count item_expired=item*count item_deferred=item item_tidied item_changed=item item_pin_changed item_preset_worn ")
			TEXT("item_container_defined item_container_changed item_container_removed item_opened item_closed item_access_revoked item_reserved item_released item_hold_expired item_hold_settled ")
			TEXT("item_job_started=item*units item_job_claim=item*units item_job_failed item_job_collected=item*count item_job_cancelled=item*units item_job_upgraded item_job_hurried=item*units item_job_paused=item*units item_job_resumed=item*units ")
			TEXT("item_attempt_started=item item_attempt_success=item item_attempt_failed=item item_attempt_protected=item item_attempt_damaged=item item_attempt_destroyed=item item_attempt_forfeited=item item_attempt_refund_due=item item_attempt_refunded=item ")
			TEXT("item_claim_dropped item_carried item_attachment_changed item_attachment_retired item_grants_reconciled item_migrated"));
		// Names of facts and items under another word. "job" is the name of one piece of work here, "use" a list of steps.
		FESGContext::DeclareNames(TEXT("items"),TEXT("currency:fact learned_fact:fact level_fact:fact turns_into:item into:item any:item job:item_job use:step kind:container_kind"));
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
		ESG::Content::Unregister(TEXT("items"));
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
