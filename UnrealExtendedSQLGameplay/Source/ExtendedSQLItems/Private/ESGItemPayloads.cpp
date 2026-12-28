// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemWork.h"
#include "ESGPlan.h"
#include "ESQLAttachmentComponent.h"
#include "Misc/Base64.h"
#include "Hash/Blake3.h"

// Pictures, recordings and other large data that belong to one stack, and what a character may take along.
namespace ESGItems
{
bool AttachmentInfo(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto* Stack = S.Stack(Str(A,TEXT("stack")));
	const auto Slot = Str(A,TEXT("slot"));
	if (!Stack || !Id(Slot) || !S.Access(Str(*Stack,TEXT("container")),A,true)) return C.Fail(TEXT("access_denied"));
	const auto* Links = Obj(*Stack,TEXT("links"));
	const auto Key = Links ? Str(*Links,Slot) : FString();
	const auto* Payload = Obj(S.Rows(TEXT("payloads")),Key);
	const FString Top = S.Root(Str(*Stack,TEXT("container")));
	if (!Payload || Top.IsEmpty()) return C.Fail(TEXT("access_denied"));
	const auto& Root = *S.Bag(Top);
	const bool bShared = Bool(Root,TEXT("shared"));
	// Others may look at it in an open chest or on the ground, if its owner allowed viewers.
	if (Str(Root,TEXT("owner")) != C.Issuer && !((bShared || Bool(Root,TEXT("world"))) && Bool(*Payload,TEXT("viewers")))) return C.Fail(TEXT("access_denied"));
	if (bShared)
	{
		// Access already verified this viewer's token. Never expose another viewer's grant.
		const auto* Tokens = Obj(Root,TEXT("access"));
		const auto* Grant = Tokens ? Obj(*Tokens,C.Issuer) : nullptr;
		if (!Grant) return C.Fail(TEXT("access_denied"));
		C.Output->SetNumberField(TEXT("until"),Int(*Grant,TEXT("until")));
	}
	for (const auto* Name : {TEXT("revision"),TEXT("birth"),TEXT("custody")})
	{
		if (A.HasField(Name) && Int(A,Name,-1) != Int(*Stack,Name)) return C.Fail(TEXT("stale_attachment"));
		C.Output->SetNumberField(Name,Int(*Stack,Name));
	}
	if ((A.HasField(TEXT("base")) && Int(A,TEXT("base")) != Int(*Payload,TEXT("base"))) ||
		(A.HasField(TEXT("key")) && !Str(A,TEXT("key")).Equals(Key,ESearchCase::CaseSensitive))) return C.Fail(TEXT("stale_attachment"));
	for (const auto* Name : {TEXT("base"),TEXT("kind"),TEXT("digest"),TEXT("size")}) C.Output->SetField(Name,Payload->TryGetField(Name));
	C.Output->SetStringField(TEXT("key"),Key);
	C.Output->SetStringField(TEXT("root"),Top);
	C.Output->SetBoolField(TEXT("value"),true);
	return true;
}

bool AttachmentPut(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	const auto StackKey = Str(A,TEXT("stack")), Slot = Str(A,TEXT("slot"));
	const auto* Known = S.Stack(StackKey);
	if (!C.ExtraWrites || !C.bResolvedIntent || !Known || !Id(Slot) || !Id(Str(A,TEXT("kind"))) ||
		!OptionalFields(A,EJson::Boolean,{TEXT("viewers"),TEXT("portable"),TEXT("fork")}) || !OptionalIds(A,{TEXT("split")}) ||
		!OptionalIntegers(A,{TEXT("retention")},0,MAX_int32)) return C.Fail(TEXT("invalid_attachment"));
	const auto Container = Str(*Known,TEXT("container"));
	if (!S.Access(Container,A) || S.Owner(Container) != C.Issuer || !S.Free(*Known) || Bool(*Known,TEXT("locked"))) return C.Fail(TEXT("access_denied"));
	for (const auto* Name : {TEXT("birth"),TEXT("revision"),TEXT("custody")})
		if (Int(A,Name,-1) != Int(*Known,Name)) return C.Fail(TEXT("stale_attachment"));
	const auto* Links = Obj(*Known,TEXT("links"));
	const auto Previous = Links ? Str(*Links,Slot) : FString();
	const auto* Old = Obj(S.Rows(TEXT("payloads")),Previous);
	const int64 Base = Int(A,TEXT("base"),-1);
	if (Base != (Old ? Int(*Old,TEXT("base")) : 0) || (!Previous.IsEmpty() && !Old)) return C.Fail(TEXT("stale_attachment"));
	if (!Old && Links && Links->Values.Num() >= 16) return C.Fail(TEXT("attachment_limit"));
	if (Old && Int(*Old,TEXT("references")) > 1 && !Bool(A,TEXT("fork"))) return C.Fail(TEXT("shared_attachment"));
	const auto Policy = Str(A,TEXT("split"),Old ? Str(*Old,TEXT("split")) : FString(TEXT("refuse")));
	if (Policy != TEXT("share") && Policy != TEXT("copy") && Policy != TEXT("refuse")) return C.Fail(TEXT("invalid_attachment"));
	TArray<uint8> Bytes;
	if (!FBase64::Decode(Str(A,TEXT("data")),Bytes) || Bytes.IsEmpty() || Bytes.Num() > FESQLAttachmentStore::MaxBytes ||
		!LexToString(FBlake3::HashBuffer(Bytes.GetData(),Bytes.Num())).Equals(Str(A,TEXT("digest")),ESearchCase::CaseSensitive))
		return C.Fail(TEXT("invalid_attachment"));
	const bool bNew = !Old || Bool(A,TEXT("fork"));
	const auto Key = bNew ? NewPayload(C) : Previous;
	const int64 Prior = bNew ? 0 : Base;
	auto Data = Old ? Clone(*Old) : MakeShared<FJsonObject>();
	if (bNew) for (const auto* Name : {TEXT("references"),TEXT("retire_at")}) Data->RemoveField(Name);
	Data->SetNumberField(TEXT("base"),Prior + 1);
	Data->SetStringField(TEXT("kind"),Str(A,TEXT("kind")));
	Data->SetStringField(TEXT("digest"),Str(A,TEXT("digest")));
	Data->SetNumberField(TEXT("size"),Bytes.Num());
	Data->SetStringField(TEXT("split"),Policy);
	for (const auto* Name : {TEXT("viewers"),TEXT("portable"),TEXT("retention")}) if (A.HasField(Name)) Data->SetField(Name,A.TryGetField(Name));
	if (!FESQLAttachmentStore::AppendPut(*C.ExtraWrites,Key,Prior,MoveTemp(Bytes))) return C.Fail(TEXT("invalid_attachment"));
	S.Family(TEXT("payloads")).SetObjectField(Key,Data);
	auto& Stack = S.Edit(StackKey);
	Ensure(Stack,TEXT("links")).SetStringField(Slot,Key);
	Changed(Stack);
	Touch(Stack);
	C.Output->SetStringField(TEXT("key"),Key);
	C.Output->SetNumberField(TEXT("base"),Prior + 1);
	C.Output->SetNumberField(TEXT("revision"),Int(Stack,TEXT("revision")));
	const auto Note = FNote().Id(TEXT("stack"),StackKey).Id(TEXT("slot"),Slot).Id(TEXT("item"),Str(Stack,TEXT("item"))).Id(TEXT("owner"),C.Issuer).Id(TEXT("kind"),Str(A,TEXT("kind"))).Number(TEXT("base"),Prior + 1);
	return S.Finish(TEXT("item_attachment_changed"),Note.Row,TEXT("attachment"));
}

bool AttachmentCollect(FESGContext& C, const FJsonObject& A)
{
	if (!C.ExtraWrites || C.bResolvedIntent) return C.Fail(TEXT("access_denied"));
	FStore S(C);
	const auto Key = Str(A,TEXT("key"));
	const auto* Payload = Obj(S.Rows(TEXT("payloads")),Key);
	if (!Payload || Int(*Payload,TEXT("base")) != Int(A,TEXT("base"))) return C.Fail(TEXT("stale_attachment"));
	if (Int(*Payload,TEXT("references")) || C.Now < Int(*Payload,TEXT("retire_at"),Never)) return C.Fail(TEXT("attachment_retained"));
	const int64 Base = Int(*Payload,TEXT("base"));
	auto& Delete = C.ExtraWrites->Statements.AddDefaulted_GetRef();
	Delete.Sql = TEXT("DELETE FROM main.sql_attachment_index WHERE attachment_key=:key AND revision=:base");
	Delete.Parameters.Add(TEXT("key"),FESQLValue::Text(Key));
	Delete.Parameters.Add(TEXT("base"),FESQLValue::Integer(Base));
	Delete.ExpectedChanges = 1;
	Delete.RefusalReason = TEXT("stale_attachment");
	S.Family(TEXT("payloads")).RemoveField(Key);
	C.EmitOwned(TEXT("item_attachment_retired"),FNote().Id(TEXT("key"),Key).Number(TEXT("base"),Base).Row);
	return true;
}

bool ExportCheck(FESGContext& C, const FJsonObject& A)
{
	FStore S(C);
	TArray<FString> Roots;
	if (!S.RootsFor(A,Roots)) return false;
	for (const auto& Root : Roots)
		if (S.Owner(Root) != C.Issuer || S.Bag(Root)->HasField(TEXT("parent")) || Bool(*S.Bag(Root),TEXT("world"))) return C.Fail(TEXT("access_denied"));
	// Work that is still open belongs to this world. A finished claim can travel in the manifest.
	const bool bClaims = Bool(A,TEXT("claims"));
	FList Claims;
	for (const auto* Family : {TEXT("jobs"),TEXT("attempts")})
		for (const auto& Key : Ordered(S.Rows(Family)))
		{
			const auto& Record = *Obj(S.Rows(Family),Key);
			const auto Status = Str(Record,TEXT("status"));
			if (Str(Record,TEXT("issuer")) != C.Issuer) continue;
			const bool bOwed = Status == TEXT("refund_due") || Bool(Record,TEXT("owed")) || Status == TEXT("claim");
			if (Works(Record) || Status == TEXT("pending") || (bOwed && !bClaims)) return C.Fail(TEXT("outstanding_claim"));
			if (!bOwed) continue;
			auto Row = FNote().Id(TEXT("kind"),Status == TEXT("claim") ? TEXT("job") : TEXT("attempt")).Id(TEXT("id"),Key).Row;
			FList Pieces;
			auto Add = [&](const FJsonObject& From)
			{
				auto Piece = MakeShared<FJsonObject>();
				for (const auto* K : {TEXT("item"),TEXT("count"),TEXT("quality"),TEXT("variant"),TEXT("state"),TEXT("bound"),TEXT("provenance"),TEXT("cost"),TEXT("cost_parts"),TEXT("cost_shape")}) if (From.HasField(K)) Piece->SetField(K,From.TryGetField(K));
				Pieces.Add(Value(Piece));
			};
			for (const auto& V : Arr(Record,TEXT("claims"))) Add(*V->AsObject());
			for (const auto& V : Arr(Record,TEXT("escrow"))) if (const auto* Piece = Obj(*V->AsObject(),TEXT("piece"))) Add(*Piece);
			Row->SetArrayField(TEXT("pieces"),Pieces);
			Claims.Add(Value(Row));
		}
	TArray<FString> Names;
	for (const auto& Root : Roots) S.Each(Root,[&](const FString& Key, const FEntry&, const FString&) { Names.AddUnique(Key); });
	Names.Sort([](const FString& L, const FString& R) { return L.Compare(R,ESearchCase::CaseSensitive) < 0; });
	FList Items, Payloads, Pins, Worn;
	TSet<FString> Selected, Seen;
	for (const auto& Name : Names)
	{
		const auto& Stack = *S.Stack(Name);
		const auto& D = S.DefinitionOf(Stack);
		if (!S.Free(Stack) || !Bool(D,TEXT("portable"),true) || Stack.HasField(TEXT("confined"))) return C.Fail(TEXT("excluded_cargo"));
		Selected.Add(Name);
		Items.Add(Value(Name));
		if (const auto* Links = Obj(Stack,TEXT("links")))
			for (const auto& Slot : Ordered(*Links))
			{
				const auto Key = Str(*Links,Slot);
				const auto* P = Obj(S.Rows(TEXT("payloads")),Key);
				if (!P || !Bool(*P,TEXT("portable"))) return C.Fail(TEXT("excluded_attachment"));
				if (Seen.Contains(Key)) continue;
				Seen.Add(Key);
				auto Entry = MakeShared<FJsonObject>();
				Entry->SetStringField(TEXT("key"),Key);
				Entry->SetNumberField(TEXT("base"),Int(*P,TEXT("base")));
				Entry->SetStringField(TEXT("digest"),Str(*P,TEXT("digest")));
				Entry->SetNumberField(TEXT("size"),Int(*P,TEXT("size")));
				Payloads.Add(Value(Entry));
			}
	}
	for (const auto& Key : Ordered(S.Rows(TEXT("pins"))))
		if (const auto& Pin = *Obj(S.Rows(TEXT("pins")),Key); Selected.Contains(Str(Pin,TEXT("stack")))) Pins.Add(Value(Clone(Pin)));
	for (const auto& Key : Ordered(S.Rows(TEXT("grants"))))
	{
		FString Stack, Tail;
		if (Key.Split(TEXT("/"),&Stack,&Tail) && Selected.Contains(Stack)) Worn.Add(Value(Key));
	}
	C.Output->SetBoolField(TEXT("value"),true);
	C.Output->SetArrayField(TEXT("stacks"),Items);
	C.Output->SetArrayField(TEXT("attachments"),Payloads);
	C.Output->SetArrayField(TEXT("pins"),Pins);
	C.Output->SetArrayField(TEXT("grants"),Worn);
	if (bClaims) C.Output->SetArrayField(TEXT("claims"),Claims);
	return true;
}
}
