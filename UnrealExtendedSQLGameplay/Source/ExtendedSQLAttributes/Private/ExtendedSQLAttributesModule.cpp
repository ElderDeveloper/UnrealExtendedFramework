// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAlarm.h"
#include "ESGContent.h"
#include "ESGOpening.h"
#include "ESGRetention.h"
#include "ESGTransfer.h"
#include "Modules/ModuleManager.h"

void RegisterESGAttributes();
void RegisterESGAttributeFrames();
void RegisterESGAttributeOpening();
void RegisterESGAttributeContent();
void RegisterESGAttributeRetention();
int64 NextAttributeWake(const FJsonObject& Root, int64 Now);

class FExtendedSQLAttributesModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGAttributes();
		RegisterESGAttributeFrames();
		RegisterESGAttributeOpening();
		RegisterESGAttributeRetention();
		RegisterESGAttributeContent();
		FESGContext::DeclareEvents(TEXT("attributes"),TEXT("attribute_changed=attribute attribute_empty=attribute attribute_ending_failed attribute_full=attribute attribute_held attribute_owner_changed ")
			TEXT("attribute_rebound attribute_relation_changed attribute_relation_removed attribute_released attribute_source_ended attribute_stale attribute_tier_changed attributes_changed shop_fame_changed"));
		FESGContext::DeclareNames(TEXT("attributes"),TEXT("amounts:attribute values:attribute cap_id:attribute absorbed_by:attribute set:attribute_set"));
		FESGAlarmSource Endings;
		Endings.Next = &NextAttributeWake;
		Endings.Plan = [](int32 Limit) { return FString::Printf(TEXT(R"({"do":"attribute_advance","limit":%d})"),Limit); };
		ESG::RegisterAlarm(TEXT("attributes"),Endings);
	}

	void ShutdownModule() override
	{
		ESG::Content::Unregister(TEXT("attributes"));
		ESG::UnregisterPortable(TEXT("attributes"));
		ESG::UnregisterAlarm(TEXT("attributes"));
		ESG::Retention::Unregister(TEXT("attributes"));
		ESG::Opening::Unregister(TEXT("attributes"));
		ESG::SetAttributeFrameProjection({});
		FESGContext::Unregister(TEXT("attributes"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLAttributesModule, ExtendedSQLAttributes)
