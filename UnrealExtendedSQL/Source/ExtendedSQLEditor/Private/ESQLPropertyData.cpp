// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPropertyData.h"

#include "AssetRegistry/AssetData.h"
#include "Containers/Ticker.h"
#include "ESQLCook.h"
#include "ESQLDesign.h"
#include "ESQLReferenceLibrary.h"
#include "HAL/FileManager.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"

namespace ESQL::Properties
{
	FSimpleMulticastDelegate OnCatalogChanged;
	namespace
	{
		/** One refresh asks for the catalog once per visible picker. All of them share a failed attempt, later ones try again. */
		struct FFailure
		{
			FString Reason;
			double Until = 0;

			bool Repeats(FString& Error) const
			{
				if (FPlatformTime::Seconds() >= Until) return false;
				Error = Reason;
				return true;
			}

			void Remember(const FString& Error)
			{
				Reason = Error;
				Until = FPlatformTime::Seconds() + 2;
			}
		};

		struct FWorkspace
		{
			FESQLWorkbench Bench;
			FString Profile;
			TSharedPtr<FTable> Current;
			TSharedPtr<FCatalog> Cache;
			FFailure Failure;
		};

		// The last explicitly selected workspace for each profile owns that profile's edits.
		TArray<FWorkspace> Workspaces;

		struct FPublished
		{
			FString Stamp;
			TSharedPtr<FCatalog> Catalog;
			FFailure Failure;
		};
		TMap<FString, FPublished> Published;

		// Where a moved asset is now, and the path that the drafts still contain. Moving a folder reports each asset on
		// its own, so collect them and let the tool review every draft once.
		TMap<FString, FString> Moves;
		TSet<FString> MovedFrom;
		FTSTicker::FDelegateHandle MovesHandle;

		bool Registered(TMap<FString, FESQLWorkbench>& Result, FString& Error)
		{
			for (const FString& Path : GetDefault<UESQLCookSettings>()->SourceDirectories)
			{
				const auto Bench = FESQLWorkbench::ForSource(FPaths::IsRelative(Path) ? FPaths::ProjectDir() / Path : Path);
				FString Json, Id;
				FDocument Object;
				if (Path.IsEmpty() || !FFileHelper::LoadFileToString(Json, *(Bench.GetSourceDirectory() / TEXT("profile.json"))) ||
					!EFJson::ParseObject(Json, Object) || !Object->TryGetStringField(TEXT("id"), Id) || Id.IsEmpty() ||
					Result.Contains(Id))
				{
					Error = TEXT("Missing or duplicate SQL profile in ") + Path;
					return false;
				}
				Result.Add(Id, Bench);
			}
			return true;
		}
	}

	FString FolderStamp(const FString& Root)
	{
		TArray<FString> Files;
		IFileManager::Get().IterateDirectoryStatRecursively(*Root, [&Files](const TCHAR* Path, const FFileStatData& Stat)
		{
			if (!Stat.bIsDirectory) Files.Add(FString::Printf(TEXT("%s|%lld|%lld"), Path, Stat.FileSize, Stat.ModificationTime.GetTicks()));
			return true;
		});
		Files.Sort();
		return FString::Join(Files, TEXT("\n"));
	}

	FString Hex(const FString& Value)
	{
		const FTCHARToUTF8 Encoded(*Value);
		return BytesToHex(reinterpret_cast<const uint8*>(Encoded.Get()), Encoded.Length());
	}

	FString EditedText(const FText& Edited, const FString& Original)
	{
		// Slate starts a new line at each of these characters and joins the lines with the platform's own ending.
		const auto Plain = [](const FString& Text)
		{
			FString Result;
			for (int32 I = 0; I < Text.Len(); ++I)
				if (Text[I] != '\r' || I + 1 == Text.Len() || Text[I + 1] != '\n')
					Result += FChar::IsLinebreak(Text[I]) ? TCHAR('\n') : Text[I];
			return Result;
		};
		const FString Text = Plain(Edited.ToString());
		if (Exact(Text, Plain(Original))) return Original;
		return Original.Contains(TEXT("\r\n")) ? Text.Replace(TEXT("\n"), TEXT("\r\n")) : Text;
	}

	FString RowKey(const FValues& Key)
	{
		if (Key.Num() == 1 && Read(*Key[0]->AsObject(), TEXT("type")) == TEXT("text"))
		{
			const FString Text = Read(*Key[0]->AsObject(), TEXT("value"));
			// ANY keys can mix raw text and typed values. Escape the tuple prefix by encoding
			// that text as a one-element typed tuple too, preserving the original SQL value.
			if (!Text.StartsWith(TEXT("{\"key\":"), ESearchCase::CaseSensitive)) return Text;
		}
		const auto Tuple = MakeShared<FJsonObject>();
		Tuple->SetArrayField(TEXT("key"), Key);
		return UEFJsonLibrary::JsonObjectToString(FEFJsonObject(Tuple));
	}

	FString Token(const FESQLRowRef& Row)
	{
		// Delimiters cannot occur in hex. Case-folding by registry tag indices cannot merge IDs.
		return Row.Token();
	}

	bool ReadReference(const FString& Serialized, FESQLRowRef& Ref)
	{
		Ref = FESQLRowRef();
		return Serialized.IsEmpty() ||
			FESQLRowRef::StaticStruct()->ImportText(*Serialized, &Ref, nullptr, PPF_None, GWarn, TEXT("ESQLRowRef")) != nullptr;
	}

	FString ExportReference(const FESQLRowRef& Ref)
	{
		FString Result;
		FESQLRowRef::StaticStruct()->ExportText(Result, &Ref, nullptr, nullptr, PPF_None, nullptr);
		return Result;
	}

	FTable::FTable(const FDocument& Data) : Page(Data)
	{
		Page->TryGetStringArrayField(TEXT("columns"), Columns);
		Page->TryGetStringArrayField(TEXT("keys"), Keys);
		const FDocument* Meta;
		Metadata = Page->TryGetObjectField(TEXT("metadata"), Meta) ? *Meta : MakeShared<FJsonObject>();
	}

	FValues FTable::Project(const FValues& Row, const TArray<FString>& Fields) const
	{
		FValues Result;
		for (const FString& Column : Fields)
		{
			const int32 Index = Columns.IndexOfByKey(Column);
			if (!Row.IsValidIndex(Index)) return {};
			Result.Add(Row[Index]);
		}
		return Result;
	}

	static bool Matches(const FESQLRowFilter& Filter, const FValues& Row, int32 Index)
	{
		if (!Row.IsValidIndex(Index)) return false;
		const auto Cell = Row[Index]->AsObject();
		if (Read(*Cell, TEXT("type")) == TEXT("null")) return false;
		FString Value = Read(*Cell, TEXT("value"));
		const bool bCompare = !Filter.Value.IsEmpty() || Filter.bMatchEmptyString;
		if (!Filter.JsonPath.IsEmpty())
		{
			TSharedPtr<FJsonObject> Root;
			TSharedPtr<FJsonValue> Member;
			if (!EFJson::ParseObject(Value, Root) || !EFJson::ResolvePath(Root, Filter.JsonPath, Member) ||
				!Member || Member->IsNull()) return false;
			if (!bCompare) return true;
			if (Member->Type == EJson::Object || Member->Type == EJson::Array) return false;
			Value = Member->Type == EJson::String ? Member->AsString() : EFJson::ValueToString(Member);
		}
		return !bCompare || Exact(Filter.Value, Value);
	}

	TArray<FChoice> FTable::Choices(const FString& Label, const TArray<FString>& Target, const FESQLRowFilter* Filter) const
	{
		TArray<FChoice> Out;
		if (Keys.IsEmpty() && Target.IsEmpty()) return Out;
		const int32 FilterIndex = Filter ? Columns.IndexOfByKey(Filter->Column) : INDEX_NONE;
		const bool bFiltered = Filter && (!Filter->Column.IsEmpty() || !Filter->JsonPath.IsEmpty() ||
			!Filter->Value.IsEmpty() || Filter->bMatchEmptyString);
		const int32 LabelIndex = Columns.IndexOfByKey(Label.IsEmpty() ? Read(*Metadata, TEXT("label")) : Label);
		TSet<FString> Saved;
		const FValues* SavedKeys;
		if (Page->TryGetArrayField(TEXT("saved_keys"), SavedKeys))
		{
			for (const auto& Key : *SavedKeys) Saved.Add(Hex(RowKey(Key->AsArray())));
		}
		for (const auto& Item : Page->GetArrayField(TEXT("rows")))
		{
			const FValues& Row = Item->AsArray();
			if (bFiltered && !Matches(*Filter, Row, FilterIndex)) continue;
			const FValues Primary = Project(Row, Keys);
			FValues Values = Target.IsEmpty() ? Primary : Project(Row, Target);
			if (Values.IsEmpty() || Values.ContainsByPredicate([](const auto& V)
				{ return Read(*V->AsObject(), TEXT("type")) == TEXT("null"); })) continue;
			const FString Key = RowKey(Values);
			FString Title = Key.IsEmpty() ? TEXT("''") : Key;
			if (Row.IsValidIndex(LabelIndex)) Title += TEXT("  |  ") + Read(*Row[LabelIndex]->AsObject(), TEXT("value"));
			const bool bDraft = !Saved.Contains(Hex(RowKey(Primary)));
			if (bDraft) Title += TEXT("  [draft only]");
			Out.Add(FChoice{Key, Title, MoveTemp(Values), bDraft});
		}
		return Out;
	}

	const FJsonObject* FTable::Descriptor(const FString& Column) const
	{
		const FDocument* Specs;
		const FDocument* Desc;
		if (Metadata->TryGetObjectField(TEXT("columns"), Specs) &&
			(*Specs)->TryGetObjectField(Column, Desc)) return Desc->Get();
		return nullptr;
	}

	FOptions::FOptions(TArray<FChoice> In) : Choices(MoveTemp(In))
	{
		Labels.Reserve(Choices.Num());
		for (const FChoice& Choice : Choices) Labels.Add(MakeShared<FString>(Choice.Title));
	}

	TSharedRef<const FOptions> FCatalog::RowOptions(const FString& Table, const FString& Label, const FESQLRowFilter& Filter)
	{
		const FString Key = FString::Join(TArray<FString>{Table, Label, Filter.Column, Filter.JsonPath,
			Filter.bMatchEmptyString ? TEXT("=") : TEXT(""), Filter.Value}, TEXT("\n"));
		if (const auto Known = Offered.FindRef(Key).Pin()) return Known.ToSharedRef();
		TArray<FChoice> Choices;
		TArray<FESQLRowRef> Rows;
		for (const auto& Pair : Tables)
		{
			if (!Table.IsEmpty() && !Exact(Pair.Key, Table)) continue;
			for (FChoice& Choice : Pair.Value.Choices(Label, {}, &Filter))
			{
				FESQLRowRef& Row = Rows.AddDefaulted_GetRef();
				Row.Profile = Profile;
				Row.Table = Pair.Key;
				Row.Key = Choice.Value;
				Row.bHasKey = true;
				if (Table.IsEmpty()) Choice.Title = Pair.Key + TEXT("  /  ") + Choice.Title;
				Choice.Value = Token(Row);
				Choices.Add(MoveTemp(Choice));
			}
		}
		const auto Options = MakeShared<FOptions>(MoveTemp(Choices));
		Options->Rows = MoveTemp(Rows);
		Offered.Add(Key, Options);
		return Options;
	}

	bool FCatalog::Load(const FESQLWorkbench& Bench, FString& Error)
	{
		FDocument Reply;
		auto Request = MakeShared<FJsonObject>();
		Request->SetBoolField(TEXT("include_links"), true);
		if (!Bench.Run(TEXT("properties"), Request, Reply, Error)) return false;
		return ReadPages(*Reply, Error);
	}

	bool FCatalog::ReadPages(const FJsonObject& Reply, FString& Error)
	{
		const FValues* Pages;
		if (!Reply.TryGetStringField(TEXT("profile"), Profile) || !Reply.TryGetArrayField(TEXT("pages"), Pages))
		{
			Error = TEXT("Missing catalog metadata.");
			return false;
		}
		Tables.Reset();
		Links.Reset();
		const FValues* Items;
		if (Reply.TryGetArrayField(TEXT("links"), Items))
		{
			TSet<FString, FExactKeys> Seen;
			for (const auto& Item : *Items)
			{
				const auto Link = Item->AsObject();
				FESQLRowRef Ref;
				Ref.Profile = Profile;
				Ref.Table = Read(*Link, TEXT("table"));
				Ref.Key = RowKey(Link->GetArrayField(TEXT("key")));
				Ref.bHasKey = true;
				const FString Target = Token(Ref), Location = Read(*Link, TEXT("location"));
				bool bKnown = false;
				Seen.Add(Target + TEXT("/") + Location, &bKnown);
				if (!bKnown) Links.Add(Target, Location);
			}
		}
		for (const auto& Page : *Pages)
		{
			const auto Data = Page->AsObject();
			Tables.Add(Read(*Data, TEXT("table")), FTable(Data));
		}
		return true;
	}

	TSharedPtr<FCatalog> Lookup(const FString& Profile, FString& Error)
	{
		for (int32 I = Workspaces.Num() - 1; I >= 0; --I)
		{
			FWorkspace& Work = Workspaces[I];
			if (!Profile.IsEmpty() && !Exact(Profile, Work.Profile)) continue;
			if (!Work.Cache)
			{
				if (Work.Failure.Repeats(Error)) return nullptr;
				const auto Catalog = MakeShared<FCatalog>();
				if (!Catalog->Load(Work.Bench, Error))
				{
					Work.Failure.Remember(Error);
					return nullptr;
				}
				Work.Cache = Catalog;
			}
			return Work.Cache;
		}
		TMap<FString, FESQLWorkbench> Sources;
		if (!Registered(Sources, Error)) return nullptr;
		const FString Id = Profile.IsEmpty() && Sources.Num() == 1 ? Sources.CreateConstIterator().Key() : Profile;
		const auto* Bench = Sources.Find(Id);
		if (!Bench)
		{
			Error = TEXT("Select a profile configured in Extended SQL Cooking or open its workbench.");
			return nullptr;
		}
		const FString& Root = Bench->GetSourceDirectory();
		const FString Stamp = FolderStamp(Root);
		FPublished& Entry = Published.FindOrAdd(Root);
		if (Entry.Stamp.Equals(Stamp))
		{
			if (Entry.Catalog && Exact(Id, Entry.Catalog->Profile)) return Entry.Catalog;
			if (Entry.Failure.Repeats(Error)) return nullptr;
		}
		const auto Request = MakeShared<FJsonObject>();
		Request->SetBoolField(TEXT("include_links"), true);
		FDocument Reply;
		auto Catalog = MakeShared<FCatalog>();
		if (!Bench->Run(TEXT("published_properties"), Request, Reply, Error) || !Catalog->ReadPages(*Reply, Error))
		{
			Entry = FPublished{Stamp};
			Entry.Failure.Remember(Error);
			return nullptr;
		}
		if (!Exact(Id, Catalog->Profile))
		{
			Error = TEXT("SQL profile changed during lookup.");
			return nullptr;
		}
		Entry = FPublished{Stamp, Catalog};
		return Catalog;
	}

	const FTable* CurrentTable(const FESQLWorkbench& Bench, const FString& Table)
	{
		for (const FWorkspace& Entry : Workspaces)
			if (Entry.Bench.GetWorkDirectory() == Bench.GetWorkDirectory() &&
				Read(*Entry.Current->Page, TEXT("table")) == Table) return Entry.Current.Get();
		return nullptr;
	}

	void ForgetWorkbenches()
	{
		Workspaces.Reset();
		Published.Reset();
		Moves.Reset();
		MovedFrom.Reset();
		FTSTicker::GetCoreTicker().RemoveTicker(MovesHandle);
		MovesHandle.Reset();
	}

#if WITH_DEV_AUTOMATION_TESTS
	void WithIsolatedWorkbenches(TFunctionRef<void()> Body)
	{
		TGuardValue<TArray<FWorkspace>> Guard(Workspaces, TArray<FWorkspace>());
		Body();
	}
#endif

	static bool ReviewRepair(const FESQLWorkbench& Bench, const FString& OldPath, const FString& NewPath,
		FESQLAssetRepair& Repair, FValues& Edits, FString& Error)
	{
		FDocument Page;
		const auto Request = MakeShared<FJsonObject>();
		Request->SetStringField(TEXT("old_path"), OldPath);
		Request->SetStringField(TEXT("new_path"), NewPath);
		if (!Bench.Run(TEXT("path_review"), Request, Page, Error)) return false;
		Repair.Profile = Read(*Page, TEXT("profile"));
		Repair.SourceDirectory = Bench.GetSourceDirectory();
		Repair.WorkDirectory = Bench.GetWorkDirectory();
		Repair.OldPath = OldPath;
		Repair.NewPath = NewPath;
		Repair.Revision = Read(*Page, TEXT("revision"));
		Repair.Review = Read(*Page, TEXT("review"));
		Edits = Page->GetArrayField(TEXT("edits"));
		if (!Page->TryGetStringArrayField(TEXT("hits"), Repair.Hits) || Repair.Revision.IsEmpty() || Repair.Review.IsEmpty())
		{
			Error = TEXT("Incomplete asset repair review.");
			return false;
		}
		return true;
	}

	static bool PasteRepair(const FESQLWorkbench& Bench, const FESQLAssetRepair& Repair,
		const FValues& Edits, FString& Error, FString* UndoRevision = nullptr)
	{
		if (Edits.IsEmpty()) return true;
		const auto Request = MakeShared<FJsonObject>();
		Request->SetStringField(TEXT("expected_revision"), Repair.Revision);
		Request->SetArrayField(TEXT("edits"), Edits);
		FDocument Result;
		if (!Bench.Run(TEXT("paste"), Request, Result, Error)) return false;
		if (UndoRevision) *UndoRevision = Read(*Result, TEXT("revision"));
		return true;
	}

	static void RefreshDraft(const FESQLWorkbench& Bench)
	{
		for (auto& Entry : Workspaces)
			if (Entry.Bench.GetWorkDirectory() == Bench.GetWorkDirectory()) Entry.Cache.Reset();
		OnCatalogChanged.Broadcast();
	}

	void OnMoved(const FAssetData& Data, const FString& OldPath)
	{
		if (!IsInGameThread() || !Data.IsValid() || Workspaces.IsEmpty() || !FPackageName::IsValidObjectPath(OldPath) ||
			FSoftObjectPath(OldPath).IsSubobject()) return;
		FString Stored = OldPath;
		// An asset can move twice before the repair. A new asset can also take a path that another one just left, but the
		// drafts still mean the first one.
		if (!Moves.RemoveAndCopyValue(OldPath, Stored) && MovedFrom.Contains(OldPath)) return;
		MovedFrom.Add(Stored);
		Moves.Add(Data.GetSoftObjectPath().ToString(), Stored);
		if (!MovesHandle.IsValid())
			MovesHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) { RepairMoves(); return false; }));
	}

	void RepairMoves()
	{
		if (Moves.IsEmpty()) return;
		FValues Pairs;
		for (const auto& Move : Moves)
			if (!Exact(Move.Key, Move.Value))
				Pairs.Add(MakeShared<FJsonValueArray>(FValues{MakeShared<FJsonValueString>(Move.Value), MakeShared<FJsonValueString>(Move.Key)}));
		Moves.Reset();
		MovedFrom.Reset();
		FTSTicker::GetCoreTicker().RemoveTicker(MovesHandle);
		MovesHandle.Reset();
		if (Pairs.IsEmpty()) return;
		for (FWorkspace& Entry : Workspaces)
		{
			if (!FPaths::FileExists(Entry.Bench.GetWorkDirectory() / TEXT("work.db"))) continue;
			FString Error;
			FDocument Page;
			TArray<FString> Problems;
			const auto Request = MakeShared<FJsonObject>();
			Request->SetArrayField(TEXT("moves"), Pairs);
			FESQLAssetRepair Repair;
			if (Entry.Bench.Run(TEXT("path_review"), Request, Page, Error))
			{
				Repair.Revision = Read(*Page, TEXT("revision"));
				Page->TryGetStringArrayField(TEXT("problems"), Problems);
				const auto& Edits = Page->GetArrayField(TEXT("edits"));
				if (PasteRepair(Entry.Bench, Repair, Edits, Error) && Edits.Num()) Entry.Cache.Reset();
			}
			if (!Error.IsEmpty()) Problems.Add(Error);
			for (const FString& Problem : Problems)
				UE_LOG(LogTemp, Warning, TEXT("ExtendedSQL could not repair moved assets in %s. %s"), *Entry.Profile, *Problem);
		}
	}
}

void ESQL::TrackWorkbench(const FESQLWorkbench& Workbench, const FJsonObject& Page)
{
	using namespace Properties;
	const FString Profile = Read(Page, TEXT("profile")), Revision = Read(Page, TEXT("revision"));
	if (Profile.IsEmpty()) return;
	const auto Table = MakeShared<FTable>(MakeShared<FJsonObject>(Page));
	// The revision covers the source, the working file and the draft. Another page of the same one changes no picker.
	for (FWorkspace& Item : Workspaces)
	{
		if (Revision.IsEmpty() || !Exact(Profile, Item.Profile) || !Exact(Revision, Read(*Item.Current->Page, TEXT("revision"))) ||
			Workbench.GetWorkDirectory() != Item.Bench.GetWorkDirectory() || Workbench.GetSourceDirectory() != Item.Bench.GetSourceDirectory()) continue;
		Item.Current = Table;
		return;
	}
	Workspaces.RemoveAll([&](const FWorkspace& Item)
		{ return Exact(Profile, Item.Profile) || Workbench.GetWorkDirectory() == Item.Bench.GetWorkDirectory(); });
	Workspaces.Add(FWorkspace{Workbench, Profile, Table});
	OnCatalogChanged.Broadcast();
}

bool UESQLReferenceLibrary::GetSQLRowChoices(const FString& Profile, const FString& Table, const FESQLRowFilter& Filter,
	TArray<FESQLRowRef>& Rows, TArray<FString>& Labels, FString& Error)
{
	Rows.Reset();
	Labels.Reset();
	Error.Reset();
	const auto Catalog = ESQL::Properties::Lookup(Profile, Error);
	if (!Catalog) return false;
	const auto* Data = Catalog->Tables.Find(Table);
	if (!Data || Data->Keys.IsEmpty())
	{
		Error = TEXT("Unknown table or missing primary key in ") + Table;
		return false;
	}
	for (const auto& Choice : Data->Choices({}, {}, &Filter))
	{
		auto& Row = Rows.AddDefaulted_GetRef();
		Row.Profile = Catalog->Profile;
		Row.Table = Table;
		Row.Key = Choice.Value;
		Row.bHasKey = true;
		Labels.Add(Choice.Title);
	}
	return true;
}

bool UESQLReferenceLibrary::PreviewSQLAssetRepair(const FString& OldPath, const FString& NewPath,
	TArray<FESQLAssetRepair>& Repairs, FString& Error)
{
	using namespace ESQL::Properties;
	Repairs.Reset();
	Error.Reset();
	TMap<FString, FESQLWorkbench> Profiles;
	if (!Registered(Profiles, Error)) return false;
	for (const auto& Entry : Workspaces) Profiles.Add(Entry.Profile, Entry.Bench);
	if (Profiles.IsEmpty())
	{
		Error = TEXT("Register a profile in Extended SQL Cooking or open its workbench.");
		return false;
	}
	TArray<FESQLAssetRepair> Pending;
	for (const auto& Pair : Profiles)
	{
		FDocument Page;
		if (!FPaths::FileExists(Pair.Value.GetWorkDirectory() / TEXT("work.db")) &&
			!Pair.Value.Run(TEXT("init"), MakeShared<FJsonObject>(), Page, Error)) return false;
		FESQLAssetRepair Review;
		FValues Edits;
		if (!ReviewRepair(Pair.Value, OldPath, NewPath, Review, Edits, Error)) return false;
		if (!Edits.IsEmpty()) Pending.Add(MoveTemp(Review));
	}
	Repairs = MoveTemp(Pending);
	return true;
}

bool UESQLReferenceLibrary::ApplySQLAssetRepair(const FESQLAssetRepair& Repair, FString& UndoRevision, FString& Error)
{
	using namespace ESQL::Properties;
	Error.Reset();
	UndoRevision.Reset();
	if (Repair.Hits.IsEmpty() || Repair.Profile.IsEmpty() || Repair.Review.IsEmpty() || Repair.Revision.IsEmpty() ||
		FPaths::IsRelative(Repair.SourceDirectory) || FPaths::IsRelative(Repair.WorkDirectory) ||
		!FPaths::FileExists(Repair.WorkDirectory / TEXT("work.db")))
	{
		Error = TEXT("Missing review or workspace. Preview the asset repair again.");
		return false;
	}
	const FESQLWorkbench Bench(Repair.SourceDirectory, Repair.WorkDirectory);
	FESQLAssetRepair Current;
	FValues Edits;
	if (!ReviewRepair(Bench, Repair.OldPath, Repair.NewPath, Current, Edits, Error)) return false;
	if (!Exact(Repair.Profile, Current.Profile) || !Exact(Repair.Revision, Current.Revision) ||
		!Exact(Repair.Review, Current.Review) || Current.Hits != Repair.Hits)
	{
		Error = TEXT("The draft changed. Review the asset repair again.");
		return false;
	}
	if (!PasteRepair(Bench, Current, Edits, Error, &UndoRevision)) return false;
	RefreshDraft(Bench);
	return true;
}

bool UESQLReferenceLibrary::UndoSQLAssetRepair(const FESQLAssetRepair& Repair, const FString& UndoRevision, FString& Error)
{
	if (UndoRevision.IsEmpty() || Repair.Hits.IsEmpty() || Repair.Review.IsEmpty() ||
		!FPaths::FileExists(Repair.WorkDirectory / TEXT("work.db")))
	{
		Error = TEXT("Missing repair, workspace or undo revision.");
		return false;
	}
	const FESQLWorkbench Bench(Repair.SourceDirectory, Repair.WorkDirectory);
	const auto Request = MakeShared<FJsonObject>();
	Request->SetStringField(TEXT("expected_revision"), UndoRevision);
	TSharedPtr<FJsonObject> Result;
	if (!Bench.Run(TEXT("undo"), Request, Result, Error)) return false;
	ESQL::Properties::RefreshDraft(Bench);
	return true;
}
