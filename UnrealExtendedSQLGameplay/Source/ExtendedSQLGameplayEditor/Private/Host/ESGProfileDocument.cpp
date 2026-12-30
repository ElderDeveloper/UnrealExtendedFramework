// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGProfileDocument.h"
#include "ESQLCook.h"
#include "ESQLWorkbench.h"
#include "ESQLWorkbenchTab.h"
#include "Misc/Base64.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/MessageDialog.h"

namespace ESG::Page
{
	namespace
	{
		class FProfileDocument final : public IProfileDocument
		{
			FString Id, Prefix, Template, Revision, IncomingRevision;
			FESQLWorkbench Bench;
			bool bBuild;
			bool bQueued = false, bPublishing = false;
			TSharedPtr<FESQLCall> Read;

			TSharedRef<FJsonObject> Request() const
			{
				auto Args = MakeShared<FJsonObject>();
				Args->SetStringField(TEXT("prefix"), Prefix);
				Args->SetStringField(TEXT("template"), Template);
				return Args;
			}

			static bool Decode(const FJsonObject& Reply, TArray<uint8>& Data, FString& Version, FString& Error)
			{
				FString Image;
				if (Reply.TryGetStringField(TEXT("image"), Image) && FBase64::Decode(Image, Data) && !Data.IsEmpty()
					&& Reply.TryGetStringField(TEXT("revision"), Version) && !Version.IsEmpty()) return true;
				Error = TEXT("The SQL Workbench did not return a complete Gameplay document.");
				return false;
			}

		public:
			FProfileDocument(const FString& InId, const FString& InPrefix, const FESQLWorkbench& InBench, bool bInBuild)
				: Id(InId), Prefix(InPrefix), Bench(InBench), bBuild(bInBuild) {}

			virtual FString Name() const override { return Id; }

			void Published(const ESQL::FWorkbenchPublication& Change)
			{
				if (!bPublishing && FPaths::IsSamePath(Change.Source, Bench.GetSourceDirectory())
					&& FPaths::IsSamePath(Change.Work, Bench.GetWorkDirectory()))
					bQueued = true;
			}

			virtual bool Load(const TArray<uint8>& Blank, TArray<uint8>& Data, FString& Error) override
			{
				// The template is the page's own empty schema, including its rehearsal tables.
				bQueued = false;
				Read.Reset();
				IncomingRevision.Reset();
				Revision.Reset();
				Template = FBase64::Encode(Blank);
				TSharedPtr<FJsonObject> Reply;
				return Bench.Run(TEXT("projection_open"), Request(), Reply, Error)
					&& Decode(*Reply, Data, Revision, Error);
			}

			virtual bool NeedsRefresh() const override { return bQueued || Read.IsValid(); }

			virtual bool PollRefresh(TArray<uint8>& Data, FString& Error) override
			{
				if (bPublishing) return false;
				if (!Read)
				{
					if (!bQueued || Template.IsEmpty()) return false;
					bQueued = false;
					Read = Bench.Start(TEXT("projection_open"), Request());
				}
				if (!Read->Poll()) return false;
				const TSharedPtr<FESQLCall> Done = MoveTemp(Read);
				// A second publication can arrive while the first one is being read.
				// Drop that result before it can replace text or a newer draft.
				if (bQueued) return false;
				IncomingRevision.Reset();
				Error = Done->Error;
				if (Error.IsEmpty() && Done->Result) Decode(*Done->Result, Data, IncomingRevision, Error);
				if (Error.IsEmpty() && !Done->Result) Error = TEXT("The SQL Workbench did not return a document.");
				return true;
			}

			virtual void FinishRefresh(bool bAccepted) override
			{
				Revision = bAccepted ? MoveTemp(IncomingRevision) : FString();
				IncomingRevision.Reset();
			}

			virtual bool Save(const TArray<uint8>& Data, FString& Error) override
			{
				if (NeedsRefresh())
				{
					Error = TEXT("A Workbench update is pending. Your edits are kept until the update finishes.");
					return false;
				}
				if (Revision.IsEmpty())
				{
					Error = TEXT("The Workbench could not load the latest project. Resolve pending changes in SQL Workbench first.");
					return false;
				}
				TGuardValue<bool> Publishing(bPublishing, true);
				auto Args = Request();
				Args->SetStringField(TEXT("expected_revision"), Revision);
				Args->SetStringField(TEXT("image"), FBase64::Encode(Data));
				TSharedPtr<FJsonObject> Draft;
				if (!Bench.Run(TEXT("projection_apply"), Args, Draft, Error)) return false;
				if (Draft->GetIntegerField(TEXT("changed_rows")) == 0) return true;

				// Sync checks out and publishes exactly this draft. A concurrent edit must
				// never be silently published or thrown away by the Gameplay tab.
				auto Publish = MakeShared<FJsonObject>();
				Publish->SetStringField(TEXT("expected_revision"), Draft->GetStringField(TEXT("revision")));
				TSharedPtr<FJsonObject> Published;
				Revision.Reset();
				if (!Bench.Run(TEXT("sync"), Publish, Published, Error))
				{
					Error += TEXT(" Review the pending changes in SQL Workbench. Gameplay will update when you publish or discard them.");
					return false;
				}

				// The authoring changes are now durable. A build or refresh failure must
				// not cause the page to replay them against a newer revision.
				FString Warning, Source, Expected;
				TSharedPtr<FJsonObject> Current;
				if (!Published->TryGetStringField(TEXT("published_revision"), Expected)
					|| !Bench.Run(TEXT("init"), MakeShared<FJsonObject>(), Current, Warning)
					|| !Current->TryGetStringField(TEXT("source_revision"), Source) || Expected != Source
					|| !Current->TryGetStringField(TEXT("revision"), Revision) || Revision.IsEmpty())
				{
					Revision.Reset();
					bQueued = true;
					Warning = TEXT("The Workbench changed during refresh. Gameplay will check for updates. ") + Warning;
				}
				else if (bBuild)
				{
					TArray<FString> Notes;
					if (!UESQLCookLibrary::BuildSQLCatalog(Bench.GetSourceDirectory(), Notes, Warning))
						Warning = TEXT("Build SQL Catalogs again before opening a world. ") + Warning;
				}
				if (!Warning.IsEmpty())
					FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(TEXT("Saved to SQL Workbench. ") + Warning));
				return true;
			}
		};

		class FUnavailableDocument final : public IProfileDocument
		{
			FString Reason;
		public:
			explicit FUnavailableDocument(const FText& Error) : Reason(Error.ToString()) {}
			virtual FString Name() const override { return TEXT("unavailable"); }
			virtual bool Load(const TArray<uint8>&, TArray<uint8>&, FString& Error) override { Error = Reason; return false; }
			virtual bool Save(const TArray<uint8>&, FString& Error) override { Error = Reason; return false; }
		};
	}

	TSharedRef<IProfileDocument> WorkbenchDocument(const FString& Id, const FString& Prefix,
		const FESQLWorkbench& Bench, bool bBuildCatalog)
	{
		const TSharedRef<FProfileDocument> Document = MakeShared<FProfileDocument>(Id, Prefix, Bench, bBuildCatalog);
		ESQL::OnWorkbenchPublished().AddSP(Document, &FProfileDocument::Published);
		return Document;
	}

	TSharedPtr<IProfileDocument> ConfiguredDocument()
	{
		FString Id, Prefix, Source;
		GConfig->GetString(TEXT("ExtendedSQLGameplay"), TEXT("WorkbenchProfile"), Id, GGameIni);
		Id.TrimStartAndEndInline();
		if (Id.IsEmpty()) return nullptr;
		FText Error;
		if (!ESQL::ResolveWorkbenchProfile(Id, Source, Error)) return MakeShared<FUnavailableDocument>(Error);
		if (!GConfig->GetString(TEXT("ExtendedSQLGameplay"), TEXT("WorkbenchPrefix"), Prefix, GGameIni))
			Prefix = TEXT("gameplay_");
		return WorkbenchDocument(Id, Prefix.TrimStartAndEnd(), FESQLWorkbench::ForSource(Source), true);
	}
}
