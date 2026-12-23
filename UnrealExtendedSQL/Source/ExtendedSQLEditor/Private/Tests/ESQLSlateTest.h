// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Layout/Children.h"
#include "Widgets/Text/STextBlock.h"

namespace ESQL::Authoring
{
	inline TSharedPtr<SWidget> FindControl(TSharedRef<SWidget> Root, FName Type, const FString& Text = {})
	{
		if (Root->GetType() == Type)
		{
			if (Text.IsEmpty()) return Root;
			if (Type == TEXT("STextBlock"))
			{
				if (StaticCastSharedRef<STextBlock>(Root)->GetText().ToString().StartsWith(Text)) return Root;
			}
			else if (FindControl(Root, TEXT("STextBlock"), Text)) return Root;
		}
		if (FChildren* Children = Root->GetChildren())
		{
			for (int32 I = 0; I < Children->Num(); ++I)
				if (auto Hit = FindControl(Children->GetChildAt(I), Type, Text)) return Hit;
		}
		return nullptr;
	}
}
