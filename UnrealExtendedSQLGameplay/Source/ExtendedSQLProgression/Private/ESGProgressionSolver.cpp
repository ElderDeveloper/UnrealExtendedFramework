// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGProgressionSolver.h"

namespace ESG::Progression
{
	static bool Holds(const FGate& Gate, const FPuzzle& P, TConstArrayView<int32> Added)
	{
		int32 Met = 0;
		for (const auto& Need : Gate.Needs)
		{
			const auto& N = P.Nodes[Need.Node];
			Met += (Gate.bPurchased ? N.Purchased : N.Owned) + Added[Need.Node] + (Gate.bEffective ? N.Temporary : 0) >= Need.Rank;
		}
		return Met >= Gate.Count;
	}

	/** The same question for a walk and for a state of the search. */
	static const TCHAR* Obstacle(const FPuzzle& P, int32 Node, TConstArrayView<int32> Added)
	{
		const auto& N = P.Nodes[Node];
		if (N.Owned + Added[Node] >= N.Cap) return TEXT("full");
		for (int32 Other : N.Excludes) if (P.Nodes[Other].Owned + Added[Other] > 0) return TEXT("excluded");
		for (const auto& Gate : N.Gates) if (!Holds(Gate, P, Added)) return TEXT("gate");
		int32 Links = 0;
		for (int32 From : N.From) Links += P.Nodes[From].Owned + Added[From] > 0;
		if (!N.bEntry && Links < N.Neighbors) return TEXT("link");
		return N.Owned + Added[Node] >= N.Allowed ? TEXT("condition") : nullptr;
	}

	const TCHAR* FWalk::Blocked(int32 Node) const { return Obstacle(P, Node, Added); }
	FCost FWalk::Cost(int32 Node) const
	{
		FCost Out;
		const auto& N = P.Nodes[Node];
		for (int32 I = 0; I < P.Currencies; ++I) Out.V[I] = N.Price[I].At(Paid[N.Category], Owned(Node));
		return Out;
	}
	void FWalk::Buy(int32 Node, const FCost& Cost)
	{
		++Added[Node];
		for (int64 V : Cost.V) if (V > 0) { ++Paid[P.Nodes[Node].Category]; break; }
	}

	// One number orders the whole search: weighted cost first, then the number of steps.
	static constexpr int64 PerCost = 1024;
	static constexpr int64 Never = MAX_int64 / 4;

	struct FSearch
	{
		struct FLabel
		{
			int64 G = 0, F = 0;
			FCost Cost;
			int32 Parent = -1, Node = -1, Steps = 0;
			/** Bought nodes in order of their number, repeated for further ranks. */
			TArray<int16, TInlineAllocator<12>> Set;
			TArray<int64, TInlineAllocator<4>> Paid;
			/** Cheapest rest of the way to each landmark that still needs a neighbour, and how many of its steps cost something. */
			TArray<int64, TInlineAllocator<8>> Chain, Count;
			bool bClosed = false;
		};

		const FPuzzle& P;
		FAnswer& Out;
		TArray<FLabel> Labels;
		TMap<uint32, TArray<int32, TInlineAllocator<2>>> Known;
		TArray<int32> Heap, Relevant;
		TArray<int32> Need;                    // ranks of each node that no solution can do without
		TArray<int32> Limit;                   // more ranks of a node than this never help
		TArray<int32> Landmarks, Chained;      // those nodes, and those among them that several neighbours can open
		TArray<TArray<int64>> Rest, Paying;    // per chained landmark and node: price and number of the nodes after it on the way there
		TArray<TArray<int32>> Opens;
		TArray<int32> First, Looked, Rivals;   // Rivals forbid each other, so a build must remember them
		TArray<bool> Active;                   // the relevant nodes, by number
		TArray<int32> Now;                     // ranks that the build in hand adds, by node
		int64 Growth = 0;                      // what every paid step at least adds to the price of all later ones
		int32 Counted = 0;                     // the category that grows
		/** Single links without gates. Then the purchases form one line, and its end tells all about the rest. */
		bool bLine = true;
		int32 Look = 0;

		FSearch(const FPuzzle& In, FAnswer& InOut) : P(In), Out(InOut) {}

		int64 Weigh(const FCost& Cost) const
		{
			if (!P.bComparable || P.Currencies == 1) return Cost.V[0];
			double Sum = 0;
			for (int32 I = 0; I < P.Currencies; ++I) Sum += double(Cost.V[I]) * double(P.Weight[I]);
			return static_cast<int64>(FMath::Min(Sum, double(LargestCost)));
		}
		FCost PriceOf(int32 Node, int32 Rank, int64 Paid) const
		{
			FCost Cost;
			for (int32 I = 0; I < P.Currencies; ++I) Cost.V[I] = P.Nodes[Node].Price[I].At(Paid, Rank);
			return Cost;
		}
		static bool Pays(const FCost& Cost)
		{
			for (int64 V : Cost.V) if (V > 0) return true;
			return false;
		}
		static int32 CountIn(const FLabel& L, int32 Node)
		{
			int32 Found = 0;
			for (int16 I : L.Set) Found += I == Node;
			return Found;
		}
		static int32 RankFor(const FGate& Gate, const FGate::FNeed& Need_, const FStop& N)
		{
			return Need_.Rank - (Gate.bEffective ? N.Temporary : 0) + (Gate.bPurchased ? N.Owned - N.Purchased : 0);
		}

		/** Without exclusions a build only opens doors. What this cannot reach, no order of purchases can. */
		bool Reachable()
		{
			TArray<int32> Added;
			Added.SetNumZeroed(P.Nodes.Num());
			for (bool bMore = true; bMore;)
			{
				bMore = false;
				for (int32 I : Relevant)
				{
					const auto& N = P.Nodes[I];
					const int32 Most = FMath::Min(N.Cap, N.Allowed);
					if (N.Owned + Added[I] >= Most) continue;
					bool bGates = true;
					for (const auto& Gate : N.Gates) bGates &= Holds(Gate, P, Added);
					int32 Links = 0;
					for (int32 From : N.From) Links += P.Nodes[From].Owned + Added[From] > 0;
					if (!bGates || (!N.bEntry && Links < N.Neighbors)) continue;
					Added[I] = Most - N.Owned;
					bMore = true;
				}
			}
			return P.Nodes[P.Target].Owned + Added[P.Target] >= P.Rank;
		}

		/** Somebody chose the opposite long ago, or a condition does not hold. */
		bool Barred(int32 Node) const
		{
			if (P.Nodes[Node].Owned >= P.Nodes[Node].Allowed) return true;
			for (int32 Other : P.Nodes[Node].Excludes) if (P.Nodes[Other].Owned) return true;
			return false;
		}
		/** Links that a node still waits for. */
		int32 Waits(const FStop& N) const
		{
			if (N.bEntry) return 0;
			int32 Links = 0;
			for (int32 From : N.From) Links += P.Nodes[From].Owned > 0;
			return FMath::Max(0, N.Neighbors - Links);
		}
		/** Only the target and what can help it. A purchase elsewhere never makes a route cheaper. */
		void FindRelevant()
		{
			Now.SetNumZeroed(P.Nodes.Num());
			Limit.Init(1, P.Nodes.Num());
			Limit[P.Target] = P.Rank;
			Active.SetNumZeroed(P.Nodes.Num());
			auto Include = [&](int32 Node) { if (!Active[Node] && !Barred(Node)) { Active[Node] = true; Relevant.Add(Node); } };
			Include(P.Target);
			for (int32 I = 0; I < Relevant.Num(); ++I)
			{
				const auto& N = P.Nodes[Relevant[I]];
				const int32 Missing_ = Waits(N);
				if (Missing_) for (int32 From : N.From) Include(From);
				bLine &= Missing_ <= 1;
				for (const auto& Gate : N.Gates)
				{
					if (Holds(Gate, P, Now)) continue;
					bLine = false;
					for (const auto& Need_ : Gate.Needs)
					{
						Limit[Need_.Node] = FMath::Max(Limit[Need_.Node], RankFor(Gate, Need_, P.Nodes[Need_.Node]));
						Include(Need_.Node);
					}
				}
			}
			Relevant.Sort();
			// Doors open one after another. After the first look only the neighbours of a purchase are new.
			Opens.SetNum(P.Nodes.Num());
			for (int32 Node : Relevant)
			{
				const auto& N = P.Nodes[Node];
				if (Waits(N)) for (int32 From : N.From) Opens[From].Add(Node);
				for (const auto& Gate : N.Gates) if (!Holds(Gate, P, Now)) for (const auto& Need_ : Gate.Needs) Opens[Need_.Node].AddUnique(Node);
				if (!Obstacle(P, Node, Now) && N.Owned < Limit[Node]) First.Add(Node);
				for (int32 Other : N.Excludes) if (Active[Other]) { Rivals.Add(Node); break; }
			}
			Looked.SetNumZeroed(P.Nodes.Num());
		}
		/** The least that each paid step adds to the later ones. Several price counts, or a policy, promise nothing. */
		void FindGrowth()
		{
			int32 Category = -1;
			int64 Least_ = MAX_int64;
			for (int32 Node : Relevant)
			{
				const auto& N = P.Nodes[Node];
				const auto& Main = N.Price[0];
				if (Main.Policy) return;
				bool bFree = !Main.Increase && !Main.Step;
				double Highest = 0;
				for (int32 I = 0; I < P.Currencies; ++I)
				{
					const auto& Terms = N.Price[I];
					int64 Base = Terms.Base;
					for (int64 V : Terms.ByRank) Base = FMath::Max(Base, V);
					bFree &= !Base;
					Highest += (double(Base) + double(Terms.Increase) * double(P.Paid[N.Category] + MaxSteps) + double(Terms.Step) * N.Cap) * double(FMath::Max<int64>(1, P.Weight[I]));
				}
				if (bFree) continue;
				// A price at the ceiling does not grow any more.
				if ((Category >= 0 && Category != N.Category) || Highest > double(LargestCost) / 2) return;
				Category = N.Category;
				Least_ = FMath::Min(Least_, Main.Increase);
			}
			if (Category < 0) return;
			FCost One;
			One.V[0] = Least_;
			if (Weigh(One) > LargestCost / (MaxSteps * MaxSteps)) return;
			Growth = Weigh(One) * PerCost;
			Counted = Category;
		}

		/** The nodes that may be next in this state, in order. Obstacle has the last word. */
		void Choices(const FLabel& L, TArray<int32>& Into)
		{
			Into.Reset();
			if (bLine)
			{
				if (L.Node < 0) Into = First;
				else if (L.Node == P.Target) Into.Add(P.Target);
				else Into = Opens[L.Node];
				return;
			}
			++Look;
			auto Add = [&](int32 Node) { if (Looked[Node] != Look) { Looked[Node] = Look; Into.Add(Node); } };
			for (int32 Node : First) Add(Node);
			for (int16 Node : L.Set) { Add(Node); for (int32 Next : Opens[Node]) Add(Next); }
			Into.Sort();
		}

		/** Price, or number of paid steps, of the nodes after each node on the cheapest way to a goal. */
		void Backwards(int32 Goal, bool bCount, TArray<int64>& Way) const
		{
			Way.Init(MAX_int64, P.Nodes.Num());
			TArray<TPair<int64,int32>> Queue;
			auto Nearer = [](const TPair<int64,int32>& L, const TPair<int64,int32>& R) { return L.Key < R.Key; };
			Way[Goal] = 0;
			Queue.HeapPush(TPair<int64,int32>(0, Goal), Nearer);
			while (Queue.Num())
			{
				TPair<int64,int32> Top;
				Queue.HeapPop(Top, Nearer);
				if (Top.Key > Way[Top.Value]) continue;
				const auto& N = P.Nodes[Top.Value];
				if (!Waits(N)) continue;
				const int64 Far = Top.Key + (Top.Value == Goal ? 0 : Own(Top.Value, bCount));
				for (int32 From : N.From)
					if (Active[From] && !P.Nodes[From].Owned && Far < Way[From]) { Way[From] = Far; Queue.HeapPush(TPair<int64,int32>(Far, From), Nearer); }
			}
		}
		/** What a node on the way costs. Landmarks are counted by themselves and owned nodes are there already. */
		int64 Own(int32 Node, bool bCount) const
		{
			const auto& N = P.Nodes[Node];
			if (N.Owned || Need[Node]) return 0;
			const FCost Cost = PriceOf(Node, 0, P.Paid[N.Category]);
			return bCount ? Pays(Cost) : Weigh(Cost) * PerCost + 1;
		}
		/** Ranks that every solution contains, and the cheapest way from any node to them. */
		void FindLandmarks()
		{
			Need.SetNumZeroed(P.Nodes.Num());
			TArray<int32> Open;
			auto Require = [&](int32 Node, int32 Rank)
			{
				const auto& N = P.Nodes[Node];
				if (N.Owned >= Rank || Need[Node] >= Rank) return;
				if (!Need[Node]) { Landmarks.Add(Node); Open.Add(Node); }
				Need[Node] = Rank;
			};
			Require(P.Target, P.Rank);
			while (Open.Num())
			{
				const int32 Node = Open.Pop();
				const auto& N = P.Nodes[Node];
				for (const auto& Gate : N.Gates)
					if (Gate.Count >= Gate.Needs.Num())
						for (const auto& Need_ : Gate.Needs) Require(Need_.Node, RankFor(Gate, Need_, P.Nodes[Need_.Node]));
				const int32 Links = Waits(N);
				if (!Links) continue;
				int32 Able = 0;
				for (int32 From : N.From) Able += Active[From] && !P.Nodes[From].Owned;
				if (Able <= Links) for (int32 From : N.From) Require(From, 1);
				else Chained.Add(Node);
			}
			// A long list of chains costs more than it saves.
			if (Chained.Num() > 8) Chained.SetNum(8);
			for (int32 Goal : Chained)
			{
				Backwards(Goal, false, Rest.AddDefaulted_GetRef());
				Backwards(Goal, true, Paying.AddDefaulted_GetRef());
			}
		}

		/** What at least is still missing for the build in hand. Never more than the truth, so the first finished route is
		 * the cheapest. */
		int64 Missing(const FLabel& L) const
		{
			int64 Sum = 0, Paid = 0;
			for (int32 Node : Landmarks)
			{
				const auto& N = P.Nodes[Node];
				for (int32 Rank = N.Owned + Now[Node]; Rank < Need[Node]; ++Rank)
				{
					const FCost Cost = PriceOf(Node, Rank, L.Paid[N.Category]);
					Sum += Weigh(Cost) * PerCost + 1;
					Paid += Pays(Cost);
				}
			}
			// Each of these steps raises the price of those that follow it.
			const int64 Since = L.Paid[Counted] - P.Paid[Counted];
			int64 Most = Growth * (Paid * (Paid - 1) / 2);
			for (int32 I = 0; I < Chained.Num(); ++I)
			{
				if (Now[Chained[I]]) continue;
				if (L.Chain[I] == MAX_int64) return Never;
				const int64 All = Paid + L.Count[I];
				Most = FMath::Max(Most, L.Chain[I] + Growth * (L.Count[I] * Since + All * (All - 1) / 2));
			}
			return Sum + Most;
		}

		/** Compare two routes of the same price and length by the order of their nodes. */
		bool Earlier(int32 A, int32 B) const
		{
			TArray<int32, TInlineAllocator<64>> L, R;
			for (int32 I = A; I >= 0 && Labels[I].Node >= 0; I = Labels[I].Parent) L.Add(Labels[I].Node);
			for (int32 I = B; I >= 0 && Labels[I].Node >= 0; I = Labels[I].Parent) R.Add(Labels[I].Node);
			for (int32 I = 1; I <= L.Num() && I <= R.Num(); ++I)
				if (L[L.Num() - I] != R[R.Num() - I]) return L[L.Num() - I] < R[R.Num() - I];
			return L.Num() < R.Num();
		}
		bool Before(int32 A, int32 B) const
		{
			return Labels[A].F != Labels[B].F ? Labels[A].F < Labels[B].F : Earlier(A, B);
		}

		/** Do two builds have the same possibilities and prices from here on? */
		bool SameFuture(const FLabel& A, const FLabel& B) const
		{
			if (A.Paid != B.Paid) return false;
			if (!bLine) return A.Set == B.Set;
			if (A.Node != B.Node || CountIn(A, P.Target) != CountIn(B, P.Target)) return false;
			for (int32 Node : Rivals) if (CountIn(A, Node) != CountIn(B, Node)) return false;
			return true;
		}
		uint32 HashOf(const FLabel& L) const
		{
			uint32 Hash = 2166136261u;
			auto Mix = [&](uint32 V) { Hash = (Hash ^ V) * 16777619u; };
			if (bLine) Mix(uint32(L.Node + 1));
			else for (int16 I : L.Set) Mix(uint32(I + 1));
			for (int64 I : L.Paid) Mix(uint32(I));
			return Hash;
		}

		/** Keep the better one of two ways to the same future. */
		void Push(FLabel&& Label)
		{
			auto& Same = Known.FindOrAdd(HashOf(Label));
			const int32 Index = Labels.Add(MoveTemp(Label));
			const auto& L = Labels[Index];
			auto First_ = [this](int32 A, int32 B) { return Before(A, B); };
			for (int32 Slot = 0; Slot < Same.Num(); ++Slot)
			{
				const auto& Old = Labels[Same[Slot]];
				if (!SameFuture(Old, L)) continue;
				const bool bEqual = Old.Cost == L.Cost && Old.Steps == L.Steps;
				const bool bOldWins = P.bComparable ? Old.G < L.G || (Old.G == L.G && !Earlier(Index, Same[Slot])) :
					Old.Cost.Covers(L.Cost) && Old.Steps <= L.Steps && !(bEqual && Earlier(Index, Same[Slot]));
				if (bOldWins) { Labels.Pop(EAllowShrinking::No); return; }
				if (!P.bComparable && !(L.Cost.Covers(Old.Cost) && L.Steps <= Old.Steps)) continue;
				Labels[Same[Slot]].bClosed = true;
				Same[Slot] = Index;
				Heap.HeapPush(Index, First_);
				return;
			}
			Same.Add(Index);
			Heap.HeapPush(Index, First_);
		}

		void Accept(int32 Goal)
		{
			FAnswer::FRoute Route;
			for (int32 I = Goal; I >= 0 && Labels[I].Node >= 0; I = Labels[I].Parent) Route.Path.Insert(Labels[I].Node, 0);
			FWalk Walk(P);
			for (int32 Node : Route.Path)
			{
				const FCost Cost = Walk.Cost(Node);
				Walk.Buy(Node, Cost);
				Route.Costs.Add(Cost);
				Route.Total.Add(Cost);
			}
			// The first currency decides who comes first. A later one can be as cheap in it and better in the others.
			Out.Routes.RemoveAll([&](const FAnswer::FRoute& Old) { return Route.Total.Covers(Old.Total); });
			Out.Routes.Add(MoveTemp(Route));
			Out.Result = ESolved::Found;
		}

		void Run()
		{
			FindRelevant();
			if (!Reachable()) return;
			FindGrowth();
			FindLandmarks();
			FLabel Start;
			for (int64 Paid : P.Paid) Start.Paid.Add(Paid);
			for (int32 Chain = 0; Chain < Chained.Num(); ++Chain)
			{
				// A way begins at a node that waits for no link.
				int64 Best = MAX_int64, Fewest = MAX_int64;
				for (int32 Node : Relevant)
					if (!P.Nodes[Node].Owned && !Waits(P.Nodes[Node]) && Rest[Chain][Node] != MAX_int64)
					{
						Best = FMath::Min(Best, Rest[Chain][Node] + Own(Node, false));
						Fewest = FMath::Min(Fewest, Paying[Chain][Node] + Own(Node, true));
					}
				Start.Chain.Add(Best);
				Start.Count.Add(Fewest);
			}
			Start.F = Missing(Start);
			Push(MoveTemp(Start));
			TArray<int32> Options;
			while (Heap.Num())
			{
				int32 Index;
				Heap.HeapPop(Index, [this](int32 A, int32 B) { return Before(A, B); });
				if (Labels[Index].bClosed) continue;
				Labels[Index].bClosed = true;
				// Growing the list moves the labels, so this one is a copy.
				const FLabel L = Labels[Index];
				if (!P.bComparable && Out.Routes.ContainsByPredicate([&](const auto& R) { return R.Total.Covers(L.Cost); })) continue;
				if (P.Nodes[P.Target].Owned + CountIn(L, P.Target) >= P.Rank)
				{
					Accept(Index);
					if (P.bComparable || Out.Routes.Num() >= 16) return;
					continue;
				}
				if (L.Steps >= MaxSteps) { Out.Result = ESolved::Steps; return; }
				Choices(L, Options);
				for (int16 I : L.Set) ++Now[I];
				for (int32 Node : Options)
				{
					if (P.Nodes[Node].Owned + Now[Node] >= Limit[Node] || Obstacle(P, Node, Now)) continue;
					if (++Out.Work > P.Budget) { Out.Result = Out.Routes.Num() ? ESolved::Found : ESolved::Expansions; return; }
					const auto& N = P.Nodes[Node];
					FLabel Next;
					Next.Set = L.Set;
					int32 At = 0;
					while (At < Next.Set.Num() && Next.Set[At] <= Node) ++At;
					Next.Set.Insert(int16(Node), At);
					Next.Paid = L.Paid;
					Next.Chain = L.Chain;
					Next.Count = L.Count;
					Next.Cost = L.Cost;
					const FCost Price = PriceOf(Node, N.Owned + Now[Node], L.Paid[N.Category]);
					Next.Cost.Add(Price);
					if (Pays(Price)) ++Next.Paid[N.Category];
					Next.G = L.G + Weigh(Price) * PerCost + 1;
					Next.Parent = Index;
					Next.Node = Node;
					Next.Steps = L.Steps + 1;
					for (int32 Chain = 0; Chain < Chained.Num(); ++Chain)
					{
						// A line goes on from its end, any other build from wherever it is nearest.
						Next.Chain[Chain] = bLine ? Rest[Chain][Node] : FMath::Min(Next.Chain[Chain], Rest[Chain][Node]);
						Next.Count[Chain] = bLine ? Paying[Chain][Node] : FMath::Min(Next.Count[Chain], Paying[Chain][Node]);
					}
					++Now[Node];
					const int64 Rest_ = Missing(Next);
					--Now[Node];
					if (Rest_ >= Never) continue;
					Next.F = Next.G + Rest_;
					Push(MoveTemp(Next));
				}
				for (int16 I : L.Set) --Now[I];
			}
		}
	};

	FAnswer Solve(const FPuzzle& Puzzle)
	{
		FAnswer Out;
		FSearch(Puzzle, Out).Run();
		return Out;
	}
}
