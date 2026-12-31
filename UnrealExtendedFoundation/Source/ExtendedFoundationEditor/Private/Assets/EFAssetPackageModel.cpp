// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAssetPackageModel.h"
#include "Dom/JsonValue.h"

namespace EFAssetAudit
{
	const FValues& Rows(const FObject& Obj, const TCHAR* Key)
	{
		static const FValues Empty;
		const FValues* Array = nullptr;
		return Obj && Obj->TryGetArrayField(Key, Array) ? *Array : Empty;
	}

	FString Field(const FObject& Obj, const TCHAR* Key)
	{
		FString Text;
		if (Obj) Obj->TryGetStringField(Key, Text);
		return Text;
	}

	FString Format(const FObject& Obj, const TCHAR* Key)
	{
		if (!Obj) return TEXT("?");
		const auto* Value = Obj->Values.Find(Key);
		if (!Value || !Value->IsValid() || (*Value)->IsNull()) return TEXT("?");
		if ((*Value)->Type != EJson::Array) return Field(Obj, Key);
		TArray<FString> Parts;
		for (const auto& Item : Rows(Obj, Key))
		{
			FString Part;
			if (Item->TryGetString(Part)) Parts.Add(Part);
		}
		return FString::Join(Parts, TEXT(", "));
	}

	static FObject Object(const TSharedPtr<FJsonValue>& Item)
	{
		return Item && Item->Type == EJson::Object ? Item->AsObject() : nullptr;
	}

	FPackageModel::FPackageModel(FObject InData) : Data(MoveTemp(InData))
	{
		for (const auto& Row : Rows(Data, TEXT("packages")))
			Packages.Add(Field(Object(Row), TEXT("package")).ToLower(), Object(Row));
		for (const auto& Root : Rows(Data, TEXT("roots")))
			Roots.Add(Field(Object(Root), TEXT("package")).ToLower());
		for (const auto& Finding : Rows(Data, TEXT("findings")))
			Findings.Add(Field(Object(Finding), TEXT("package")).ToLower(), Object(Finding));
		int32 Index = 0;
		for (const auto& Edge : Rows(Data, TEXT("edges")))
		{
			Outgoing.Add(Field(Object(Edge), TEXT("from")).ToLower(), Index);
			Incoming.Add(Field(Object(Edge), TEXT("to")).ToLower(), Index++);
		}
	}

	bool FPackageModel::Focus(const FEFAssetInspectorSelection& Capture, FString& Message)
	{
		Selection.Reset();
		Message = TEXT("No unique capture matches the selection. Verify the session, process and trace clock.");
		if (!FMath::IsFinite(Capture.StartSeconds) || !FMath::IsFinite(Capture.EndSeconds) ||
			(Capture.EndSeconds >= 0 && Capture.EndSeconds < Capture.StartSeconds)) return false;
		TSet<FString> Matches;
		int32 Requests = 0;
		FObject MatchedStream, MatchedRequest;
		for (const auto& Item : Rows(Data, TEXT("usage")))
		{
			const auto Stream = Object(Item);
			const FObject* Context = nullptr;
			if (!Stream || !Stream->TryGetObjectField(TEXT("context"), Context) ||
				Field(*Context, TEXT("timebase")) != TEXT("trace_seconds")) continue;
			const auto Identity = [&](const FObject& Row, const TCHAR* Key)
			{
				return Field(Row && Row->HasField(Key) ? Row : *Context, Key);
			};
			const auto& Loads = Rows(Stream, TEXT("package_loads"));
			for (const auto& Value : Rows(Stream, TEXT("load_requests")))
			{
				const auto Request = Object(Value);
				const auto Same = [&](const TCHAR* Key, const FString& Id)
				{
					return Id.IsEmpty() || Identity(Request, Key).Equals(Id, ESearchCase::CaseSensitive);
				};
				double Start, Duration;
				if (!Request || !Same(TEXT("runId"), Capture.RunId) || !Same(TEXT("sessionId"), Capture.SessionId) ||
					!Same(TEXT("buildId"), Capture.BuildId) || !Same(TEXT("processId"), Capture.ProcessId) ||
					!Request->TryGetNumberField(TEXT("start_seconds"), Start) || !Request->TryGetNumberField(TEXT("duration_ms"), Duration) ||
					(Capture.EndSeconds >= 0 && Capture.EndSeconds < Start) || Start + Duration / 1000.0 < Capture.StartSeconds ||
					(!Capture.RequestId.IsEmpty() && Capture.RequestId != Field(Request, TEXT("id")))) continue;
				if (MatchedStream && MatchedStream != Stream) return false;
				if (MatchedRequest)
				{
					for (const TCHAR* Id : { TEXT("buildId"), TEXT("runId"), TEXT("sessionId"), TEXT("processId") })
						if (!Identity(Request, Id).Equals(Identity(MatchedRequest, Id), ESearchCase::CaseSensitive)) return false;
				}
				MatchedRequest = Request;
				MatchedStream = Stream;
				++Requests;
				for (const auto& Entry : Rows(Request, TEXT("packages")))
				{
					int32 Index;
					if (!Entry->TryGetNumber(Index) || !Loads.IsValidIndex(Index)) continue;
					const auto Row = Object(Loads[Index]);
					const FString Key = Field(Row, TEXT("package")).ToLower();
					bool bSame = true;
					for (const TCHAR* Id : { TEXT("buildId"), TEXT("runId"), TEXT("sessionId"), TEXT("processId") })
						bSame &= Identity(Row, Id).Equals(Identity(Request, Id), ESearchCase::CaseSensitive);
					if (bSame && Field(Row, TEXT("match")) == TEXT("matched") &&
						Field(Row, TEXT("request_id")) == Field(Request, TEXT("id")) && Packages.Contains(Key))
						Matches.Add(Key);
				}
			}
		}
		Message = TEXT("No unique request or matched packages in this trace interval.");
		if ((!Capture.RequestId.IsEmpty() && Requests != 1) || Matches.IsEmpty()) return false;
		Selection = MoveTemp(Matches);
		Message = FString::Printf(TEXT("%d requests in the selected trace interval. Timing alone does not establish causation."), Requests);
		return true;
	}

	TSet<FString> FPackageModel::Reach(TArray<FString> Seeds, int32 Skip, bool bReverse) const
	{
		const auto& Adjacent = bReverse ? Incoming : Outgoing;
		const auto& Edges = Rows(Data, TEXT("edges"));
		TSet<FString> Seen;
		while (!Seeds.IsEmpty())
		{
			const FString Key = Seeds.Pop(EAllowShrinking::No);
			if (Seen.Contains(Key)) continue;
			Seen.Add(Key);
			for (auto It = Adjacent.CreateConstKeyIterator(Key); It; ++It)
			{
				if (It.Value() != Skip)
					Seeds.Add(Field(Object(Edges[It.Value()]), bReverse ? TEXT("from") : TEXT("to")).ToLower());
			}
		}
		return Seen;
	}

	FString FPackageModel::Preview(const FString& Root, int32 Edge) const
	{
		if (!Roots.Contains(Root) || !Rows(Data, TEXT("edges")).IsValidIndex(Edge)) return FString();
		const auto Before = Reach({ Root });
		const auto After = Reach({ Root }, Edge);
		const auto All = Reach(Roots, Edge);
		const auto AllBefore = Reach(Roots);
		int32 Retained = 0, Unknown = 0;
		double Bytes = 0;
		bool bSame = false;
		Data->GetObjectField(TEXT("context"))->TryGetBoolField(TEXT("sameBuild"), bSame);
		for (const auto& Key : Before) if (!After.Contains(Key) && All.Contains(Key)) ++Retained;
		for (const auto& Key : AllBefore)
		{
			if (All.Contains(Key)) continue;
			double Size;
			if (bSame && Packages.FindChecked(Key)->TryGetNumberField(TEXT("bytes"), Size)) Bytes += Size;
			else ++Unknown;
		}
		return FString::Printf(TEXT("Preview only · %s loses %d packages, %d retained by other roots. All roots lose %d · %.0f known bytes, %d unknown. Verify distribution with a new cook."),
			*Root, Before.Num() - After.Num(), Retained, AllBefore.Num() - All.Num(), Bytes, Unknown);
	}

	FString FPackageModel::Details(const FString& Package) const
	{
		auto Row = Packages.FindRef(Package);
		if (!Row) return FString();
		TArray<FString> Lines;
		Lines.Add(Field(Row, TEXT("package")));
		Lines.Add(Format(Row, TEXT("classes")));
		Lines.Add(FString::Printf(TEXT("Cooked %s   Shipped %s   Chunks %s"), *Format(Row, TEXT("cooked")),
			*Format(Row, TEXT("distributed")), *Format(Row, TEXT("chunks"))));
		Lines.Add(FString::Printf(TEXT("%s bytes   Compressed %s   Change %s (%s bytes)"), *Format(Row, TEXT("bytes")),
			*Format(Row, TEXT("compressed_bytes")), *Format(Row, TEXT("change")), *Format(Row, TEXT("delta_bytes"))));
		if (Row->HasField(TEXT("cycle"))) Lines.Add(TEXT("Cycle group ") + Format(Row, TEXT("cycle")));
		Lines.Add(Field(Row, TEXT("chain")));
		const auto Ancestors = Reach({ Package }, INDEX_NONE, true);
		for (const auto& Root : Roots)
			if (Ancestors.Contains(Root)) Lines.Add(TEXT("Root · ") + Field(Packages.FindChecked(Root), TEXT("package")));
		for (auto It = Findings.CreateConstKeyIterator(Package); It; ++It)
		{
			const auto& F = It.Value();
			Lines.Add(Field(F, TEXT("code")) + TEXT(" · ") + Field(F, TEXT("reason")) + TEXT("\n") +
				Field(F, TEXT("action")) + TEXT(" · ") + Field(F, TEXT("verify")));
		}
		const auto& Usage = Rows(Data, TEXT("usage"));
		for (const auto& Ref : Rows(Row, TEXT("usage")))
		{
			const auto R = Object(Ref);
			int32 Stream, Index;
			if (!R || !R->TryGetNumberField(TEXT("stream"), Stream) || !R->TryGetNumberField(TEXT("row"), Index) ||
				!Usage.IsValidIndex(Stream)) continue;
			const FString Table = Field(R, TEXT("table"));
			const auto Source = Object(Usage[Stream]);
			const auto& Entries = Rows(Source, *Table);
			if (!Entries.IsValidIndex(Index)) continue;
			const auto Event = Object(Entries[Index]);
			FString Line = Table;
			for (const TCHAR* Name : { TEXT("stage"), TEXT("group"), TEXT("session"), TEXT("requestId"), TEXT("leaseId"),
				TEXT("code"), TEXT("durationMs"), TEXT("request_id"), TEXT("class"), TEXT("event"), TEXT("serialized_bytes"),
				TEXT("total_ms"), TEXT("match"), TEXT("bytes") })
			{
				if (Event && Event->HasField(Name)) Line += FString::Printf(TEXT(" · %s %s"), Name, *Field(Event, Name));
			}
			int32 RequestIndex;
			const auto& Requests = Rows(Source, TEXT("load_requests"));
			if (Table == TEXT("package_loads") && Event && Event->TryGetNumberField(TEXT("requestIndex"), RequestIndex) &&
				Requests.IsValidIndex(RequestIndex))
			{
				const auto Request = Object(Requests[RequestIndex]);
				Line += FString::Printf(TEXT("\nRequest %s · %s ms · %d of %s packages"),
					*Field(Request, TEXT("id")), *Field(Request, TEXT("duration_ms")),
					Rows(Request, TEXT("packages")).Num(), *Field(Request, TEXT("package_count")));
			}
			if (Field(R, TEXT("sameBuild")) != TEXT("true")) Line += TEXT(" · unverified build");
			Lines.Add(Line);
			if (Lines.Num() > 256) { Lines.Add(TEXT("More rows in exported report.")); break; }
		}
		return FString::Join(Lines, TEXT("\n"));
	}
}
