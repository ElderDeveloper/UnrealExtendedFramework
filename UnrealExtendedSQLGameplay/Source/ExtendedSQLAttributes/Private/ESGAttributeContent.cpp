// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"

// Attributes and their sets from the Gameplay editor. They refer to each other in every direction, so what is new or has
// changed goes into one release.
namespace ESG::Content::Attributes
{
	static TSharedPtr<FRow> Change(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("do"),TEXT("attribute_change"));
		Out->SetStringField(TEXT("owner"),S.Who(A));
		Copy(A,*Out,TEXT("attribute"));
		Out->SetNumberField(TEXT("amount"),Num(A,TEXT("by")));
		return Out;
	}
	static TSharedPtr<FRow> Amount(FScribe& S, const FRow& A)
	{
		auto Out = MakeShared<FRow>();
		Out->SetStringField(TEXT("ask"),TEXT("attribute_amount"));
		Out->SetStringField(TEXT("owner"),S.Who(A));
		Copy(A,*Out,TEXT("attribute"));
		// Whoever does not hold it has none of it.
		Out->SetNumberField(TEXT("unheld"),0);
		return Out;
	}

	static void Read(FScribe& S)
	{
		for (const auto& Row : S.Rows(TEXT("attribute_def")))
		{
			const FString Id = Str(*Row,TEXT("attribute_id")), Counts = Str(*Row,TEXT("counts"),TEXT("all")), Writer = Str(*Row,TEXT("writer"));
			const bool bPool = Str(*Row,TEXT("kind")) == TEXT("pool"), bOwned = Writer == TEXT("domain_owned") || Writer == TEXT("external");
			S.At(TEXT("attribute_def"),Id);
			FRow& D = S.Define(TEXT("attribute"),Id,*Row);
			// The unit is a word for a screen and stays in the file.
			Copy(*Row,D,TEXT("kind minimum maximum cap_id absorbed_by formula"));
			// Whoever has written it before leaves a name behind.
			if (bOwned) Copy(*Row,D,TEXT("writer domain>provider"));
			D.SetStringField(TEXT("visible"),Audience(*Row));
			if (Num(*Row,TEXT("whole")) != 0) D.SetBoolField(TEXT("whole"),true);
			if (Num(*Row,TEXT("tells")) != 0) D.SetBoolField(TEXT("tells"),true);
			if (Counts != TEXT("all")) D.SetStringField(TEXT("selector"),Counts);
			S.Part(TEXT("selector"),TEXT("counts"));
			S.Part(TEXT("provider"),TEXT("domain"));
			if (!bPool) continue;
			Copy(*Row,D,TEXT("when_cap_changes"));
			// Without a cap nothing says where it begins, so it begins at the bottom.
			if (!Row->HasField(TEXT("cap_id"))) D.SetNumberField(TEXT("amount"),Num(*Row,TEXT("minimum")));
		}
		for (const auto& Row : S.Rows(TEXT("attribute_set")))
		{
			const FString Id = Str(*Row,TEXT("attribute_set_id"));
			S.At(TEXT("attribute_set"),Id);
			FRow& D = S.Define(TEXT("attribute_set"),Id,*Row);
			D.SetField(TEXT("amounts"),Clone(Row->TryGetField(TEXT("amounts"))));
			Copy(*Row,D,TEXT("by_level"));
			// What an author takes out of a set leaves everybody who has it from there.
			D.SetBoolField(TEXT("only"),true);
			for (const TCHAR* Column : {TEXT("amounts"),TEXT("by_level")})
				if (const FRow* List = Obj(*Row,Column)) for (const auto& Pair : List->Values) S.Names(TEXT("attribute"),FString(*Pair.Key),FString(Column) + TEXT(".") + FString(*Pair.Key));
		}
	}

	/** Who writes a definition. Another one than before takes over what the saved owners have. */
	static FString WriterOf(const FRow& D) { return Str(D,TEXT("provider"),Str(D,TEXT("writer"),Str(D,TEXT("kind")) == TEXT("pool") ? TEXT("resource") : TEXT("open"))); }

	static const TCHAR* FamilyOf(const FString& Kind) { return Kind == TEXT("attribute") ? TEXT("definitions") : TEXT("sets"); }

	static bool Release(FESGContext& C, FRow& Next)
	{
		// Every changed row needs a later version than the one that it has.
		int64 Version = 0;
		if (const auto* State = Obj(*C.Root,TEXT("attributes")))
			for (const TCHAR* Family : {TEXT("definitions"),TEXT("sets")})
				if (const auto* Rows = Obj(*State,Family)) for (const auto& Pair : Rows->Values) Version = FMath::Max(Version,Int(*Obj(*Rows,FString(*Pair.Key)),TEXT("version")));
		Next.SetNumberField(TEXT("version"),Version + 1);
		return Do(C,TEXT("attribute_define"),Next);
	}
	static bool Install(FESGContext& C, const TArray<const FRecord*>& All, int32& At)
	{
		FRow Next;
		for (const FRecord* Record : All)
		{
			const auto Body = Record->Body();
			if (const auto* Old = Record->Kind == TEXT("attribute") ? Held(*C.Root,TEXT("attributes"),TEXT("definitions"),Record->Id) : nullptr)
			{
				if (WriterOf(*Old) != WriterOf(*Body)) Body->SetStringField(TEXT("transfer_from"),WriterOf(*Old));
				else Copy(*Old,*Body,TEXT("transfer_from"));
			}
			Ensure(Next,FamilyOf(Record->Kind)).SetObjectField(Record->Id,Body);
		}
		if (Release(C,Next)) return true;
		// The refusal names the definition or the set that is wrong.
		At = INDEX_NONE;
		for (int32 I = 0; I < All.Num() && At < 0; ++I)
		{
			const FString Place = FString(FamilyOf(All[I]->Kind)) + TEXT(".") + All[I]->Id;
			if (C.Where != Place && !C.Where.StartsWith(Place + TEXT("."),ESearchCase::CaseSensitive)) continue;
			At = I;
			C.Where.RightChopInline(Place.Len() + 1);
		}
		return false;
	}

	template <int32 Sets> static bool Has(const FJsonObject& Root, const FString& Id)
	{
		const auto* Row = Held(Root,TEXT("attributes"),Sets ? TEXT("sets") : TEXT("definitions"),Id);
		return Row && !Bool(*Row,TEXT("retired"));
	}
	static bool Remove(FESGContext& C, const FString& Id)
	{
		auto Gone = Clone(*Held(*C.Root,TEXT("attributes"),TEXT("definitions"),Id));
		Gone->RemoveField(TEXT("version"));
		Gone->SetBoolField(TEXT("retired"),true);
		FRow Next;
		Ensure(Next,TEXT("definitions")).SetObjectField(Id,Gone);
		return Release(C,Next);
	}
	static bool RemoveSet(FESGContext& C, const FString& Id)
	{
		FRow Next;
		Ensure(Ensure(Next,TEXT("sets")),Id).SetBoolField(TEXT("remove"),true);
		return Release(C,Next);
	}
}

void RegisterESGAttributeContent()
{
	using namespace ESG::Content;
	namespace Own = ESG::Content::Attributes;
	FReader Reader;
	Reader.Tables = TEXT("attribute_def(attribute_id):tags,formula attribute_set(attribute_set_id):amounts,by_level");
	Reader.Names = TEXT("attribute:attribute_def:attribute cap_id:attribute_def:attribute absorbed_by:attribute_def:attribute");
	Reader.Read = &Own::Read;
	FKind Definition;
	Definition.Name = TEXT("attribute");
	Definition.Order = 20;
	Definition.Install = &Own::Install;
	Definition.Has = &Own::Has<0>;
	Definition.Remove = &Own::Remove;
	Definition.Rename = [](FESGContext& C, const FString& From, const FString& To) { return Do(C,TEXT("attribute_rename"),{{TEXT("attribute"),From},{TEXT("to"),To}}); };
	Definition.bWhole = true;
	FKind Set = Definition;
	Set.Name = TEXT("attribute_set");
	Set.Order = 21;
	Set.Has = &Own::Has<1>;
	// An encounter of the editor sends a set, and calls it what it spawns.
	Set.Rename = [](FESGContext& C, const FString& From, const FString& To)
	{
		return Do(C,TEXT("attribute_rename"),{{TEXT("set"),From},{TEXT("to"),To}}) && Do(C,TEXT("rule_rename"),{{TEXT("kind"),TEXT("spawn")},{TEXT("from"),From},{TEXT("to"),To}});
	};
	Set.Remove = &Own::RemoveSet;
	Reader.Kinds = {Definition,Set};
	Reader.Actions = {{TEXT("attribute_change"),&Own::Change}};
	Reader.Questions = {{TEXT("attribute_amount"),&Own::Amount}};
	Register(TEXT("attributes"),Reader);
}
