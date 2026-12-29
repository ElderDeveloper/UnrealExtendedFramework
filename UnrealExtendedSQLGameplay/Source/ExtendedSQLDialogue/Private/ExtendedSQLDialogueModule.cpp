// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGAlarm.h"
#include "ESGContent.h"
#include "ESGOpening.h"
#include "ESGRetention.h"
#include "ESGTransfer.h"
#include "Modules/ModuleManager.h"

void RegisterESGDialogue();
void RegisterESGDialogueContent();
namespace ESG::Dialogue { int64 NextLook(const FJsonObject& Root, int64 Now); }

class FExtendedSQLDialogueModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGDialogue();
		RegisterESGDialogueContent();
		FESGContext::DeclareEvents(TEXT("dialogue"), TEXT("dialogue_started dialogue_ended dialogue_completed dialogue_rolled dialogue_option_selected ")
			TEXT("dialogue_heard dialogue_revised dialogue_suspended dialogue_line_dropped"));
		// Deadlines, interrupts and offers. An offer reads facts, items and more, so every commit may change one.
		FESGAlarmSource Talks;
		Talks.Next = &ESG::Dialogue::NextLook;
		Talks.Plan = [](int32 Limit) { return FString::Printf(TEXT(R"({"do":"dialogue_advance","limit":%d})"), Limit); };
		Talks.bReadsOthers = true;
		ESG::RegisterAlarm(TEXT("dialogue"), Talks);
	}

	void ShutdownModule() override
	{
		ESG::Content::Unregister(TEXT("dialogue"));
		ESG::UnregisterAlarm(TEXT("dialogue"));
		ESG::UnregisterPortable(TEXT("dialogue"));
		ESG::Retention::Unregister(TEXT("dialogue"));
		ESG::Opening::Unregister(TEXT("dialogue"));
		FESGContext::Unregister(TEXT("dialogue"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLDialogueModule, ExtendedSQLDialogue)
