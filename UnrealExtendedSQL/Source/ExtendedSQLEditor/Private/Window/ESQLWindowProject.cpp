// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWindowProject.h"

namespace ESQL::Window
{
FEntry::FEntry(const TCHAR* In, const TArray<FString>& List) : Key(In)
{
	FCells Values;
	for (const FString& Text : List) Values.Add(MakeShared<FJsonValueString>(Text));
	Value = MakeShared<FJsonValueArray>(Values);
}

TSharedRef<FJsonObject> Json(std::initializer_list<FEntry> Entries)
{
	const auto Object = MakeShared<FJsonObject>();
	for (const FEntry& Entry : Entries) Object->SetField(Entry.Key, Entry.Value);
	return Object;
}

FString Str(const FJsonObject& Object, const TCHAR* Key)
{
	FString Text;
	Object.TryGetStringField(Key, Text);
	return Text;
}

int32 Int(const FJsonObject& Object, const TCHAR* Key)
{
	double Number = 0;
	const TArray<TSharedPtr<FJsonValue>>* List = nullptr;
	if (Object.TryGetArrayField(Key, List)) return List->Num(); // A count can come as the list itself.
	Object.TryGetNumberField(Key, Number);
	return int32(Number);
}

bool Flag(const FJsonObject& Object, const TCHAR* Key)
{
	bool bValue = false;
	Object.TryGetBoolField(Key, bValue);
	return bValue;
}

const FCells& Items(const FJsonObject& Object, const TCHAR* Key)
{
	static const FCells Empty;
	const FCells* List = nullptr;
	return Object.TryGetArrayField(Key, List) ? *List : Empty;
}

TArray<FString> Strings(const FJsonObject& Object, const TCHAR* Key)
{
	TArray<FString> Result;
	Object.TryGetStringArrayField(Key, Result);
	return Result;
}

TSharedPtr<FJsonObject> Member(const FJsonObject& Object, const TCHAR* Key)
{
	const TSharedPtr<FJsonObject>* Found = nullptr;
	return Object.TryGetObjectField(Key, Found) ? *Found : nullptr;
}

TSharedRef<FJsonObject> Cell(const TCHAR* Type, const FString& Value)
{
	return Json({{TEXT("type"), Type}, {TEXT("value"), Value}});
}

bool IsNull(const FJsonObject& Cell) { return Str(Cell, TEXT("type")) == TEXT("null"); }

bool SameCells(const FCells& A, const FCells& B)
{
	if (A.Num() != B.Num()) return false;
	for (int32 I = 0; I < A.Num(); ++I)
		for (const TCHAR* Part : {TEXT("type"), TEXT("value")})
			if (!Str(*A[I]->AsObject(), Part).Equals(Str(*B[I]->AsObject(), Part), ESearchCase::CaseSensitive)) return false;
	return true;
}

FString KeyName(const FCells& Key)
{
	FString Result;
	for (const auto& Part : Key) Result += (Result.IsEmpty() ? TEXT("") : TEXT(" / ")) + Str(*Part->AsObject(), TEXT("value"));
	return Result;
}

namespace
{
	/** A default, a limit or a choice is a text or a typed cell. */
	FString FactText(const FJsonObject& Object, const TCHAR* Key, bool* bFound = nullptr)
	{
		const auto Value = Object.TryGetField(Key);
		if (bFound) *bFound = Value && !Value->IsNull();
		if (!Value || Value->IsNull()) return {};
		const TSharedPtr<FJsonObject>* Inner = nullptr;
		if (Value->TryGetObject(Inner)) return Str(**Inner, TEXT("value"));
		FString Text;
		Value->TryGetString(Text);
		return Text;
	}

	FColumnInfo ReadColumn(const TSharedPtr<FJsonObject>& Json)
	{
		FColumnInfo Column;
		Column.Json = Json;
		Column.Name = Str(*Json, TEXT("name"));
		Column.Type = Str(*Json, TEXT("type"));
		Column.Declared = Str(*Json, TEXT("declared"));
		Column.Label = Str(*Json, TEXT("label"));
		Column.bKey = Flag(*Json, TEXT("key"));
		Column.bRequired = Flag(*Json, TEXT("required"));
		Column.bUnique = Flag(*Json, TEXT("unique"));
		Column.bIndexed = Flag(*Json, TEXT("indexed"));
		Column.Default = FactText(*Json, TEXT("default"), &Column.bDefault);
		Column.Min = FactText(*Json, TEXT("min"));
		Column.Max = FactText(*Json, TEXT("max"));
		Column.Choices = Strings(*Json, TEXT("choices"));
		Column.Display = Member(*Json, TEXT("display"));
		if (const auto Ref = Member(*Json, TEXT("ref")))
		{
			Column.RefTable = Str(*Ref, TEXT("table"));
			Column.RefColumn = Str(*Ref, TEXT("column"));
		}
		return Column;
	}
}

FString FTableInfo::DesignLock() const
{
	return bManaged ? FString() : FString::Printf(TEXT("schema/%s.sql is written by hand. Change it with a migration."), *Name);
}

const FColumnInfo* FTableInfo::Column(const FString& Id) const
{
	return Columns.FindByPredicate([&Id](const FColumnInfo& Item) { return Item.Name.Equals(Id, ESearchCase::CaseSensitive); });
}

FProject FProject::Read(const TSharedRef<FJsonObject>& Json)
{
	FProject P;
	P.Json = Json;
	P.Profile = Str(*Json, TEXT("profile"));
	P.Title = Str(*Json, TEXT("title"));
	if (P.Title.IsEmpty()) P.Title = P.Profile;
	P.SQLite = Str(*Json, TEXT("sqlite"));
	P.Revision = Str(*Json, TEXT("revision"));
	P.SourceRevision = Str(*Json, TEXT("source_revision"));
	P.Problem = Str(*Json, TEXT("problem"));
	P.bDraft = Flag(*Json, TEXT("draft"));
	P.bCanUndo = Flag(*Json, TEXT("can_undo"));
	P.bCanRedo = Flag(*Json, TEXT("can_redo"));
	P.bPending = Flag(*Json, TEXT("pending")) || !Items(*Json, TEXT("pending")).IsEmpty();
	P.Conflicts = Int(*Json, TEXT("conflicts"));
	if (const auto Changes = Member(*Json, TEXT("changes"))) P.Changes = Int(*Changes, TEXT("total"));
	if (const auto Build = Member(*Json, TEXT("build")))
	{
		P.Build = FactText(*Build, TEXT("revision")).Left(8);
		P.bBuilt = Flag(*Build, TEXT("current"));
	}
	for (const auto& Value : Items(*Json, TEXT("tables")))
	{
		const auto Item = Value->AsObject();
		FTableInfo& Table = P.Tables.AddDefaulted_GetRef();
		Table.Json = Item;
		Table.Name = Str(*Item, TEXT("name"));
		Table.Reason = Str(*Item, TEXT("reason"));
		Table.bWorld = Str(*Item, TEXT("storage")) == TEXT("world");
		Table.bManaged = Flag(*Item, TEXT("managed"));
		Table.bEditable = Flag(*Item, TEXT("editable"));
		Table.Rows = Int(*Item, TEXT("rows"));
		Table.Keys = Strings(*Item, TEXT("keys"));
		for (const auto& Column : Items(*Item, TEXT("columns"))) Table.Columns.Add(ReadColumn(Column->AsObject()));
	}
	for (const auto& Value : Items(*Json, TEXT("views")))
	{
		const auto Item = Value->AsObject();
		P.Views.Add({Str(*Item, TEXT("name")), Str(*Item, TEXT("sql")), Strings(*Item, TEXT("columns"))});
	}
	for (const auto& Value : Items(*Json, TEXT("queries")))
	{
		const auto Item = Value->AsObject();
		P.Queries.Add({Str(*Item, TEXT("id")), Str(*Item, TEXT("kind")) == TEXT("command"), Flag(*Item, TEXT("visual")), Flag(*Item, TEXT("draft"))});
	}
	P.Migrations = Strings(*Json, TEXT("migrations"));
	P.Policies = Strings(*Json, TEXT("policies"));
	return P;
}

const FTableInfo* FProject::Table(const FString& Name) const
{
	return Tables.FindByPredicate([&Name](const FTableInfo& Item) { return Item.Name.Equals(Name, ESearchCase::CaseSensitive); });
}

const FViewInfo* FProject::View(const FString& Name) const
{
	return Views.FindByPredicate([&Name](const FViewInfo& Item) { return Item.Name.Equals(Name, ESearchCase::CaseSensitive); });
}

const FQueryInfo* FProject::Query(const FString& Id) const
{
	return Queries.FindByPredicate([&Id](const FQueryInfo& Item) { return Item.Id.Equals(Id, ESearchCase::CaseSensitive); });
}

int32 FProject::Rows() const
{
	int32 Sum = 0;
	for (const FTableInfo& Table : Tables) Sum += Table.Rows;
	return Sum;
}
}
