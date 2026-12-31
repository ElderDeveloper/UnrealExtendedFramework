// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAssetAudit.h"
#include "Misc/PackageName.h"

namespace EFAssetAudit
{
	FGatherSources& OnGatherSources()
	{
		static FGatherSources Delegate;
		return Delegate;
	}

	void FSources::Add(FName Package, const FString& Source)
	{
		if (Package.IsNone() || !FPackageName::IsValidLongPackageName(Package.ToString(), true))
		{
			Gaps.AddUnique(TEXT("Invalid package from ") + Source + TEXT(" / ") + Package.ToString());
			return;
		}
		if (Roots.Num() >= 50000 && !Roots.Contains(Package))
		{
			Gaps.AddUnique(TEXT("Root limit reached (50000)."));
			return;
		}
		FString& Origin = Roots.FindOrAdd(Package);
		if (Origin.IsEmpty()) Origin = Source;
		else if (Origin != Source && Origin.Len() < 512)
		{
			TArray<FString> Labels;
			Origin.ParseIntoArray(Labels, TEXT(", "), true);
			if (!Labels.Contains(Source)) Origin += TEXT(", ") + Source;
		}
	}

	struct FVisit
	{
		FName Package;
		int32 Parent;
		int32 Depth;
		FString Relation;
	};

	// Multi-source breadth-first search. Retain every distinct edge and the first (shortest) parent.
	FReport Traverse(const FOptions& Options, const FSources& Sources, TArray<FName> Candidates, FExpand Expand)
	{
		FReport Report;
		Report.Gaps = Sources.Gaps;
		Report.Notes = Sources.Notes;
		Report.Settings = Options;
		Report.Active = Sources.Active.Array();
		Report.Active.Sort();
		for (const auto& Expected : Options.ExpectedSources)
		{
			if (!Sources.Active.Contains(Expected)) Report.Gaps.AddUnique(TEXT("Missing source: ") + Expected);
		}
		const int32 EdgeLimit = FMath::Clamp(Options.MaxEdges, 1, 500000);
		if (!Options.Gaps.IsEmpty()) Report.Gaps.Add(Options.Gaps);
		const int32 MaxDepth = FMath::Clamp(Options.MaxDepth, 0, 32);
		const int32 Limit = FMath::Clamp(Options.MaxPackages, 1, 50000);
		TArray<FVisit> Visits;
		TMap<FName, int32> Seen;
		auto Admit = [&](FName Name, int32 Parent, int32 Depth, const FString& Kind)
		{
			if (Seen.Contains(Name)) return;
			if (Depth > MaxDepth || Visits.Num() >= Limit)
			{
				Report.Gaps.AddUnique(Depth > MaxDepth ? TEXT("Depth limit reached.") : TEXT("Package limit reached."));
				return;
			}
			Seen.Add(Name, Visits.Num());
			Visits.Add(FVisit{Name, Parent, Depth, Kind});
		};

		TArray<FName> Roots;
		Sources.Roots.GetKeys(Roots);
		Roots.Sort(FNameLexicalLess());
		if (Roots.IsEmpty()) Report.Gaps.Add(TEXT("No valid roots supplied."));
		for (FName Root : Roots)
		{
			Admit(Root, INDEX_NONE, 0, TEXT("Root"));
			if (Seen.Contains(Root)) Report.Roots.Add(Root, Sources.Roots.FindChecked(Root));
		}

		int32 Unknown = 0;
		TArray<FLink> Links;
		for (int32 Index = 0; Index < Visits.Num(); ++Index)
		{
			// Admit may reallocate Visits.
			const FName Current = Visits[Index].Package;
			const int32 Depth = Visits[Index].Depth;
			Links.Reset();
			if (!Expand(Current, Links))
			{
				if (++Unknown <= 12) Report.Gaps.Add(TEXT("Registry metadata unavailable for ") + Current.ToString());
			}
			Links.Sort([](const FLink& A, const FLink& B)
			{
				if (A.Package != B.Package) return A.Package.LexicalLess(B.Package);
				return A.Kind == B.Kind ? A.Scope < B.Scope : A.Kind < B.Kind;
			});
			const FLink* Previous = nullptr;
			for (const auto& Link : Links)
			{
				if (Previous && Link.Package == Previous->Package && Link.Kind == Previous->Kind && Link.Scope == Previous->Scope) continue;
				Previous = &Link;
				if (Report.Edges.Num() >= EdgeLimit)
				{
					Report.Gaps.AddUnique(TEXT("Edge limit reached."));
					break;
				}
				Admit(Link.Package, Index, Depth + 1, Link.Kind);
				if (Seen.Contains(Link.Package))
				{
					const int32 Edge = Report.Edges.Add(FEdge{ Current, Link.Package, Link.Kind, Link.Scope });
					Report.Incoming.Add(Link.Package, Edge);
				}
			}
		}
		if (Unknown > 12) Report.Gaps.Add(FString::Printf(TEXT("%d additional unreadable packages."), Unknown - 12));
		Report.Visited = Visits.Num();
		if (Candidates.IsEmpty() && Options.Candidates.IsEmpty()) Seen.GetKeys(Candidates);
		Candidates.Sort(FNameLexicalLess());
		for (FName Candidate : Candidates)
		{
			FRow& Row = Report.Rows.AddDefaulted_GetRef();
			Row.Package = Candidate.ToString();
			if (const int32* End = Seen.Find(Candidate))
			{
				Row.Status = TEXT("Referenced");
				TArray<int32> Path;
				for (int32 At = *End; At != INDEX_NONE; At = Visits[At].Parent) Path.Add(At);
				const FName Root = Visits[Path.Last()].Package;
				Row.Source = Sources.Roots.FindChecked(Root);
				Row.Chain = Root.ToString();
				for (int32 I = Path.Num() - 2; I >= 0; --I)
				{
					const FVisit& Edge = Visits[Path[I]];
					Row.Chain += TEXT(" -> [") + Edge.Relation + TEXT("] ") + Edge.Package.ToString();
				}
			}
			else Row.Status = Report.Gaps.IsEmpty() ? TEXT("Not reached from scanned roots") : TEXT("Coverage incomplete");
		}
		return Report;
	}
}
