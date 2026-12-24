// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Text/TextLayout.h"
#include "Types/ISlateMetaData.h"

class SWidget;

namespace ESQL::Window
{
	/** What the window, the driver and the tests know about one control. The names are those of the HTML editor. */
	class FControl final : public ISlateMetaData
	{
	public:
		SLATE_METADATA_TYPE(FControl, ISlateMetaData)

		/** The command of a button, "tab:schema", or the data mark of an input, "bind:filterCol", "record:title", "#treeFind". */
		FString Id;
		/** button link input text check select section item */
		FString Kind;
		FString Label;
		FString Tip;
		/** Value and shown text of a select. */
		TArray<TPair<FString, FString>> Options;

		/** The current value. "true" and "false" for a check. */
		TFunction<FString()> Get;
		/** Changes the shown value and tells nobody. */
		TFunction<void(const FString&)> Set;
		/** Reports the value as a finished change, like the browser's change event. */
		TFunction<void()> Commit;
		/** The value the control was made with. */
		FString Initial;
		/** The place of the cursor in a text, for a redraw while somebody types. */
		TFunction<FTextSelection()> Caret;
		TFunction<void(const FTextSelection&)> SetCaret;

		TWeakPtr<SWidget> Widget;
		/** The part that takes the keyboard, if it is not the widget itself. */
		TWeakPtr<SWidget> Focus;

		bool IsDisabled() const;
		bool IsChecked() const { return Get && Get() == TEXT("true"); }
	};

	/** Marks a part of the window for the driver: title toolbar tabs explorer work work.tools work.foot details status modal. */
	class FArea final : public ISlateMetaData
	{
	public:
		SLATE_METADATA_TYPE(FArea, ISlateMetaData)
		explicit FArea(const TCHAR* InName) : Name(InName) {}
		FString Name;
	};

	/** Something that outlives a redraw, such as an open section, a scroll position or a dragged width. */
	class FKept final : public ISlateMetaData
	{
	public:
		SLATE_METADATA_TYPE(FKept, ISlateMetaData)
		FString Key;
		TFunction<FString()> Save;
		TFunction<void(const FString&)> Load;
		/** Also kept when the editor closes. */
		bool bStored = false;
	};

	/** Rows that exist only while they are visible. */
	class FVirtual final : public ISlateMetaData
	{
	public:
		SLATE_METADATA_TYPE(FVirtual, ISlateMetaData)
		TFunction<int32()> Count;
		TFunction<TSharedRef<SWidget>(int32)> Make;
		TFunction<void(int32)> Reveal;
		/** Makes the visible ones again and keeps the place. */
		TFunction<void()> Remake;
	};

	/** The text of a table, all its rows included, for the driver. */
	class FSheet final : public ISlateMetaData
	{
	public:
		SLATE_METADATA_TYPE(FSheet, ISlateMetaData)
		TArray<FString> Columns;
		TFunction<int32()> Rows;
		TFunction<TArray<FString>(int32)> Row;
	};

	/** The words for something that is only drawn, as aria-label. */
	class FAlt final : public ISlateMetaData
	{
	public:
		SLATE_METADATA_TYPE(FAlt, ISlateMetaData)
		explicit FAlt(const FString& In) : Text(In) {}
		FString Text;
	};

	/** Lets a container change the look of the buttons and texts in it, as ".foot button" does. */
	class FPlace final : public ISlateMetaData
	{
	public:
		SLATE_METADATA_TYPE(FPlace, ISlateMetaData)
		TFunction<void(const FString&)> Apply;
	};

	/** The window as a control sees it. The kit finds it through the control's parents. */
	class IHost
	{
	public:
		virtual ~IHost() = default;
		/** A button was clicked. */
		virtual void Dispatch(const FString& Command) = 0;
		/** Every keystroke, as the browser's input event. */
		virtual void OnInput(const FString& Id, const FString& Value) = 0;
		/** A finished change: Enter, focus lost, a new choice or a tick. */
		virtual void OnChange(const FString& Id, const FString& Value) = 0;
		virtual void OnKept(const FKept& Kept) = 0;
	};

	/** On the widget that holds the whole window. */
	class FHosted final : public ISlateMetaData
	{
	public:
		SLATE_METADATA_TYPE(FHosted, ISlateMetaData)
		explicit FHosted(TWeakPtr<IHost> InHost) : Host(MoveTemp(InHost)) {}
		TWeakPtr<IHost> Host;
	};

	/** Null for a widget that is in no window, which is normal in a test of one widget. */
	TSharedPtr<IHost> FindHost(const TSharedRef<const SWidget>& From);

	/** Makes any widget a named control. */
	TSharedRef<FControl> Mark(const TSharedRef<SWidget>& Widget, const FString& Id, const TCHAR* Kind, const FString& Label = {});
	TSharedRef<SWidget> Area(const TCHAR* Name, const TSharedRef<SWidget>& Widget);
	TSharedRef<SWidget> Keep(const TSharedRef<SWidget>& Widget, const FString& Key, TFunction<FString()> Save, TFunction<void(const FString&)> Load, bool bStored = false);
	void Place(const TSharedRef<SWidget>& Root, const FString& Where);

	/** Visits widgets in the order of the page. Return false to skip the children. */
	void Walk(const TSharedRef<SWidget>& Root, TFunctionRef<bool(const TSharedRef<SWidget>&)> Visit);
	/** The first shown control with this name. */
	TSharedPtr<FControl> FindControl(const TSharedRef<SWidget>& Root, const FString& Id);
	/** The words a widget shows, as innerText. Without any, the words for its drawings. */
	FString Words(const TSharedRef<SWidget>& Root);
}
