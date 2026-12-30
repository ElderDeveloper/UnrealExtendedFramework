// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "Containers/UnrealString.h"
#include "Templates/SharedPointer.h"

class FESQLSession;

namespace ESG::Content
{
	/** Read definition tables and views from the session's Workbench catalog, or from main
	 * when the host has copied the publication into its private world without an attachment.
	 * Call once on the game thread before Load or FESGAlarm::Start. A lowercase SQL prefix such as
	 * "gameplay_" maps the item_def reader to gameplay_item_def. Names must match exactly.
	 * Views must expose the reader's columns and unique, non-null keys. Keep the sources stable during
	 * loading. Load reports workbench_sources_missing if no enabled reader recognizes a source. */
	EXTENDEDSQLRULES_API bool UseWorkbench(TSharedRef<FESQLSession> Session, const FString& Prefix);
}
