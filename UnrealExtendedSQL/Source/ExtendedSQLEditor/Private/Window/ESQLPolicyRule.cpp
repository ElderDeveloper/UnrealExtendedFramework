// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPolicyRule.h"

#include "Dom/JsonObject.h"
#include "Json/EFJsonTypes.h"

namespace ESQL::Window
{
namespace
{
	bool IsWord(const FString& Name)
	{
		if (Name.IsEmpty() || (Name[0] >= '0' && Name[0] <= '9')) return false;
		for (const TCHAR C : Name)
			if (!((C >= 'a' && C <= 'z') || (C >= 'A' && C <= 'Z') || (C >= '0' && C <= '9') || C == '_')) return false;
		return true;
	}

	/** Reads members and keeps the reason of the first one that has another form than expected. */
	struct FRuleReader
	{
		using FValues = TArray<TSharedPtr<FJsonValue>>;
		const FJsonObject& Object;
		FString& Error;

		bool Wrong(const FString& Reason) const { Error = Reason; return false; }
		bool Wrong(const TCHAR* Name, const TCHAR* Form) const { return Wrong(FString::Printf(TEXT("\"%s\" must be %s."), Name, Form)); }

		bool Known(std::initializer_list<const TCHAR*> Names) const
		{
			for (const auto& Pair : Object.Values)
			{
				const FString Name(Pair.Key);
				bool bFound = false;
				for (const TCHAR* Each : Names) bFound |= Name.Equals(Each, ESearchCase::CaseSensitive);
				if (!bFound) return Wrong(TEXT("\"") + Name + TEXT("\" does not belong here."));
			}
			return true;
		}

		bool Text(const TCHAR* Name, FString& Out, bool bNeeded = true) const
		{
			const auto Value = Object.TryGetField(Name);
			if ((!Value || Value->IsNull()) && !bNeeded) return true;
			if (!Value || Value->Type != EJson::String) return Wrong(Name, TEXT("a text"));
			Out = Value->AsString();
			return true;
		}

		bool Number(const TCHAR* Name, FString& Out) const
		{
			const auto Value = Object.TryGetField(Name);
			const double Number = Value && Value->Type == EJson::Number ? Value->AsNumber() : .5;
			if (Number != FMath::FloorToDouble(Number) || FMath::Abs(Number) > MAX_int32) return Wrong(Name, TEXT("a whole number"));
			Out = LexToString(int64(Number));
			return true;
		}

		bool List(const TCHAR* Name, TArray<FString>& Out) const
		{
			const FValues* Entries = nullptr;
			if (!Object.TryGetArrayField(Name, Entries)) return Wrong(Name, TEXT("a list"));
			for (const auto& Entry : *Entries)
			{
				if (Entry->Type != EJson::String) return Wrong(Name, TEXT("a list of texts"));
				Out.Add(Entry->AsString());
			}
			return true;
		}

		bool Inner(const TCHAR* Name, TSharedPtr<FJsonObject>& Out) const
		{
			const TSharedPtr<FJsonObject>* Entry = nullptr;
			if (!Object.TryGetObjectField(Name, Entry)) return Wrong(Name, TEXT("an object"));
			Out = *Entry;
			return true;
		}

		bool Pairs(const TCHAR* Name, TArray<TPair<FString, FString>>& Out) const
		{
			TSharedPtr<FJsonObject> Entries;
			if (!Inner(Name, Entries)) return false;
			for (const auto& Pair : Entries->Values)
			{
				if (Pair.Value->Type != EJson::String) return Wrong(Name, TEXT("an object of texts"));
				Out.Emplace(FString(Pair.Key), Pair.Value->AsString());
			}
			return true;
		}

		static bool Part(const TSharedPtr<FJsonValue>& Value, FJsonPlace& Out)
		{
			const TSharedPtr<FJsonObject>* Any = nullptr;
			FString Kind;
			if (Value->IsNull()) Out.Add(FPathPart::Item());
			else if (Value->Type == EJson::String) Out.Add(FPathPart::Key(Value->AsString()));
			else if (Value->TryGetObject(Any) && (*Any)->Values.Num() == 1 && (*Any)->TryGetStringField(TEXT("any"), Kind) && Kind == TEXT("key")) Out.Add(FPathPart::Any());
			else return false;
			return true;
		}

		bool Grants(const TCHAR* Name, bool bLimit, TArray<FGrant>& Out) const
		{
			const FValues* Entries = nullptr;
			if (!Object.TryGetArrayField(Name, Entries)) return Wrong(Name, TEXT("a list"));
			for (int32 I = 0; I < Entries->Num(); ++I)
			{
				const FString Place = FString::Printf(TEXT("%s[%d]"), Name, I);
				const TSharedPtr<FJsonObject>* Entry = nullptr;
				const FValues* Parts = nullptr;
				FGrant Grant;
				if (!(*Entries)[I]->TryGetObject(Entry)) return Wrong(*Place, TEXT("an object"));
				const FRuleReader In{**Entry, Error};
				if (!In.Known({TEXT("column"), TEXT("path"), TEXT("type"), TEXT("audience")}) || !In.Text(TEXT("column"), Grant.Column) ||
					!In.Text(TEXT("type"), Grant.Type) || !In.Text(TEXT("audience"), Grant.Audience)) return false;
				if (!(*Entry)->TryGetArrayField(TEXT("path"), Parts) || Grant.IsLimit() != bLimit) return Wrong(*Place, TEXT("a path with a type that belongs here"));
				for (const auto& Value : *Parts)
					if (!Part(Value, Grant.Path)) return Wrong(Place + TEXT(" has an unknown path. Use names, null or {\"any\":\"key\"}."));
				Out.Add(MoveTemp(Grant));
			}
			return true;
		}
	};

	/** Writes what JSON.stringify(value, null, 2) writes. */
	class FRuleWriter
	{
	public:
		FString Out;

		void Open(TCHAR Letter) { Out.AppendChar(Letter); ++Depth; bFirst = true; }
		void Close(TCHAR Letter)
		{
			--Depth;
			if (!bFirst) Line();
			Out.AppendChar(Letter);
			bFirst = false;
		}
		/** Starts the next entry of a list. */
		void Next()
		{
			if (!bFirst) Out.AppendChar(',');
			bFirst = false;
			Line();
		}
		void Name(const FString& Id) { Next(); Out += Quote(Id) + TEXT(": "); }
		void Member(const FString& Id, const FString& Words) { Name(Id); Out += Quote(Words); }
		/** A number or null, as it is. */
		void Bare(const FString& Id, const FString& Words) { Name(Id); Out += Words; }
		void List(const TCHAR* Id, const TArray<FString>& Items)
		{
			Name(Id);
			Open('[');
			for (const FString& Item : Items) { Next(); Out += Quote(Item); }
			Close(']');
		}
		void Pairs(const TCHAR* Id, const TArray<TPair<FString, FString>>& Items)
		{
			Name(Id);
			Open('{');
			for (const auto& Item : Items) Member(Item.Key, Item.Value);
			Close('}');
		}
		void Grants(const TCHAR* Id, const TArray<FGrant>& Items, bool bLimit)
		{
			Name(Id);
			Open('[');
			for (const FGrant& Item : Items)
			{
				if (Item.IsLimit() != bLimit) continue;
				Next();
				Open('{');
				Member(TEXT("column"), Item.Column);
				Name(TEXT("path"));
				Open('[');
				for (const FPathPart& Part : Item.Path)
				{
					Next();
					if (Part.Kind == FPathPart::EKind::Name) Out += Quote(Part.Name);
					else if (Part.Kind == FPathPart::EKind::Item) Out += TEXT("null");
					else { Open('{'); Member(TEXT("any"), TEXT("key")); Close('}'); }
				}
				Close(']');
				Member(TEXT("type"), Item.Type);
				Member(TEXT("audience"), Item.Audience);
				Close('}');
			}
			Close(']');
		}

	private:
		int32 Depth = 0;
		bool bFirst = true;
		void Line() { Out.AppendChar('\n'); Out += FString::ChrN(Depth * 2, ' '); }
	};

	/** A new name goes behind the last one that stands before it in the table. The rest keeps the order of its author. */
	void AddInOrder(TArray<FString>& List, const FString& Name, const TArray<FString>& Order)
	{
		int32 Place = 0;
		const int32 Mine = Order.IndexOfByKey(Name);
		for (int32 I = 0; I < List.Num(); ++I)
			if (Order.IndexOfByKey(List[I]) < Mine) Place = I + 1;
		List.Insert(Name, Place);
	}

	int32 Find(const TArray<TPair<FString, FString>>& Pairs, const FString& Name)
	{
		return Pairs.IndexOfByPredicate([&Name](const auto& Item) { return Item.Key == Name; });
	}
}

FString Quote(const FString& Text)
{
	FString Result = TEXT("\"");
	Result.Reserve(Text.Len() + 2);
	for (int32 I = 0; I < Text.Len(); ++I)
	{
		const uint32 C = uint16(Text[I]);
		const bool bPair = C >= 0xD800 && C < 0xDC00 && I + 1 < Text.Len() && uint16(Text[I + 1]) >= 0xDC00 && uint16(Text[I + 1]) < 0xE000;
		if (C == '"' || C == '\\') { Result.AppendChar('\\'); Result.AppendChar(TCHAR(C)); }
		else if (C == '\n') Result += TEXT("\\n");
		else if (C == '\r') Result += TEXT("\\r");
		else if (C == '\t') Result += TEXT("\\t");
		else if (C == '\b') Result += TEXT("\\b");
		else if (C == '\f') Result += TEXT("\\f");
		else if (C < 0x20 || (!bPair && C >= 0xD800 && C < 0xE000)) Result += FString::Printf(TEXT("\\u%04x"), C);
		else
		{
			Result.AppendChar(TCHAR(C));
			if (bPair) Result.AppendChar(Text[++I]);
		}
	}
	Result.AppendChar('"');
	return Result;
}

FString PathName(const FJsonPlace& Path)
{
	FString Result;
	for (const FPathPart& Part : Path)
	{
		if (Part.Kind == FPathPart::EKind::Item) { Result += TEXT("[]"); continue; }
		const bool bAny = Part.Kind == FPathPart::EKind::Any;
		if (!bAny && !IsWord(Part.Name)) { Result += TEXT("[") + Quote(Part.Name) + TEXT("]"); continue; }
		if (!Result.IsEmpty()) Result.AppendChar('.');
		Result += bAny ? FString(TEXT("*")) : Part.Name;
	}
	return Result.IsEmpty() ? FString(TEXT("$")) : Result;
}

bool FRule::Read(const FString& Text, FRule& Out, FString& OutError)
{
	Out = {};
	OutError.Reset();
	TSharedPtr<FJsonObject> Root, Scope, Custom;
	if (!EFJson::ParseObject(Text, Root)) { OutError = TEXT("This is not a JSON object."); return false; }
	const FRuleReader In{*Root, OutError};
	if (!In.Known({TEXT("table"), TEXT("version"), TEXT("key"), TEXT("columns"), TEXT("audience"), TEXT("column_audiences"),
			TEXT("json_columns"), TEXT("fields"), TEXT("branch_limits"), TEXT("rows")}) ||
		!In.Text(TEXT("table"), Out.Table) || !In.Number(TEXT("version"), Out.Version) || !In.List(TEXT("key"), Out.Keys) ||
		!In.List(TEXT("columns"), Out.Columns) || !In.Inner(TEXT("audience"), Scope) || !In.Pairs(TEXT("column_audiences"), Out.Gates) ||
		!In.List(TEXT("json_columns"), Out.JsonColumns) || !In.Grants(TEXT("fields"), false, Out.Grants) ||
		!In.Grants(TEXT("branch_limits"), true, Out.Grants) || !In.Text(TEXT("rows"), Out.Rows, false)) return false;
	const FRuleReader Who{*Scope, OutError};
	if (!Who.Text(TEXT("kind"), Out.Audience)) return false;
	if (Out.Audience == TEXT("same_as"))
		return Who.Known({TEXT("kind"), TEXT("table"), TEXT("column")}) && Who.Text(TEXT("table"), Out.Parent) && Who.Text(TEXT("column"), Out.ParentColumn);
	const bool bCustom = Out.Audience == TEXT("custom");
	if (!(bCustom ? Who.Known({TEXT("kind"), TEXT("owner_column"), TEXT("group_columns"), TEXT("rule")}) : Who.Known({TEXT("kind"), TEXT("owner_column"), TEXT("group_columns")})) ||
		!Who.Text(TEXT("owner_column"), Out.Owner, false) || (Scope->HasField(TEXT("group_columns")) && !Who.Pairs(TEXT("group_columns"), Out.Groups))) return false;
	if (!bCustom) return true;
	if (!Who.Inner(TEXT("rule"), Custom)) return false;
	const FRuleReader Rule{*Custom, OutError};
	return Rule.Known({TEXT("id"), TEXT("version"), TEXT("inputs")}) && Rule.Text(TEXT("id"), Out.RuleId) &&
		Rule.Number(TEXT("version"), Out.RuleVersion) && Rule.List(TEXT("inputs"), Out.RuleInputs);
}

FString FRule::Write() const
{
	FRuleWriter To;
	To.Open('{');
	To.Member(TEXT("table"), Table);
	To.Bare(TEXT("version"), Version);
	To.List(TEXT("key"), Keys);
	To.List(TEXT("columns"), Columns);
	To.Name(TEXT("audience"));
	To.Open('{');
	To.Member(TEXT("kind"), Audience);
	if (Audience == TEXT("same_as"))
	{
		To.Member(TEXT("table"), Parent);
		To.Member(TEXT("column"), ParentColumn);
	}
	else
	{
		To.Bare(TEXT("owner_column"), Owner.IsEmpty() ? FString(TEXT("null")) : Quote(Owner));
		To.Pairs(TEXT("group_columns"), Groups);
	}
	if (Audience == TEXT("custom"))
	{
		To.Name(TEXT("rule"));
		To.Open('{');
		To.Member(TEXT("id"), RuleId);
		To.Bare(TEXT("version"), RuleVersion);
		To.List(TEXT("inputs"), RuleInputs);
		To.Close('}');
	}
	To.Close('}');
	TArray<TPair<FString, FString>> Sorted;
	for (const FString& Column : Columns)
		if (const int32 Place = Find(Gates, Column); Place != INDEX_NONE) Sorted.Add(Gates[Place]);
	To.Pairs(TEXT("column_audiences"), Sorted);
	To.List(TEXT("json_columns"), JsonColumns);
	To.Grants(TEXT("fields"), Grants, false);
	To.Grants(TEXT("branch_limits"), Grants, true);
	if (!Rows.IsEmpty()) To.Member(TEXT("rows"), Rows);
	To.Close('}');
	return To.Out + TEXT("\n");
}

FString FRule::Group(const FString& Name) const
{
	const int32 Place = Find(Groups, Name);
	return Place == INDEX_NONE ? FString() : Groups[Place].Value;
}

void FRule::SetGroup(const FString& Name, const FString& Column)
{
	const int32 Place = Find(Groups, Name);
	if (Place == INDEX_NONE) { if (!Column.IsEmpty()) Groups.Emplace(Name, Column); }
	else if (Column.IsEmpty()) Groups.RemoveAt(Place);
	else Groups[Place].Value = Column;
}

FString FRule::Gate(const FString& Column) const
{
	const int32 Place = Find(Gates, Column);
	return Place != INDEX_NONE && Columns.Contains(Column) ? Gates[Place].Value : FString(ServerOnly);
}

void FRule::SetGate(const FString& Column, const FString& NewAudience, const TArray<FString>& Order, bool bJson)
{
	const bool bHasFields = Grants.ContainsByPredicate([&Column](const FGrant& Item) { return Item.Column == Column; });
	const int32 Place = Find(Gates, Column);
	if (NewAudience == ServerOnly && !bHasFields)
	{
		Columns.Remove(Column);
		JsonColumns.Remove(Column);
		if (Place != INDEX_NONE) Gates.RemoveAt(Place);
		return;
	}
	if (!Columns.Contains(Column)) AddInOrder(Columns, Column, Order);
	if (bJson && !JsonColumns.Contains(Column)) AddInOrder(JsonColumns, Column, Order);
	if (Place != INDEX_NONE) Gates[Place].Value = NewAudience;
	else Gates.Emplace(Column, NewAudience);
}

const FGrant* FRule::Grant(const FGrant& Place) const
{
	return Grants.FindByPredicate([&Place](const FGrant& Item) { return Item.Same(Place); });
}

void FRule::SetGrant(const FGrant& New)
{
	const int32 Place = Grants.IndexOfByPredicate([&New](const FGrant& Item) { return Item.Same(New); });
	const bool bDefault = New.Audience == (New.IsLimit() ? TEXT("everyone") : ServerOnly);
	if (Place == INDEX_NONE) { if (!bDefault) Grants.Add(New); }
	else if (bDefault) Grants.RemoveAt(Place);
	else Grants[Place].Audience = New.Audience;
}
}
