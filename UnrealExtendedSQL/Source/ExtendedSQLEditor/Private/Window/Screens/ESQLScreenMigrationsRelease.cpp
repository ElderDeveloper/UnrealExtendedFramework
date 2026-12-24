// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/Screens/ESQLScreenMigrations.h"

#include "ESQLArchivePlan.h"
#include "ESQLPersistence.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"
#include "Window/Screens/ESQLScreenChanges.h"

/** The release tools of the plugin on the open project: a proposal for the next release, and the upgrade of archived saves. */
namespace ESQL::Window
{
void FMigrationsScreen::ShowRelease(bool bProposal)
{
	bPropose = bProposal;
	const auto& Suites = GetDefault<UESQLReleaseSettings>()->Suites;
	const auto Absolute = [](const FString& Path) { return Path.IsEmpty() ? FString() : FPaths::ConvertRelativePathToFull(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()), Path); };
	if (PlanFile.IsEmpty() && !Suites.IsEmpty()) PlanFile = Absolute(Suites[0].PlanFile);
	if (Archive.IsEmpty() && !Suites.IsEmpty()) Archive = Absolute(Suites[0].ArchiveDirectory);
	FItems Body = {P(bProposal ? TEXT("The release plan lists every version of the game's saves. When the world's tables differ from its last release, the next one is proposed and tried on an empty save. The plan file stays as it is.")
		: TEXT("Every archived save is copied and upgraded to the tables of this draft. The saves stay as they are."))};
	if (!bProposal)
		for (int32 I = 0; I < Suites.Num(); ++I)
			Body.Add(Btn(FString::Printf(TEXT("releaseSuite:%d"), I), TEXT("Run the configured check · ") + FPaths::GetCleanFilename(Suites[I].PlanFile), TEXT("valid"), TEXT("navline"), ShortPath(Absolute(Suites[I].PlanFile))));
	Body.Add(Btn(TEXT("releasePlan"), PlanFile.IsEmpty() ? FString(TEXT("Choose the release plan…")) : TEXT("Release plan · ") + FPaths::GetCleanFilename(PlanFile), TEXT("file"), TEXT("navline"), PlanFile.IsEmpty() ? FString() : ShortPath(PlanFile)));
	if (!bProposal)
		Body.Add(Btn(TEXT("releaseFolder"), Archive.IsEmpty() ? FString(TEXT("Choose the folder with archived saves…")) : TEXT("Archived saves · ") + FPaths::GetCleanFilename(Archive), TEXT("book"), TEXT("navline"), Archive.IsEmpty() ? FString() : ShortPath(Archive)));
	if (!Id.IsEmpty()) Body.Add(Check(TEXT("#releaseWith"), TEXT("Use the migration ") + Id, W.Recall(TEXT("release with"), TEXT("true")) == TEXT("true")));
	Body.Add(ModalBtns(TEXT("releaseRun"), bProposal ? TEXT("Compare") : TEXT("Check saves"), PlanFile.IsEmpty() || (!bProposal && Archive.IsEmpty())));
	W.Modal(bProposal ? TEXT("Propose a release") : TEXT("Check archived saves"), Body);
}

/** The plan with the draft's world as its next release. The open migration becomes its script when the user wants that. */
bool FMigrationsScreen::Propose(FString& Error)
{
	Proposal = {};
	FESQLWorldPlan Plan;
	if (!Archive::ReadPlan(PlanFile, Plan, true)) { Error = TEXT("This file is not a valid release plan: ") + ShortPath(PlanFile); return false; }
	const auto World = W.Call(TEXT("release_info"), nullptr, &Error);
	if (!World) return false;
	if (Plan.ProfileId != Str(*World, TEXT("profile"))) { Error = FString::Printf(TEXT("The plan belongs to the project %s, and this one is %s."), *Plan.ProfileId, *Str(*World, TEXT("profile"))); return false; }
	if (!UESQLReleaseLibrary::ProposeSQLRelease(Plan, Str(*World, TEXT("schema")), Proposal, Error)) return false;
	if (!Proposal.bChanged || Id.IsEmpty() || W.Recall(TEXT("release with")) != TEXT("true")) return true;
	FESQLRelease& Next = Proposal.ProposedPlan.Releases.Last();
	Next.Migration = Saved;
	Next.MigrationName = Id + TEXT(".sql");
	Next.ExpectedChecksum = FESQLWorld::Checksum(Next);
	FESQLUpgradeReport Fresh;
	return UESQLPersistenceLibrary::PreviewSQLUpgrade(Proposal.ProposedPlan, {}, Fresh, Error);
}

void FMigrationsScreen::ShowProposal()
{
	FString Error;
	if (!Propose(Error)) { W.Fail(Error); return; }
	const auto& Releases = Proposal.ProposedPlan.Releases;
	if (!Proposal.bChanged)
	{
		W.Modal(TEXT("No new release"), {P(FString::Printf(TEXT("The world has the same tables as release %d. Saves of the game need no upgrade."), Releases.Last().Version)),
			Btn(TEXT("dismiss"), TEXT("Done"), {}, TEXT("primary"))});
		return;
	}
	const FESQLRelease& Next = Releases.Last();
	const FString Old = Releases.Num() > 1 ? Releases[Releases.Num() - 2].Schema : FString();
	W.Modal(TEXT("Proposed release"), {Notice(FString::Printf(TEXT("The world's tables differ from release %d. An empty save of release %d passed."), Next.Version - 1, Next.Version)),
		SimpleGrid({TEXT("Release"), TEXT("Value")}, {{TEXT("Version"), Next.Version}, {TEXT("Script"), Next.Migration.IsEmpty() ? FString(TEXT("None. Rows are copied by column name")) : Next.MigrationName}, {TEXT("Checksum"), Next.ExpectedChecksum}}),
		Section(TEXT("Tables"), {Panes({{TEXT("Last release"), TEXT("mute"), Old.IsEmpty() ? FString(TEXT("Absent")) : Old.TrimStartAndEnd()}, {TEXT("Draft"), TEXT("mute"), Next.Schema.TrimStartAndEnd()}})}),
		P(TEXT("Review copy rules and renames in the saved plan before you adopt it. Check archived saves runs the upgrade on real ones."), TEXT("mute small")),
		Row({Grow(), Btn(TEXT("dismiss"), TEXT("Close")), Btn(TEXT("releaseSave"), TEXT("Save the proposed plan…"), TEXT("save"), TEXT("primary"))})}, TEXT("wide"));
}

void FMigrationsScreen::SaveProposal()
{
	FString File, Text;
	if (!W.Outside.SaveFile(TEXT("Save the proposed plan"), FPaths::GetPath(PlanFile), FPaths::GetBaseFilename(PlanFile) + TEXT("-proposed.json"), TEXT("Release plan|*.json"), File)) return;
	// The plan reader wants the exact names of the properties.
	const auto Plan = MakeShared<FJsonObject>();
	if (!FJsonObjectConverter::UStructToJsonObject(FESQLWorldPlan::StaticStruct(), &Proposal.ProposedPlan, Plan, 0, 0, nullptr, EJsonObjectConversionFlags::SkipStandardizeCase)
		|| !FJsonSerializer::Serialize(Plan, TJsonWriterFactory<>::Create(&Text)) || !FFileHelper::SaveStringToFile(Text, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		W.Fail(TEXT("The plan could not be written: ") + File);
		return;
	}
	W.CloseModal();
	W.Tell(TEXT("Saved the proposed plan to ") + ShortPath(File) + TEXT("."));
}

void FMigrationsScreen::CheckSaves(int32 Index)
{
	FString Error;
	TArray<FESQLSaveCheck> Worlds;
	const auto& Suites = GetDefault<UESQLReleaseSettings>()->Suites;
	if (Suites.IsValidIndex(Index))
	{
		FESQLReleaseReview Review;
		if (!UESQLReleaseLibrary::CheckSQLReleaseSuite(Suites[Index], Review, Error) && Review.Worlds.IsEmpty() && Review.Players.IsEmpty()) { W.Fail(Error); return; }
		ShowSaves(Review.Worlds, Review.Players, Review.Uncovered, Error);
		return;
	}
	if (!Propose(Error)) { W.Fail(Error); return; }
	if (!UESQLPersistenceLibrary::CheckSQLSaveArchive(Proposal.ProposedPlan, Archive, Worlds, Error, TEXT("db")) && Worlds.IsEmpty()) { W.Fail(Error); return; }
	ShowSaves(Worlds, {}, {}, Error);
}

void FMigrationsScreen::ShowSaves(const TArray<FESQLSaveCheck>& Worlds, const TArray<FESQLSaveCheck>& Players, const TArray<FString>& Notes, const FString& Error)
{
	TArray<TArray<FCell>> Lines;
	FString Problems;
	int32 Failed = 0;
	for (const auto* List : {&Worlds, &Players})
		for (const FESQLSaveCheck& Item : *List)
		{
			const auto& Up = Item.Upgrade;
			Lines.Add({FPaths::GetCleanFilename(Item.File), Item.bPassed ? FString::Printf(TEXT("%d → %d"), Up.SourceVersion, Up.Version) : FString(TEXT("")),
				Item.bPassed ? TEXT("Passed") : TEXT("Failed"), Up.RemovedColumns.IsEmpty() ? FString() : FString::Join(Up.RemovedColumns, TEXT(", "))});
			if (Item.bPassed) continue;
			++Failed;
			Problems += (Problems.IsEmpty() ? TEXT("") : TEXT("\n")) + FPaths::GetCleanFilename(Item.File) + TEXT(": ") + Item.Error;
		}
	W.Modal(Failed ? Plural(Failed, TEXT("save")) + TEXT(" cannot be upgraded") : FString(TEXT("All archived saves can be upgraded")),
		{SimpleGrid({TEXT("Save"), TEXT("Release"), TEXT("Result"), TEXT("Lost columns")}, Lines),
			Failed ? Notice(Problems, TEXT("warn")) : Error.IsEmpty() ? None() : Notice(Error, TEXT("warn")),
			Notes.IsEmpty() ? None() : Section(TEXT("Not covered by these saves"), {Pre(FString::Join(Notes, TEXT("\n")), TEXT("small"))}, false),
			Btn(TEXT("dismiss"), TEXT("Done"), {}, TEXT("primary"))}, TEXT("wide"));
}
}
