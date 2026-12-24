// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/Screens/ESQLScreenChanges.h"

#include "Editor.h"
#include "ESQLCodegen.h"
#include "ESQLCook.h"
#include "ESQLDesign.h"
#include "ESQLExtensions.h"
#include "ESQLPolicy.h"
#include "ESQLProperties.h"
#include "ESQLPropertyData.h"
#include "HAL/FileManager.h"
#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "ISourceControlState.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/SoftObjectPath.h"

/** Publish writes the project's files, Validate runs every check there is, Build makes the shipped catalog. */
namespace ESQL::Window
{
/** Everything that has to be settled before files are written. */
bool FChangesScreen::Ready()
{
	W.Reload(); // The files on disk may have changed a moment ago.
	if (!W.Project.Problem.IsEmpty() || W.Project.Conflicts)
	{
		W.Go(TEXT("sync"));
		W.Fail(W.Project.Conflicts ? FString(TEXT("Resolve the conflicts in Changes first.")) : W.Project.Problem);
		return false;
	}
	return true;
}

/** The files and the SQL of the publication. What the user confirms here is exactly what is written. */
void FChangesScreen::ShowPublish(const FString& Error)
{
	Plan = W.Call(TEXT("preview"));
	if (!Plan) return;
	const FCells& Written = Items(*Plan, TEXT("written"));
	const FString Heading = bThenBuild ? TEXT("Publish and build?") : TEXT("Publish changes?");
	if (Written.IsEmpty()) { W.CloseModal(); W.Tell(TEXT("The files already say the same. There is nothing to publish.")); return; }
	TArray<TArray<FCell>> Lines;
	constexpr int32 Most = 100;
	for (int32 I = 0; I < FMath::Min(Written.Num(), Most); ++I) Lines.Add({Written[I]->AsArray()[0]->AsString(), Written[I]->AsArray()[1]->AsString()});
	const FString Sql = Str(*Plan, TEXT("sql"));
	constexpr int32 Room = 20000;
	W.Modal(Heading, {P(TEXT("Writes ") + Plural(Written.Num(), TEXT("file")) + TEXT(" into ") + ShortPath(W.Bench.GetSourceDirectory()) + TEXT(". The draft and its undo history end here.")),
		SimpleGrid({TEXT("File"), TEXT("Change")}, Lines), Written.Num() > Most ? Mute(FString::Printf(TEXT("and %d more files"), Written.Num() - Most)) : None(),
		Section(TEXT("SQL of the changes"), {Pre(Sql.IsEmpty() ? FString(TEXT("No SQL")) : Sql.Left(Room), TEXT("small")),
			Sql.Len() > Room ? Mute(TEXT("The first 20,000 characters. The files get everything.")) : None()}, false), CheckoutState(),
		ModalBtns(TEXT("syncOk"), bThenBuild ? TEXT("Publish and build") : TEXT("Publish"))}, TEXT("wide"));
	if (!Error.IsEmpty()) W.Fail(Error);
}

void FChangesScreen::Publish()
{
	if (!Plan) return;
	FString Error;
	const int32 Files = Items(*Plan, TEXT("written")).Num();
	const auto Done = W.Call(TEXT("sync"), Json({{TEXT("expected_revision"), Str(*Plan, TEXT("revision"))}}), &Error);
	if (Done)
	{
		Plan.Reset();
		W.CloseModal();
		W.Redraw();
		W.Tell(TEXT("Published ") + Plural(Files, TEXT("file")) + TEXT("."));
		if (bThenBuild) W.Busy(TEXT("Building the catalog"), [this] { BuildNow(); });
		bThenBuild = false;
		return;
	}
	const auto Status = W.Call(TEXT("status"));
	if (Status && Flag(*Status, TEXT("pending")))
	{
		// Some files are written and some are not. Only Recover leads out of that.
		W.Dispatch(TEXT("recover"));
		W.Fail(Error);
		return;
	}
	// Nothing was written. Show the review as it is now, with the reason.
	W.Reload();
	if (!W.Project.Problem.IsEmpty() || W.Project.Conflicts) { W.CloseModal(); W.Go(TEXT("sync")); return; }
	ShowPublish(Error);
}

/** What source control says about the files, without asking its server. Publishing asks it again and checks them out. */
FWidget FChangesScreen::CheckoutState() const
{
	const auto Line = [](const FString& Words, const TCHAR* Class = TEXT("mute small")) { return P(Words, Class); };
	const FCells& Written = Review ? Items(*Review, TEXT("written")) : FCells();
	TArray<FString> Locked;
	for (const auto& Entry : Written)
		if (const FString File = W.Bench.GetSourceDirectory() / Entry->AsArray()[0]->AsString(); IFileManager::Get().IsReadOnly(*File)) Locked.Add(Entry->AsArray()[0]->AsString());
	auto& Module = ISourceControlModule::Get();
	const bool bOn = Module.IsEnabled();
	auto& Provider = Module.GetProvider();
	if (!bOn || !Provider.UsesCheckout())
	{
		const FString Name = bOn ? Provider.GetName().ToString() : FString();
		if (!Locked.IsEmpty())
			return Line(Plural(Locked.Num(), TEXT("file")) + TEXT(" can only be read, for example ") + Locked[0] + TEXT(". Make them writable, or connect the editor to your source control."), TEXT("small gold"));
		return Line(bOn ? Name + TEXT(" needs no checkout. All files can be written.") : FString(TEXT("The editor is not connected to source control. All files can be written.")));
	}
	if (!Provider.IsAvailable()) return Line(Provider.GetName().ToString() + TEXT(" is offline. Reconnect before publishing."), TEXT("small gold"));
	int32 Ours = 0, Free = 0;
	FString Other;
	for (const auto& Entry : Written)
	{
		const FString File = W.Bench.GetSourceDirectory() / Entry->AsArray()[0]->AsString();
		const auto State = Provider.GetState(File, EStateCacheUsage::Use);
		FString Who;
		if (State && State->IsCheckedOutOther(&Who)) Other = Entry->AsArray()[0]->AsString() + TEXT(" is checked out by ") + Who + TEXT(".");
		else if (State && (State->IsCheckedOut() || State->IsAdded())) ++Ours;
		else ++Free;
	}
	if (!Other.IsEmpty()) return Line(Other + TEXT(" Publishing waits until it is free."), TEXT("small gold"));
	return Line(Provider.GetName().ToString() + TEXT(". Publishing checks out ") + Plural(Free, TEXT("file")) + TEXT(", ") + LexToString(Ours) + TEXT(" are yours already."));
}

/** Finds the row, table, query or asset that a message talks about, so the user can go there with one click. */
FChangesScreen::FFault FChangesScreen::Locate(const FString& Check, const FString& Text, const FJsonObject* Candidate) const
{
	FFault Fault;
	Fault.Check = Check;
	Fault.Text = Text;
	const auto Position = [&Text](const FString& Name)
	{
		const auto Word = [](TCHAR C) { return FChar::IsAlnum(C) || C == '_'; };
		for (int32 At = Text.Find(Name, ESearchCase::CaseSensitive); At != INDEX_NONE; At = Text.Find(Name, ESearchCase::CaseSensitive, ESearchDir::FromStart, At + 1))
			if ((At == 0 || !Word(Text[At - 1])) && (At + Name.Len() >= Text.Len() || !Word(Text[At + Name.Len()]))) return At;
		return static_cast<int32>(INDEX_NONE);
	};
	if (Text.StartsWith(TEXT("/")))
	{
		Fault.Asset = Text;
		int32 End = 0;
		if (Text.FindChar(TEXT(' '), End)) Fault.Asset.LeftInline(End);
		if (Fault.Asset.FindChar(TEXT(':'), End)) Fault.Asset.LeftInline(End);
		return Fault;
	}
	int32 Best = MAX_int32;
	for (const FTableInfo& Item : W.Project.Tables)
	{
		const int32 At = Position(Item.Name);
		if (At == INDEX_NONE || At >= Best) continue;
		Best = At;
		Fault.Table = Item.Name;
		Fault.Command = (Text.Contains(TEXT("polic")) ? TEXT("rulesFor:") : TEXT("open:")) + Item.Name;
	}
	for (const FQueryInfo& Item : W.Project.Queries)
		if (const int32 At = Position(Item.Id); At != INDEX_NONE && At < Best) { Best = At; Fault.Table.Reset(); Fault.Command = TEXT("open:") + Item.Id; }
	// "mission.icon [beacon] has ..." and "progress[..].state ..." name a row by its key.
	const auto State = Candidate ? Member(*Candidate, TEXT("candidate")) : nullptr;
	const auto Tables = State ? Member(*State, TEXT("tables")) : nullptr;
	const auto Info = Tables && !Fault.Table.IsEmpty() ? Member(*Tables, *Fault.Table) : nullptr;
	const int32 Open = Text.Find(TEXT("[")), Close = Open == INDEX_NONE ? INDEX_NONE : Text.Find(TEXT("]"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Open);
	if (!Info || Close == INDEX_NONE) return Fault;
	const TArray<FString> Columns = Strings(*Info, TEXT("columns")), Keys = Strings(*Info, TEXT("keys"));
	for (const auto& Row : Items(*Info, TEXT("rows")))
	{
		FCells Key;
		for (const FString& Id : Keys) Key.Add(Row->AsArray()[Columns.IndexOfByKey(Id)]);
		// The end of the key is unknown, because a key can hold a bracket itself.
		if (Text.Mid(Open + 1).StartsWith(Properties::RowKey(Key) + TEXT("]"), ESearchCase::CaseSensitive)) { Fault.Key = Key; break; }
	}
	return Fault;
}

void FChangesScreen::GoTo(int32 Index)
{
	if (!Faults.IsValidIndex(Index)) return;
	const FFault Fault = Faults[Index];
	W.CloseModal();
	if (!Fault.Asset.IsEmpty())
	{
		UObject* Asset = FSoftObjectPath(Fault.Asset).TryLoad();
		if (!Asset || !GEditor || !GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Asset)) W.Fail(TEXT("This asset could not be opened: ") + Fault.Asset);
	}
	else if (!Fault.Key.IsEmpty()) W.OpenTable(Fault.Table, Fault.Key);
	else if (!Fault.Command.IsEmpty()) W.Dispatch(Fault.Command);
}

void FChangesScreen::Validate()
{
	Faults.Reset();
	W.Reload();
	TArray<TArray<FCell>> Lines;
	FString Error;
	const auto Check = [&](const FString& Name, bool bPassed, const FJsonObject* Candidate, const FString& Text, const FString& Result = TEXT("Passed"))
	{
		Lines.Add({Name, bPassed ? Result : FString(TEXT("Failed"))});
		if (!bPassed) Faults.Add(Locate(Name, Text, Candidate));
	};
	if (!W.Project.Problem.IsEmpty()) Check(TEXT("Files on disk"), false, nullptr, W.Project.Problem);
	const auto Reply = W.Call(TEXT("validate"), nullptr, &Error);
	if (!Reply) Check(TEXT("Compile the draft"), false, nullptr, Error);
	else for (const auto& Item : Items(*Reply, TEXT("checks"))) Lines.Add({Item->AsArray()[0]->AsString(), Item->AsArray()[1]->AsString()});

	// What only the editor can tell. It looks at the draft with every row.
	TSharedPtr<FJsonObject> Candidate;
	W.Bench.Run(TEXT("preview"), MakeShared<FJsonObject>(), Candidate, Error);
	if (Reply && !(Candidate && Candidate->HasField(TEXT("candidate")))) Check(TEXT("Checks of the editor"), false, nullptr, Error);
	else if (Reply)
	{
		const FJsonObject* Draft = Candidate.Get();
		const bool bFields = FESQLExtensions::CheckCandidate(*Draft, Error);
		Check(TEXT("Project extensions"), bFields, Draft, Error);
		const bool bAssets = ValidateProperties(W.Bench, Error, nullptr, Draft);
		Check(TEXT("Asset references"), bAssets, Draft, Error);
		const bool bLinks = UESQLDesignLibrary::ValidateSQLRelationships(W.Bench.GetSourceDirectory(), W.Bench.GetWorkDirectory(), {}, Error);
		Check(TEXT("Relationships"), bLinks, Draft, Error);
		FString Reason;
		const auto World = W.Call(TEXT("release_info"), nullptr, &Reason);
		const auto Texts = World ? W.Call(TEXT("file_read"), Json({{TEXT("folder"), TEXT("policies")}}), &Reason) : nullptr;
		const auto Files = Texts ? Member(*Texts, TEXT("files")) : nullptr;
		if (!Files) Check(TEXT("Replication rules in the game"), false, Draft, Reason); // A check that cannot run has not passed.
		else
		{
			TArray<FString> Policies;
			for (const auto& File : Files->Values) Policies.Add(File.Value->AsString());
			FESQLPolicy Compiled;
			const auto Result = Compiled.Compile(Str(*World, TEXT("schema")), Policies);
			Check(TEXT("Replication rules in the game"), Result.IsSuccess(), Draft, Result.Message);
		}
	}
	TArray<FString> Problems, Notes;
	UESQLCodegen::ValidateSQLUsage(Problems, Notes, false);
	Lines.Add({TEXT("Blueprint usage"), Problems.IsEmpty() ? FString(TEXT("Passed")) : Plural(Problems.Num(), TEXT("problem"))});
	for (const FString& Problem : Problems) Faults.Add(Locate(TEXT("Blueprint usage"), Problem, nullptr));

	FItems Body = {Row({Ic(TEXT("valid"), Faults.IsEmpty() ? TEXT("green") : TEXT("gold")), Text(TEXT("SQLite ") + W.Project.SQLite + TEXT(" · scratch copy"), Faults.IsEmpty() ? TEXT("green") : TEXT("gold"))}),
		SimpleGrid({TEXT("Check"), TEXT("Result")}, Lines)};
	constexpr int32 Most = 20;
	for (int32 I = 0; I < FMath::Min(Faults.Num(), Most); ++I)
	{
		const FFault& Fault = Faults[I];
		const bool bPlace = !Fault.Command.IsEmpty() || !Fault.Asset.IsEmpty();
		const FString Where = !Fault.Key.IsEmpty() ? Fault.Table + TEXT(" / ") + KeyName(Fault.Key) : !Fault.Table.IsEmpty() ? Fault.Table : !Fault.Asset.IsEmpty() ? FPaths::GetBaseFilename(Fault.Asset)
			: Fault.Command.RightChop(Fault.Command.Find(TEXT(":")) + 1);
		Body.Add(Col({Notice(Fault.Check + TEXT("\n") + Fault.Text, TEXT("warn")), bPlace ? Row({Btn(FString::Printf(TEXT("place:%d"), I), TEXT("Open ") + Where, TEXT("arrow"), TEXT(""))}) : None()}, 6));
	}
	if (Faults.Num() > Most) Body.Add(Mute(FString::Printf(TEXT("and %d more problems"), Faults.Num() - Most)));
	if (!Notes.IsEmpty()) Body.Add(Section(TEXT("Notes about Blueprints"), {Pre(FString::Join(Notes, TEXT("\n")).Left(8000), TEXT("small"))}, false));
	Body.Append({P(TEXT("This checks the current draft. Nothing in the project changes."), TEXT("mute small")), Btn(TEXT("dismiss"), TEXT("Done"), {}, TEXT("primary"))});
	W.Modal(Faults.IsEmpty() ? FString(TEXT("Validation passed")) : TEXT("Validation found ") + Plural(Faults.Num(), TEXT("problem")), Body, Faults.IsEmpty() ? TEXT("") : TEXT("wide"));
}

/** The shipped catalog comes from the published files. Both ways out of an unpublished draft are offered. */
void FChangesScreen::Build(const FString& How)
{
	if (How == TEXT("ask"))
	{
		if (W.Project.Conflicts || !W.Project.Problem.IsEmpty()) { W.Go(TEXT("sync")); W.Fail(W.Project.Conflicts ? FString(TEXT("Resolve the conflicts in Changes first.")) : W.Project.Problem); return; }
		if (W.Project.Changes)
		{
			W.Modal(TEXT("Publish and build?"), {P(FString::Printf(TEXT("The shipped catalog is built from the published files. The draft has %s that %s not published yet."),
				*Plural(W.Project.Changes, TEXT("change")), W.Project.Changes == 1 ? TEXT("is") : TEXT("are"))),
				Row({Grow(), Btn(TEXT("dismiss"), TEXT("Cancel")), Btn(TEXT("buildPublished"), TEXT("Build without them"), {}, TEXT("")), Btn(TEXT("buildPublish"), TEXT("Publish and build"), {}, TEXT("primary"))})});
			return;
		}
	}
	if (How == TEXT("buildPublish"))
	{
		bThenBuild = true;
		W.Busy(TEXT("Preparing the publication"), [this] { if (Ready()) ShowPublish(); else bThenBuild = false; });
		return;
	}
	if (How == TEXT("buildSetup"))
	{
		W.Busy(TEXT("Setting up the build"), [this]
		{
			TArray<FString> Notes;
			FString Error;
			if (!UESQLCookLibrary::AddSQLProject(W.Bench.GetSourceDirectory(), Notes, Error)) { W.Fail(Error); return; }
			BuildNow();
		});
		return;
	}
	W.Busy(TEXT("Building the catalog"), [this] { BuildNow(); });
}

void FChangesScreen::BuildNow()
{
	const FString Source = W.Bench.GetSourceDirectory();
	if (!UESQLCookLibrary::IsSQLProjectConfigured(Source))
	{
		W.Modal(TEXT("Set up the build?"), {P(TEXT("The game does not build this project yet. Setting it up adds the folder to the cooking settings and packs the catalog with the game. After that every cook builds it as well.")),
			Pre(ShortPath(Source) + TEXT("\n\nChanges Config/DefaultEditor.ini and Config/DefaultGame.ini"), TEXT("small")), ModalBtns(TEXT("buildSetup"), TEXT("Set up and build"))});
		return;
	}
	const FString Old = W.Project.Build;
	TArray<FString> Notes;
	FString Error;
	if (!UESQLCookLibrary::BuildSQLCatalog(Source, Notes, Error))
	{
		if (W.HasModal()) W.Fail(Error);
		else W.Modal(TEXT("The build failed"), {Notice(Error, TEXT("warn")), P(TEXT("The last catalog stays as it is. Validate lists every problem with a way to its place."), TEXT("mute small")),
			Row({Grow(), Btn(TEXT("dismiss"), TEXT("Close")), Btn(TEXT("validate"), TEXT("Validate draft"), TEXT("valid"), TEXT("primary"))})});
		return;
	}
	W.CloseModal();
	W.Reload();
	W.Tell((Old == W.Project.Build ? TEXT("The catalog is up to date. Revision ") : TEXT("Built revision ")) + W.Project.Build + TEXT("."));
}
}
