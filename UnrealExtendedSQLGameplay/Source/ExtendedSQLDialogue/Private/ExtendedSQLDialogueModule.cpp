// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContext.h"
#include "Modules/ModuleManager.h"

void RegisterESGDialogue();

class FExtendedSQLDialogueModule final : public IModuleInterface
{
public:
	void StartupModule() override
	{
		RegisterESGDialogue();
	}

	void ShutdownModule() override
	{
		FESGContext::Unregister(TEXT("dialogue"));
	}
};

IMPLEMENT_MODULE(FExtendedSQLDialogueModule, ExtendedSQLDialogue)
