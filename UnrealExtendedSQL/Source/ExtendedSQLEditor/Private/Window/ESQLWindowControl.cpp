// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWindowControl.h"

#include "Layout/Children.h"
#include "Widgets/Text/SMultiLineEditableText.h"
#include "Widgets/SWidget.h"
#include "Widgets/Text/SMultiLineEditableText.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Text/SMultiLineEditableText.h"

namespace ESQL::Window
{
bool FControl::IsDisabled() const
{
	const auto Pinned = Widget.Pin();
	return Pinned && !Pinned->IsEnabled();
}

TSharedPtr<IHost> FindHost(const TSharedRef<const SWidget>& From)
{
	for (TSharedPtr<const SWidget> At = From; At; At = At->GetParentWidget())
		if (const auto Hosted = At->GetMetaData<FHosted>()) return Hosted->Host.Pin();
	return nullptr;
}

TSharedRef<FControl> Mark(const TSharedRef<SWidget>& Widget, const FString& Id, const TCHAR* Kind, const FString& Label)
{
	const auto Control = MakeShared<FControl>();
	Control->Id = Id;
	Control->Kind = Kind;
	Control->Label = Label;
	Control->Widget = Widget;
	Control->Focus = Widget;
	Widget->AddMetadata(Control);
	return Control;
}

TSharedRef<SWidget> Area(const TCHAR* Name, const TSharedRef<SWidget>& Widget)
{
	if (Widget != SNullWidget::NullWidget) Widget->AddMetadata(MakeShared<FArea>(Name));
	return Widget;
}

TSharedRef<SWidget> Keep(const TSharedRef<SWidget>& Widget, const FString& Key, TFunction<FString()> Save, TFunction<void(const FString&)> Load, bool bStored)
{
	const auto Kept = MakeShared<FKept>();
	Kept->Key = Key;
	Kept->Save = MoveTemp(Save);
	Kept->Load = MoveTemp(Load);
	Kept->bStored = bStored;
	Widget->AddMetadata(Kept);
	return Widget;
}

void Walk(const TSharedRef<SWidget>& Root, TFunctionRef<bool(const TSharedRef<SWidget>&)> Visit)
{
	if (Root == SNullWidget::NullWidget || !Visit(Root)) return;
	if (FChildren* Children = Root->GetChildren())
		for (int32 I = 0; I < Children->Num(); ++I) Walk(Children->GetChildAt(I), Visit);
}

void Place(const TSharedRef<SWidget>& Root, const FString& Where)
{
	Walk(Root, [&Where](const TSharedRef<SWidget>& Widget)
	{
		if (const auto Placed = Widget->GetMetaData<FPlace>()) Placed->Apply(Where);
		return true;
	});
}

TSharedPtr<FControl> FindControl(const TSharedRef<SWidget>& Root, const FString& Id)
{
	TSharedPtr<FControl> Found;
	Walk(Root, [&](const TSharedRef<SWidget>& Widget)
	{
		if (Found || !Widget->GetVisibility().IsVisible()) return false;
		if (const auto Control = Widget->GetMetaData<FControl>(); Control && Control->Id.Equals(Id, ESearchCase::CaseSensitive)) Found = Control;
		return !Found;
	});
	return Found;
}

FString Words(const TSharedRef<SWidget>& Root)
{
	FString Text, Drawn;
	Walk(Root, [&Text, &Drawn](const TSharedRef<SWidget>& Widget)
	{
		if (!Widget->GetVisibility().IsVisible()) return false;
		if (const auto Alt = Widget->GetMetaData<FAlt>()) Drawn += (Drawn.IsEmpty() ? TEXT("") : TEXT(" ")) + Alt->Text;
		if (Widget->GetType() == TEXT("SMultiLineEditableText"))
		{
			// Code to read is a part of the page. The text of an input is its value.
			const auto Code = StaticCastSharedRef<SMultiLineEditableText>(Widget);
			if (Code->IsTextReadOnly()) Text += (Text.IsEmpty() ? TEXT("") : TEXT(" ")) + Code->GetText().ToString();
			return false;
		}
		if (Widget->GetType() != TEXT("SLabel") && Widget->GetType() != TEXT("STextBlock")) return true;
		Text += (Text.IsEmpty() ? TEXT("") : TEXT(" ")) + StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString();
		return false;
	});
	if (Text.TrimStartAndEnd().IsEmpty()) Text = Drawn;
	// The browser reports any run of white space as one blank.
	FString Result;
	for (const TCHAR Letter : Text)
		if (!FChar::IsWhitespace(Letter)) Result.AppendChar(Letter);
		else if (!Result.IsEmpty() && Result[Result.Len() - 1] != ' ') Result.AppendChar(' ');
	return Result.TrimEnd();
}
}
