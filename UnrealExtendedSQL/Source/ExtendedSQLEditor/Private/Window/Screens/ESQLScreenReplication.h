// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "Window/ESQLVisibility.h"
#include "Window/ESQLWindow.h"

namespace ESQL::Window
{
	/** Fields are looked for in this many rows. */
	constexpr int32 FieldRows = 5000;

	/** One line of the nested field access: a field, or an object or array with its limit. */
	struct FFieldLine { FGrant Place; };

	/** Every field of the JSON columns that the rows or the rule know, in the order of the tree. */
	TArray<FFieldLine> FindFields(const FVisibility& From, const FString& Table, const TArray<FString>& Columns, const FRule& Rule, bool& bOutCut);
	/** In how many received rows each field arrives, by the name of its line. */
	TMap<FString, int32> CountFields(const FSeen& Seen, const FRule& Rule);
	/** One entry in the list of C++ rules. */
	FString RuleValue(const FString& Id, const FString& Version, const TArray<FString>& Inputs);

	/** Who may see which data. Every change becomes a draft of policies/<table>.policy.json as soon as the game's compiler accepts it.
	 * Until then it stays here with the reason beside the field that causes it. */
	class FReplicationScreen final : public IScreen
	{
	public:
		explicit FReplicationScreen(FWindow& In);

		virtual FItems Tools() override;
		virtual FWidget Body() override;
		virtual FItems Foot() override;
		virtual FPanel Details() override;
		virtual bool Act(const FString& Name, const FString& Key, const FString& Sub) override;
		virtual void OnInput(const FString& Id, const FString& Value) override;
		virtual void OnChange(const FString& Id, const FString& Value) override;
		virtual bool CanLeave(const FString& Command) override;
		virtual bool HasLocalEdits() const override { return Pending.IsSet(); }
		virtual void Opened() override;
		virtual void Reset() override;

		const TSharedRef<FVisibility> Visible;

	private:
		/** What is on the page, made once per state of the draft. */
		struct FKnown
		{
			FString Stamp, Unreadable;
			bool bReady = false, bRule = false, bCut = false;
			FRule Rule;
			TArray<FString> JsonColumns;
			FSeen Seen;
			TArray<FFieldLine> Fields;
			TMap<FString, int32> Delivered;
		};
		FKnown Known;
		/** A change that the compiler refuses, and why. */
		TOptional<FRule> Pending;
		FESQLPolicyIssue Problem;
		FString LoadError, Search, Viewer, Next;
		TSet<FString> Folded;
		FPeopleSource Chosen;
		bool bGrid = false, bViewer = false, bWorking = false;

		const FTableInfo* Table() const;
		const FRule& Rule() const;
		FRule Default() const;
		/** False while the label for a large table is on its way to the screen. */
		bool Prepare();
		void Forget() { Known = {}; }
		bool IsLocked() const;
		bool IsFolded(const FGrant& Place) const;
		FString ProblemAt(const FString& Field) const;
		TArray<FOption> Audiences(const FString& Current, bool bRows) const;

		FWidget Preview();
		FWidget Warning();
		FWidget Fields();
		FWidget FieldLines();
		FItems RowAccess();
		FItems ColumnAccess();

		// ESQLScreenReplicationEdit.cpp
		void Edit(TFunctionRef<void(FRule&)> Change);
		void Heavy(TFunction<void()> Work);
		void Complete(FRule& Rule) const;
		bool Save(const FString& Text);
		void Drop();
		void Show(const FString& NewTable);
		void ShowText();
		void SaveText();
		void ShowViewers();
		void Export();
	};
}
