// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLVisibility.h"

#include "Async/ParallelFor.h"
#include "Dom/JsonObject.h"
#include "ESQLAudiences.h"
#include "ESQLWindow.h"
#include "HAL/FileManager.h"
#include "Json/EFJsonTypes.h"
#include "Misc/Paths.h"
#include "SQLiteDatabase.h"
#include <charconv>

namespace
{
	TMap<FGuid, FESQLAudienceRule>& Registered()
	{
		static TMap<FGuid, FESQLAudienceRule> Result;
		return Result;
	}
}

FGuid FESQLAudiences::Register(const FESQLAudienceRule& Rule)
{
	check(IsInGameThread());
	if (Rule.Id.IsEmpty() || Rule.Version < 1 || !Rule.Allows) return {};
	for (const auto& Item : Registered())
		if (Item.Value.Id.Equals(Rule.Id, ESearchCase::CaseSensitive) && Item.Value.Version == Rule.Version) return {};
	const FGuid Token = FGuid::NewGuid();
	Registered().Add(Token, Rule);
	return Token;
}

bool FESQLAudiences::Unregister(FGuid Token) { return Registered().Remove(Token) > 0; }

TArray<FESQLAudienceRule> FESQLAudiences::All()
{
	TArray<FESQLAudienceRule> Result;
	Registered().GenerateValueArray(Result);
	Result.Sort([](const FESQLAudienceRule& A, const FESQLAudienceRule& B) { return A.Id == B.Id ? A.Version < B.Version : A.Id < B.Id; });
	return Result;
}

namespace ESQL::Window
{
/** The draft's rows in a private SQLite file, read table by table when somebody looks. */
class FDraftFile
{
public:
	explicit FDraftFile(const FString& InPath) : Path(InPath) { bOpen = Db.Open(*Path, ESQLiteDatabaseOpenMode::ReadOnly); }
	~FDraftFile()
	{
		Db.Close();
		IFileManager::Get().Delete(*Path, false, true, true);
	}

	bool IsOpen() const { return bOpen; }

	bool Read(const FString& Table, const TArray<FString>& Keys, FESQLTableImage& Out)
	{
		const auto Name = [](const FString& Id) { return TEXT("\"") + Id.Replace(TEXT("\""), TEXT("\"\"")) + TEXT("\""); };
		TArray<FString> Order;
		for (const FString& Key : Keys) Order.Add(Name(Key));
		FSQLitePreparedStatement Statement;
		if (!bOpen || !Statement.Create(Db, *(TEXT("SELECT * FROM ") + Name(Table) + (Order.IsEmpty() ? FString() : TEXT(" ORDER BY ") + FString::Join(Order, TEXT(",")))))) return false;
		Out = {};
		Out.Table = Table;
		Out.Keys = Keys;
		for (const FString& Column : Statement.GetColumnNames()) Out.Columns.Add(Column);
		ESQLitePreparedStatementStepResult Step;
		while ((Step = Statement.Step()) == ESQLitePreparedStatementStepResult::Row)
		{
			auto& Row = Out.Rows.AddDefaulted_GetRef();
			Row.SetNum(Out.Columns.Num());
			for (int32 I = 0; I < Row.Num(); ++I)
				if (!Value(Statement, I, Row[I])) return false;
		}
		return Step == ESQLitePreparedStatementStepResult::Done;
	}

private:
	FString Path;
	FSQLiteDatabase Db;
	bool bOpen = false;

	static bool Value(const FSQLitePreparedStatement& Statement, int32 Index, FESQLValue& Out)
	{
		ESQLiteColumnType Type;
		if (!Statement.GetColumnTypeByIndex(Index, Type)) return false;
		switch (Type)
		{
		case ESQLiteColumnType::Integer: Out.Type = EESQLType::Integer; return Statement.GetColumnValueByIndex(Index, Out.IntegerValue);
		case ESQLiteColumnType::Float: Out.Type = EESQLType::Real; return Statement.GetColumnValueByIndex(Index, Out.RealValue);
		case ESQLiteColumnType::String: Out.Type = EESQLType::Text; return Statement.GetColumnValueByIndex(Index, Out.TextValue);
		case ESQLiteColumnType::Blob: Out.Type = EESQLType::Blob; return Statement.GetColumnValueByIndex(Index, Out.BlobValue);
		default: return true;
		}
	}
};

namespace
{
	/** The digits of Python's repr, which the project's files and the HTML editor use too. */
	FString RealText(double Number)
	{
		if (!FMath::IsFinite(Number)) return TEXT("null");
		if (Number == 0) return TEXT("0.0");
		char Buffer[64] = {};
		std::to_chars(Buffer, Buffer + sizeof(Buffer) - 1, FMath::Abs(Number), std::chars_format::scientific);
		FString Mantissa, Power;
		FString(ANSI_TO_TCHAR(Buffer)).Split(TEXT("e"), &Mantissa, &Power);
		const int32 E = FCString::Atoi(*Power);
		const FString Digits = Mantissa.Replace(TEXT("."), TEXT(""));
		FString Text;
		if (E < -4 || E >= 16) Text = Mantissa + FString::Printf(TEXT("e%c%02d"), E < 0 ? '-' : '+', FMath::Abs(E));
		else if (E < 0) Text = TEXT("0.") + FString::ChrN(-E - 1, '0') + Digits;
		else if (Digits.Len() > E + 1) Text = Digits.Left(E + 1) + TEXT(".") + Digits.Mid(E + 1);
		else Text = Digits + FString::ChrN(E + 1 - Digits.Len(), '0') + TEXT(".0");
		return Number < 0 ? TEXT("-") + Text : Text;
	}

	FString JsonText(const FESQLValue& Value)
	{
		if (Value.Type == EESQLType::Null) return TEXT("null");
		return Value.Type == EESQLType::Text || Value.Type == EESQLType::Blob ? Quote(Plain(Value)) : Plain(Value);
	}

	/** The table's own columns as they arrive, or everything on the server. A filtered JSON value is JSON already. */
	FString RowLine(const TArray<FString>& Columns, const TArray<FESQLValue>& Values, TFunctionRef<bool(int32)> IsShown, TFunctionRef<bool(int32)> IsJson)
	{
		FString Result = TEXT("{");
		for (int32 I = 0; I < Columns.Num(); ++I)
		{
			if (!IsShown(I)) continue;
			if (Result.Len() > 1) Result.AppendChar(',');
			Result += Quote(Columns[I]) + TEXT(":") + (Values[I].Type == EESQLType::Text && IsJson(I) ? Values[I].TextValue : JsonText(Values[I]));
		}
		return Result + TEXT("}");
	}

	/** One JSON value and nothing else. */
	bool IsJsonText(const FString& Text)
	{
		TArray<TSharedPtr<FJsonValue>> Root;
		return !Text.IsEmpty() && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("[") + Text + TEXT("]")), Root) && Root.Num() == 1;
	}

	/** Takes the place of a C++ rule that this editor does not know, so that the other tables can be shown. */
	void AddUnknown(const FString& Text, TArray<FESQLAudienceRule>& Known, FString* OutName = nullptr)
	{
		FRule Rule;
		FString Error;
		if (!FRule::Read(Text, Rule, Error) || Rule.Audience != TEXT("custom") || Rule.RuleId.IsEmpty()) return;
		const int32 Version = FCString::Atoi(*Rule.RuleVersion);
		if (Known.ContainsByPredicate([&](const FESQLAudienceRule& Item) { return Item.Id.Equals(Rule.RuleId, ESearchCase::CaseSensitive) && Item.Version == Version; })) return;
		if (OutName) { *OutName = FString::Printf(TEXT("%s, version %d"), *Rule.RuleId, Version); return; }
		Known.Add({Rule.RuleId, Version, Rule.RuleInputs, [](const FESQLViewer&, TConstArrayView<FESQLValue>) { return false; }});
	}
}

FString TitleCase(const FString& Name)
{
	FString Result = Name.Replace(TEXT("_"), TEXT(" "));
	if (!Result.IsEmpty()) Result[0] = FChar::ToUpper(Result[0]);
	return Result;
}

FString AudienceName(const FString& Audience) { return Audience == TEXT("same_as") ? FString(TEXT("Same as")) : TitleCase(Audience); }

FString CountText(int64 Number)
{
	FString Result = LexToString(Number);
	for (int32 I = Result.Len() - 3; I > (Number < 0 ? 1 : 0); I -= 3) Result.InsertAt(I, ',');
	return Result;
}

FString JsonList(const TArray<FString>& Lines)
{
	if (Lines.IsEmpty()) return TEXT("[]");
	FString Result = TEXT("[");
	for (int32 I = 0; I < FMath::Min(Lines.Num(), PreviewRows); ++I) Result += (I ? TEXT(",\n  ") : TEXT("\n  ")) + Lines[I];
	return Result + TEXT("\n]");
}

FString Plain(const FESQLValue& Value)
{
	switch (Value.Type)
	{
	case EESQLType::Integer: return LexToString(Value.IntegerValue);
	case EESQLType::Real: return RealText(Value.RealValue);
	case EESQLType::Text: return Value.TextValue;
	case EESQLType::Blob: return TEXT("X'") + BytesToHex(Value.BlobValue.GetData(), Value.BlobValue.Num()).ToUpper() + TEXT("'");
	default: return TEXT("NULL");
	}
}

FString FPerson::Title() const
{
	FString Result = Name.IsEmpty() ? Id : Name;
	for (const auto& Group : Groups) if (!Group.Value.IsEmpty()) Result += TEXT(" · ") + Group.Value;
	return Result;
}

FString FPeopleSource::Write() const
{
	FString Result = FString::Printf(TEXT("{\"table\":%s,\"id\":%s,\"name\":%s,\"groups\":{"), *Quote(Table), *Quote(Id), *Quote(Name));
	for (int32 I = 0; I < Groups.Num(); ++I) Result += (I ? TEXT(",") : TEXT("")) + Quote(Groups[I].Key) + TEXT(":") + Quote(Groups[I].Value);
	return Result + TEXT("}}");
}

bool FPeopleSource::Read(const FString& Text, FPeopleSource& Out)
{
	TSharedPtr<FJsonObject> Root;
	if (!EFJson::ParseObject(Text, Root)) return false;
	Out = {Str(*Root, TEXT("table")), Str(*Root, TEXT("id")), Str(*Root, TEXT("name")), {}};
	if (const auto Groups = Member(*Root, TEXT("groups")))
		for (const auto& Pair : Groups->Values) Out.Groups.Emplace(FString(Pair.Key), Pair.Value->AsString());
	return !Out.Table.IsEmpty() && !Out.Id.IsEmpty();
}

FString FSeen::Line(int32 Row) const
{
	return RowLine(Columns, Rows[Row].Values, [&](int32 I) { return Arrives(Row, I); }, [&](int32 I) { return Json[I]; });
}

FString FVisibility::Audience(const FString& Table) const
{
	if (IsPublic(Table)) return TEXT("Catalog");
	FRule Rule;
	FString Error;
	if (!HasRule(Table)) return AudienceName(Rule.Audience);
	return FRule::Read(Text(Table), Rule, Error) ? AudienceName(Rule.Audience) : FString(TEXT("Text"));
}

void FVisibility::Reset() { *this = FVisibility(); }

bool FVisibility::Load(FWindow& W, FString& OutError)
{
	OutError.Reset();
	if (File && Revision == W.Project.Revision) return true;
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Draft-") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".db")));
	const auto Reply = W.Call(TEXT("policy_data"), Json({{TEXT("path"), Path}, {TEXT("rows"), File ? State : FString()}}), &OutError);
	if (!Reply) return false;
	const bool bNewRows = Flag(*Reply, TEXT("written"));
	if (bNewRows)
	{
		const auto New = MakeShared<FDraftFile>(Path);
		if (!New->IsOpen()) { OutError = TEXT("The draft's rows could not be read from ") + Path; return false; }
		File = New;
		State = Str(*Reply, TEXT("rows"));
		Images.Reset();
	}
	Schema = Str(*Reply, TEXT("schema"));
	Revision = Str(*Reply, TEXT("revision"));
	const auto Texts = [&Reply](const TCHAR* Name, TMap<FString, FString>& Out)
	{
		Out.Reset();
		if (const auto Files = Member(*Reply, Name)) for (const auto& Pair : Files->Values) Out.Add(FString(Pair.Key), Pair.Value->AsString());
	};
	Texts(TEXT("policies"), Rules);
	Texts(TEXT("published"), Before);
	Public.Reset();
	JsonColumns.Reset();
	Keys.Reset();
	for (const FTableInfo& Table : W.Project.Tables)
	{
		if (!Table.bWorld) Public.Add(Table.Name);
		Keys.Add(Table.Name, Table.Keys);
		for (const FColumnInfo& Column : Table.Columns) if (Column.Type == TEXT("JSON")) JsonColumns.FindOrAdd(Table.Name).Add(Column.Name);
	}
	FPeopleSource Saved;
	if (!FPeopleSource::Read(W.Recall(TEXT("viewers ") + W.Project.Profile), Saved) || !SetSource(Saved))
	{
		Players = {};
		Players = Suggest(W);
		ReadPeople();
	}
	FindBroken();
	return true;
}

void FVisibility::FindBroken()
{
	Broken.Reset();
	// The compiler stops at the first problem. Leave that rule out and ask again.
	for (int32 I = Rules.Num(); I >= 0; --I)
	{
		const FESQLPolicyIssue Issue = Check(FString(), FString());
		if (Issue.Reason.IsEmpty() || !Rules.Contains(Issue.Table) || Broken.Contains(Issue.Table)) return;
		Broken.Add(Issue.Table, Issue);
	}
}

void FVisibility::SetText(const FString& Table, const FString& NewText, const FString& NewRevision)
{
	if (NewText.IsEmpty()) Rules.Remove(Table);
	else Rules.Add(Table, NewText);
	Revision = NewRevision;
	FindBroken();
}

FESQLPolicyIssue FVisibility::Check(const FString& Table, const FString& NewText) const
{
	TArray<FString> Texts;
	for (const auto& Item : Rules) if (Item.Key != Table && !Broken.Contains(Item.Key)) Texts.Add(Item.Value);
	if (!NewText.IsEmpty()) Texts.Add(NewText);
	auto Known = FESQLAudiences::All();
	for (const FString& Text : Texts) AddUnknown(Text, Known);
	FESQLPolicyIssue Issue;
	FESQLPolicy Policy;
	Policy.Compile(Schema, Texts, Known, &Issue);
	return Issue;
}

FPerson FVisibility::Person(const FString& Id) const
{
	if (const FPerson* Found = Persons.FindByPredicate([&Id](const FPerson& Item) { return Item.Id.Equals(Id, ESearchCase::CaseSensitive); })) return *Found;
	return Id.IsEmpty() || Persons.IsEmpty() ? FPerson{FString(), TEXT("Spectator"), {}} : Persons[0];
}

const FESQLTableImage* FVisibility::Rows(const FString& Table) const
{
	if (const auto* Known = Images.Find(Table)) return Known;
	FESQLTableImage Image;
	if (!File || !Keys.Contains(Table) || !File->Read(Table, Keys.FindChecked(Table), Image)) return nullptr;
	return &Images.Add(Table, MoveTemp(Image));
}

FSeen FVisibility::See(const FString& Table, const FPerson& Viewer) const
{
	FSeen Seen;
	const auto* Image = Rows(Table);
	if (!Image) { Seen.Problem = TEXT("The rows of ") + Table + TEXT(" could not be read."); return Seen; }
	Seen.Total = Image->Rows.Num();
	const auto IsJson = [this](const FString& Id, const FString& Column) { const auto* Found = JsonColumns.Find(Id); return Found && Found->Contains(Column); };
	if (IsPublic(Table))
	{
		Seen.bPublic = true;
		Seen.Columns = Image->Columns;
		for (const FString& Column : Seen.Columns) Seen.Json.Add(IsJson(Table, Column));
		for (const auto& Values : Image->Rows)
		{
			auto& Row = Seen.Rows.AddDefaulted_GetRef();
			Row.Table = Table;
			Row.Values = Values;
			for (int32 I = 0; I < Values.Num(); ++I) if (Seen.Json[I] && Values[I].Type == EESQLType::Text && !IsJsonText(Values[I].TextValue)) Seen.Json[I] = false;
		}
		return Seen;
	}
	if (!HasRule(Table)) return Seen;

	// Only this table and the tables it follows. The others cannot change what arrives of it.
	TArray<FString> Texts, Names;
	TArray<const FESQLTableImage*> Sources;
	TArray<FESQLAudienceRule> Known = FESQLAudiences::All();
	FRule Rule;
	for (FString Next = Table; !Next.IsEmpty() && HasRule(Next) && !Names.Contains(Next);)
	{
		const FString Text = Rules.FindRef(Next);
		const auto* Source = Rows(Next);
		if (!Source) { Seen.Problem = TEXT("The rows of ") + Next + TEXT(" could not be read."); return Seen; }
		FString Unknown, Error;
		AddUnknown(Text, Known, &Unknown);
		if (!Unknown.IsEmpty())
		{
			Seen.Problem = FString::Printf(TEXT("%s is decided by the C++ rule %s, which is not registered in the editor. Register it with FESQLAudiences to see what arrives."), *Next, *Unknown);
			return Seen;
		}
		Texts.Add(Text);
		Names.Add(Next);
		Sources.Add(Source);
		FRule Each;
		if (!FRule::Read(Text, Each, Error)) break;
		if (Next == Table) Rule = Each;
		Next = Each.Parent;
	}
	FESQLPolicy Policy;
	FESQLPolicyIssue Issue;
	if (const auto Status = Policy.Compile(Schema, Texts, Known, &Issue); !Status.IsSuccess())
	{
		Seen.Problem = Issue.Reason.IsEmpty() ? Status.Message : Issue.Table + TEXT(": ") + Issue.Reason;
		return Seen;
	}
	FESQLViewer Who;
	Who.Player = Viewer.Id;
	for (const auto& Group : Viewer.Groups) Who.Groups.Add(Group.Key, Group.Value);
	Who.OwnerGroups = Members;
	// A row does not depend on its neighbours, so a large table can use every core. The followed tables go whole into each part.
	int32 Followed = 0;
	for (int32 I = 1; I < Sources.Num(); ++I) Followed += Sources[I]->Rows.Num();
	TArray<FESQLProjection> Parts;
	TArray<FString> Errors;
	const int32 Total = Image->Rows.Num(), Size = Followed > PartRows ? FMath::Max(1, Total) : PartRows;
	Parts.SetNum(FMath::DivideAndRoundUp(FMath::Max(1, Total), Size));
	Errors.SetNum(Parts.Num());
	ParallelFor(Parts.Num(), [&](int32 Part)
	{
		TArray<FESQLTableImage> Cut;
		for (int32 I = 1; I < Sources.Num(); ++I) Cut.Add(*Sources[I]);
		auto& Slice = Cut.AddDefaulted_GetRef();
		Slice.Table = Image->Table;
		Slice.Columns = Image->Columns;
		Slice.Keys = Image->Keys;
		Slice.Rows = TArrayView<const TArray<FESQLValue>>(Image->Rows).Slice(Part * Size, FMath::Min(Size, Total - Part * Size));
		if (const auto Status = Policy.Project(Cut, Who, Parts[Part]); !Status.IsSuccess()) Errors[Part] = Status.Message;
	});
	for (const FString& Error : Errors) if (!Error.IsEmpty()) { Seen.Problem = Error; return Seen; }
	Seen.Columns = Policy.Columns.FindRef(Table);
	for (const FString& Column : Seen.Columns) Seen.Json.Add(Rule.JsonColumns.Contains(Column));
	for (auto& Part : Parts) for (auto& Row : Part) if (Row.Table == Table) Seen.Rows.Add(MoveTemp(Row));
	return Seen;
}

TArray<FString> FVisibility::ServerLines(const FString& Table, int32 Limit) const
{
	TArray<FString> Result;
	const auto* Image = Rows(Table);
	const auto* Structured = JsonColumns.Find(Table);
	for (int32 I = 0; Image && I < Image->Rows.Num() && (Limit <= 0 || I < Limit); ++I)
	{
		const auto& Row = Image->Rows[I];
		Result.Add(RowLine(Image->Columns, Row, [](int32) { return true; },
			[&](int32 C) { return Structured && Structured->Contains(Image->Columns[C]) && IsJsonText(Row[C].TextValue); }));
	}
	return Result;
}

TArray<FString> FVisibility::GroupNames() const
{
	TArray<FString> Result;
	for (const auto& Group : Players.Groups) Result.AddUnique(Group.Key);
	TArray<FString> Tables;
	Rules.GetKeys(Tables);
	Tables.Sort();
	for (const FString& Table : Tables)
	{
		FRule Rule;
		FString Error;
		if (FRule::Read(Rules.FindRef(Table), Rule, Error)) for (const auto& Group : Rule.Groups) Result.AddUnique(Group.Key);
	}
	return Result;
}

bool FVisibility::SetSource(const FPeopleSource& New)
{
	const auto* Image = Rows(New.Table);
	if (!Image || !Image->Columns.Contains(New.Id) || (!New.Name.IsEmpty() && !Image->Columns.Contains(New.Name))) return false;
	for (const auto& Group : New.Groups) if (!Image->Columns.Contains(Group.Value)) return false;
	Players = New;
	ReadPeople();
	return true;
}

void FVisibility::ReadPeople()
{
	Persons.Reset();
	Members.Reset();
	const auto* Image = Rows(Players.Table);
	if (!Image) return;
	const int32 Id = Image->Columns.IndexOfByKey(Players.Id), Name = Image->Columns.IndexOfByKey(Players.Name);
	if (Id == INDEX_NONE) return;
	for (const auto& Row : Image->Rows)
	{
		if (Row[Id].Type == EESQLType::Null) continue;
		FPerson& Person = Persons.AddDefaulted_GetRef();
		Person.Id = Plain(Row[Id]);
		Person.Name = Name == INDEX_NONE || Row[Name].Type == EESQLType::Null ? Person.Id : Plain(Row[Name]);
		TMap<FString, FString> Groups;
		for (const auto& Group : Players.Groups)
		{
			const auto& Value = Row[Image->Columns.IndexOfByKey(Group.Value)];
			const FString Word = Value.Type == EESQLType::Null ? FString() : Plain(Value);
			Person.Groups.Emplace(Group.Key, Word);
			if (!Word.IsEmpty()) Groups.Add(Group.Key, Word);
		}
		Members.Add(FESQLKey(TArray<FESQLValue>{FESQLValue::Text(Person.Id)}), MoveTemp(Groups));
	}
}

FPeopleSource FVisibility::Suggest(const FWindow& W, const FString& Wanted) const
{
	// The rules know the players best: the table whose key is an owner, or to which an owner column refers.
	TMap<FString, int32> Votes;
	TArray<TPair<FString, FRule>> Read;
	for (const FTableInfo& Table : W.Project.Tables)
	{
		FRule Rule;
		FString Error;
		if (!HasRule(Table.Name) || !FRule::Read(Rules.FindRef(Table.Name), Rule, Error)) continue;
		Read.Emplace(Table.Name, Rule);
		const auto* Owner = Rule.Owner.IsEmpty() ? nullptr : Table.Column(Rule.Owner);
		if (!Owner) continue;
		if (!Owner->RefTable.IsEmpty()) ++Votes.FindOrAdd(Owner->RefTable);
		else if (Table.Keys.Num() == 1 && Table.Keys[0] == Rule.Owner) Votes.FindOrAdd(Table.Name) += 2;
	}
	const auto Fits = [](const FTableInfo& Table) { return Table.Keys.Num() == 1 && Table.Column(Table.Keys[0]) && Table.Column(Table.Keys[0])->Type == TEXT("TEXT"); };
	const FTableInfo* Best = W.Project.Table(Wanted);
	for (const FTableInfo& Table : W.Project.Tables)
		if (Wanted.IsEmpty() && Fits(Table) && (!Best || Votes.FindRef(Table.Name) > Votes.FindRef(Best->Name) || (!Best->bWorld && Table.bWorld && !Votes.FindRef(Best->Name)))) Best = &Table;
	if (!Best || Best->Columns.IsEmpty()) return {};

	FPeopleSource Result;
	Result.Table = Best->Name;
	Result.Id = Best->Keys.IsEmpty() ? Best->Columns[0].Name : Best->Keys[0];
	Result.Name = Str(*Best->Json, TEXT("label"));
	for (const FColumnInfo& Column : Best->Columns)
	{
		if (!Result.Name.IsEmpty()) break;
		if (Column.Type == TEXT("TEXT") && Column.Name.Contains(TEXT("name"))) Result.Name = Column.Name;
	}
	if (Result.Name.IsEmpty()) Result.Name = Result.Id;
	// A group of a rule is the column that the players' own rule maps to it, or the one with its name.
	const auto* Own = Read.FindByPredicate([&](const auto& Item) { return Item.Key == Result.Table; });
	for (const FString& Group : GroupNames())
	{
		FString Column = Own ? Own->Value.Group(Group) : FString();
		for (const FString& Id : {Group + TEXT("_id"), Group}) if ((Column.IsEmpty() || Column == TEXT("$owner")) && Best->Column(Id)) Column = Id;
		if (Best->Column(Column)) Result.Groups.Emplace(Group, Column);
	}
	if (Result.Groups.IsEmpty())
		for (const FColumnInfo& Column : Best->Columns)
		{
			FString Group = Column.Name;
			if (!Column.bKey && Column.Type == TEXT("TEXT") && !Column.RefTable.IsEmpty() && Group.RemoveFromEnd(TEXT("_id"))) Result.Groups.Emplace(Group, Column.Name);
		}
	return Result;
}
}
