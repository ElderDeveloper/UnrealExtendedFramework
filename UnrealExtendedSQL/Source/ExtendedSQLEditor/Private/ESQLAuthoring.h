// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLWorkbench.h"

class SWidget;

namespace ESQL::Authoring
{
	enum class EMode { Create, Schema, Insert, Json, Paste };

	struct FForm
	{
		EMode Mode;
		FESQLWorkbench Workbench;
		TSharedRef<FJsonObject> Request = MakeShared<FJsonObject>();
		TFunction<void(bool)> OnDirty;
		TFunction<void(TSharedPtr<FJsonObject>)> Done;
	};

	TSharedRef<SWidget> MakePane(FForm Form);
}
