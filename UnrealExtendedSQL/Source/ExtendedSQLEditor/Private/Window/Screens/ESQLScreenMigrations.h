// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLReleaseReview.h"
#include "Window/ESQLWindow.h"

namespace ESQL::Window
{
	/** The drafts in migrations/: SQL, a rehearsal on a private copy, and what the release tools say about it.
	 * The text goes into the draft as soon as its field is left, so no action works with an older text. */
	class FMigrationsScreen final : public IScreen
	{
	public:
		using IScreen::IScreen;

		virtual void Opened() override;
		virtual void Reset() override;
		virtual FItems Tools() override;
		virtual FWidget Body() override;
		virtual FItems Foot() override;
		virtual FPanel Details() override;
		virtual bool Act(const FString& Name, const FString& Key, const FString& Sub) override;
		virtual void OnInput(const FString& Id, const FString& Value) override;
		virtual void OnChange(const FString& Id, const FString& Value) override;
		virtual bool OnKey(const FKeyEvent& Event, const FString& Id) override;
		virtual bool CanLeave(const FString& Command) override;
		virtual bool HasLocalEdits() const override { return Typed.IsSet(); }

	private:
		/** The open migration, its text in the draft, and the text in the field when it differs. */
		FString Id, Saved, Known;
		TOptional<FString> Typed;
		/** Published, New or Edited. */
		FString State;
		TSharedPtr<FJsonObject> Report;
		FString Failure;

		void Load();
		FString Path() const { return TEXT("migrations/") + Id + TEXT(".sql"); }
		const FString& Current() const { return Typed ? Typed.GetValue() : Saved; }
		void Forget() { Report.Reset(); Failure.Reset(); }
		bool Save();
		bool Write(const TArray<TPair<FString, TOptional<FString>>>& Files, const FString& Open);
		void Rehearse();
		FWidget ReportView() const;
		FString NameFrom(const TCHAR* Control);

		// The release tools, ESQLScreenMigrationsRelease.cpp
		FString PlanFile, Archive;
		FESQLReleaseProposal Proposal;
		bool bPropose = false;

		void ShowRelease(bool bProposal);
		bool Propose(FString& Error);
		void ShowProposal();
		void SaveProposal();
		void CheckSaves(int32 Suite);
		void ShowSaves(const TArray<FESQLSaveCheck>& Worlds, const TArray<FESQLSaveCheck>& Players, const TArray<FString>& Notes, const FString& Error);
	};
}
