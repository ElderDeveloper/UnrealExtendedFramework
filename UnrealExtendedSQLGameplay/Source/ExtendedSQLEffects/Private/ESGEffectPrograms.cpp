// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGEffectState.h"
#include "ESGEffectGrants.h"
#include "ESGEffectCurves.h"

namespace ESGEffectPrograms
{
using namespace ESG;
using FList = TArray<TSharedPtr<FJsonValue>>;

// Resolve references at publication. Each admitted member keeps a private
// program, so editing a shared curve cannot retime a running application.
struct FExpand
{
	const FJsonObject& Batch;
	FString Path, Error;
	int32 Budget = 2048;

	bool Fail(const FString& Where, const FString& Why)
	{
		Path = Where;
		Error = Why;
		return false;
	}

	bool Expand(FJsonObject& D, const FString& Where)
	{
		if (--Budget < 0) return Fail(Where,TEXT("program_limit"));
		if (D.HasTypedField<EJson::String>(TEXT("curve")))
		{
			const auto* Curves = Obj(Batch,TEXT("curves"));
			const auto Name = Str(D,TEXT("curve"));
			if (!Id(Name) || !Curves || !Curves->HasTypedField<EJson::Array>(Name)) return Fail(Where+TEXT("/curve"),TEXT("unknown_curve"));
			const auto& Points = Arr(*Curves,Name);
			if (!ESGEffects::ValidCurve(Points,Str(D,TEXT("shape"))==TEXT("smooth") ? 4 : 2))
				return Fail(Where+TEXT("/curve"),TEXT("invalid_curve"));
			D.SetArrayField(TEXT("curve"),Points);
		}
		const auto* Sets = Obj(Batch,TEXT("sets"));
		const auto Label = Str(D,TEXT("label"));
		if (Label.StartsWith(TEXT("@")))
		{
			const auto Name = Label.Mid(1);
			if (!Id(Name) || !Sets || !IdList(*Sets,Name) || Arr(*Sets,Name).IsEmpty()) return Fail(Where+TEXT("/label"),TEXT("unknown_set"));
			if (D.HasField(TEXT("any"))) return Fail(Where+TEXT("/label"),TEXT("invalid_set"));
			FList Members;
			for (const auto& V : Arr(*Sets,Name))
			{
				auto Check = MakeShared<FJsonObject>();
				Check->SetStringField(TEXT("label"),V->AsString());
				if (D.HasField(TEXT("of"))) Check->SetField(TEXT("of"),D.TryGetField(TEXT("of")));
				Members.Add(MakeShared<FJsonValueObject>(Check));
			}
			D.RemoveField(TEXT("label"));
			D.SetArrayField(TEXT("any"),Members);
		}
		for (auto& Pair : D.Values)
		{
			const auto Next = Where + TEXT("/") + Pair.Key;
			if (Pair.Value->Type == EJson::Object && !Expand(*Pair.Value->AsObject(),Next)) return false;
			if (Pair.Value->Type != EJson::Array) continue;
			FList Members;
			bool Changed = false;
			int32 Index = 0;
			for (const auto& V : Pair.Value->AsArray())
			{
				const auto Location = Next + TEXT("/") + LexToString(Index++);
				if (V->Type == EJson::Object && !Expand(*V->AsObject(),Location)) return false;
				if (V->Type == EJson::String && V->AsString().StartsWith(TEXT("@")))
				{
					const auto Name = V->AsString().Mid(1);
					if (!Id(Name) || !Sets || !IdList(*Sets,Name) || Arr(*Sets,Name).IsEmpty()) return Fail(Location,TEXT("unknown_set"));
					Members.Append(Arr(*Sets,Name));
					Changed = true;
				}
				else Members.Add(V);
				if (Members.Num() > 256) return Fail(Location,TEXT("program_limit"));
			}
			if (Changed) Pair.Value = MakeShared<FJsonValueArray>(MoveTemp(Members));
		}
		return true;
	}
};

static bool Compile(FESGContext& C, const FJsonObject& A)
{
	// Definitions can be published before a world of a former release is opened.
	TOptional<ESGEffects::FReading> Reading;
	if (C.Operation==TEXT("effect_check")) Reading.Emplace(C);
	ESGEffects::FEffects E(C);
	if (C.Caller==TEXT("items") && C.Operation==TEXT("effect_check") && A.HasField(TEXT("item_grants")))
	{
		for (const auto& V : Arr(A,TEXT("item_grants")))
		{
			if (!V || V->Type!=EJson::Object) return C.Fail(TEXT("invalid_grant"));
			const auto& Request=*V->AsObject();
			const auto* D=E.Definition(Str(Request,TEXT("effect")));
			if (!D) return C.Fail(TEXT("unknown_effect"));
			if (!ESGEffects::SupportsItemGrant(*D)) return C.Fail(TEXT("incompatible_grant"));
			if (Request.HasField(TEXT("handle")))
			{
				// What is worn runs by the revision with which it began. It may leave although that one was replaced since.
				// Only a row that carries an unfit definition of its own cannot be told from its neighbour.
				const auto* Member=E.Member(Str(Request,TEXT("handle")));
				const auto* Own=Member ? Obj(*Member,TEXT("program")) : nullptr;
				if (!Member || (Own && !ESGEffects::SupportsItemGrant(*Own))) return C.Fail(TEXT("incompatible_grant"));
			}
		}
		return true;
	}
	if (C.bResolvedIntent || C.VisibleQuestions) return C.Fail(TEXT("access_denied"));
	const auto& Definitions = Arr(A,TEXT("effects"));
	if (!OptionalFields(A,EJson::Object,{TEXT("curves"),TEXT("sets")}) || Definitions.IsEmpty() || Definitions.Num()>128) return C.Fail(TEXT("invalid_catalog"));
	// Publish on a view of the scope. It replaces the scope only if every definition fits.
	FESGContext Staged;
	Staged.Issuer = C.Issuer;
	Staged.Scope = C.Scope;
	Staged.Now = C.Now;
	Staged.Root = Share(*C.Root);
	FList Problems;
	auto Problem = [&](const FString& Name, const FString& Path, const FString& Reason)
	{
		auto Error = MakeShared<FJsonObject>();
		Error->SetStringField(TEXT("effect"),Name);
		Error->SetStringField(TEXT("field"),Path);
		Error->SetStringField(TEXT("reason"),Reason);
		Problems.Add(MakeShared<FJsonValueObject>(Error));
	};
	// An unused malformed entry must not silently survive publication. Sort
	// keys so that two hosts return the same ordered diagnostics.
	for (const auto* Field : {TEXT("curves"),TEXT("sets")})
	{
		const auto* Library=Obj(A,Field);
		if (!Library) continue;
		TArray<FString> Names;
		ESG::JsonKeys(Library->Values, Names);
		Names.Sort();
		const bool bCurve=FString(Field)==TEXT("curves");
		for (const auto& Name : Names)
		{
			const auto& Values=Arr(*Library,Name);
			if (!Id(Name) || (bCurve ? !ESGEffects::ValidCurve(Values) :
				(Values.IsEmpty() || Values.Num()>256 || !IdList(*Library,Name))))
				Problem(FString(),FString(Field)+TEXT("/")+Name,bCurve ? TEXT("invalid_curve") : TEXT("invalid_set"));
		}
	}
	TSet<FString> Seen;
	int32 Index = 0;
	for (const auto& V : Definitions)
	{
		const auto Path = TEXT("effects/") + LexToString(Index++);
		auto Program = V->Type == EJson::Object ? Clone(*V->AsObject()) : MakeShared<FJsonObject>();
		const auto Name = Str(*Program,TEXT("effect"),Str(*Program,TEXT("effect_id")));
		Program->SetStringField(TEXT("effect"),Name);
		Program->RemoveField(TEXT("effect_id"));
		FExpand Step{A,Path,{}};
		if (!Id(Name) || Seen.Contains(Name)) Step.Fail(Path+TEXT("/effect"),TEXT("invalid_effect_id"));
		else if (Step.Expand(*Program,Path))
		{
			Seen.Add(Name);
			// A failed required-child check must not satisfy a later parent.
			FString Refusal, Place;
			if (Staged.Attempt([&]
			{
				const bool bDefined = Staged.Run(TEXT("effect_define"),*Program);
				if (!bDefined) Place = Str(*Staged.Output,TEXT("field"),TEXT("definition"));
				return bDefined;
			},Refusal)) continue;
			Step.Fail(Path+TEXT("/")+Place,Refusal);
		}
		Problem(Name,Step.Path,Step.Error);
	}
	C.Output->SetBoolField(TEXT("value"),Problems.IsEmpty());
	C.Output->SetArrayField(TEXT("problems"),Problems);
	C.Output->SetNumberField(TEXT("count"),Definitions.Num());
	if (C.Operation == TEXT("effect_check")) return true;
	if (!Problems.IsEmpty())
	{
		C.Where = Str(*Problems[0]->AsObject(),TEXT("field"));
		return C.Fail(TEXT("invalid_catalog"));
	}
	C.Root = Staged.Root;
	return true;
}
}

void RegisterESGEffectPrograms()
{
	FESGContext::Register(TEXT("effects"), TEXT("effect_compile"), &ESGEffectPrograms::Compile, TEXT("host effects:array curves:object? sets:object? > value:bool count:int problems:array"));
	FESGContext::Register(TEXT("effects"), TEXT("effect_check"), &ESGEffectPrograms::Compile, TEXT("ask effects:array? curves:object? sets:object? item_grants:array? > value:bool? count:int? problems:array?"));
}
