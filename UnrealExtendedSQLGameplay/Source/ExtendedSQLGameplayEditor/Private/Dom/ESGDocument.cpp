// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGDocument.h"

#include "../Host/ESGPageHost.h"
#include "../Host/ESGProfileDocument.h"
#include "../Script/ESGPageScript.h"
#include "../Script/ESGScript.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace ESG::Page
{
	static FPage* Running = nullptr;

	FPage* FPage::Get() { return Running; }

	FPage::FPage(FOutside InOutside) : Outside(MoveTemp(InOutside)), Fonts(FFonts::Get()), Layout(Fonts)
	{
		if (Outside.Profile)
			Outside.Folder /= TEXT("Workbench_") + FPaths::MakeValidFileName(Outside.Profile->Name());
		InitNames();
		FString Css;
		FFileHelper::LoadFileToString(Css, *(FFonts::Folder() / TEXT("Editor/page.css")));
		Sheet.Load(Css);
	}

	FPage::~FPage()
	{
		if (Running != this) return; // it never started
		AskToClose(); // the script writes down what it still holds
		Timers.Empty();
		Frames.Empty();
		Later.Empty();
		for (FObserver* O : TArray<FObserver*>(Observers)) O->Drop();
		Running = nullptr;
		Active.Reset();
		Hovered.Reset();
		Went.Reset();
		Struck.Reset();
		for (TRef<FElement>& P : Pressed) P.Reset();
		StopScript();
		Moving.Empty();
		Html.Reset();
		Body.Reset();
		Window.Reset();
		Document.Reset();
		Collect(true);
	}

	void FPage::Start()
	{
		check(!Running);
		Running = this;
		PageErrors().Reset();
		Html = new FElement(FStr::Intern(TEXT("html")), false);
		Html->bRoot = true;
		Body = new FElement(FStr::Intern(TEXT("body")), false);
		Html->Insert(Body, nullptr);
		FElement* const App = new FElement(FStr::Intern(TEXT("div")), false);
		App->SetAttr(FStr::Intern(TEXT("id")), FStr::Make(TEXT("app")));
		Body->Insert(App, nullptr);
		FElement* const Files = new FElement(FStr::Intern(TEXT("input")), false);
		Files->SetAttr(FStr::Intern(TEXT("id")), FStr::Make(TEXT("databaseFile")));
		Files->SetAttr(FStr::Intern(TEXT("hidden")), FStr::Make(TEXT("")));
		Body->Insert(Files, nullptr);
		Window = MakeWindow();
		Document = MakeDocument();
		if (Now == 0) Now = FPlatformTime::Seconds();
		Guard([&] { StartScript([&](const TCHAR* Name) { return HostOf(Name); }); });
	}

	// ---- script ----
	void FPage::Guard(TFunctionRef<void()> Work)
	{
		++Depth;
		try { Work(); }
		catch (const FThrow& Error) { LogError({Error.Value}); }
		if (--Depth == 0) RunLater();
	}

	void FPage::RunLater()
	{
		for (int32 Turn = 0; Later.Num() && Turn < 1000; ++Turn)
		{
			const TArray<FVal> List = MoveTemp(Later);
			Later.Reset();
			++Depth;
			for (const FVal& F : List)
			{
				try { Call(F, {}); }
				catch (const FThrow& Error) { LogError({Error.Value}); }
			}
			--Depth;
		}
	}

	double FPage::NextTimer() const
	{
		double Next = Later.Num() || Frames.Num() ? 0 : 1e9;
		// The page can be behind the Workbench tab while a publication arrives.
		if (Outside.Profile && Outside.Profile->NeedsRefresh()) Next = FMath::Min(Next, .1);
		for (const FTimer& T : Timers) Next = FMath::Min(Next, FMath::Max(0., T.Due - Now));
		return Next;
	}

	bool FPage::Dispatch(FEvent& Event, FTarget& To)
	{
		const TRef<FEvent> Hold(&Event);
		TArray<TRef<FTarget>> Path;
		Event.Target = &To;
		if (&To != Window && &To != Document) for (FNode* N = static_cast<FNode*>(&To); N; N = N->Parent) Path.Add(N);
		if (&To != Window) Path.AddUnique(Document);
		Path.Add(Window);
		const auto Tell = [&](FTarget& At, int32 Phase)
		{
			Event.Current = &At;
			++At.Hearing;
			for (int32 I = 0, Num = At.Listeners.Num(); I < Num && !Event.bStoppedNow; ++I)
			{
				const FListener L = At.Listeners[I];
				if (L.bGone || L.Type != Event.Type || Phase == 0 && !L.bCapture || Phase == 2 && L.bCapture) continue;
				Guard([&] { Call(L.Call, {FVal(&Event)}); });
			}
			if (--At.Hearing == 0) At.Listeners.RemoveAll([](const FListener& L) { return L.bGone; });
		};
		for (int32 I = Path.Num() - 1; I > 0 && !Event.bStopped; --I) Tell(*Path[I], 0);
		if (!Event.bStopped) Tell(*Path[0], 1);
		for (int32 I = 1; I < Path.Num() && Event.bBubbles && !Event.bStopped; ++I) Tell(*Path[I], 2);
		Event.Current.Reset();
		return !Event.bPrevented;
	}

	bool FPage::Fire(FTarget& To, const TCHAR* Type, bool bBubbles)
	{
		const TRef<FEvent> E(new FEvent(Type));
		E->bBubbles = bBubbles;
		return Dispatch(*E, To);
	}

	void FPage::Tick(double Seconds)
	{
		Now = Seconds;
		if (Outside.Profile && Outside.Profile->NeedsRefresh() && !IsWaiting()
			&& !Pressed[0] && !Pressed[1] && !Pressed[2]) TickProfile(*this);
		TArray<FTimer> Due;
		for (int32 I = 0; I < Timers.Num();) if (Timers[I].Due <= Now) { Due.Add(Timers[I]); Timers.RemoveAt(I); } else ++I;
		Due.StableSort([](const FTimer& A, const FTimer& B) { return A.Due < B.Due; });
		for (const FTimer& T : Due) if (T.Id > 0) Guard([&] { Call(T.Call, {}); });
		const TArray<FTimer> Now_ = MoveTemp(Frames);
		Frames.Reset();
		for (const FTimer& T : Now_) Guard([&] { Call(T.Call, {FVal(PerformanceNow())}); });
		if (Moving.Num()) AdvanceMotions();
		Update();
		for (int32 Turn = 0; Turn < 5 && Observe(); ++Turn) Update();
		if (Pointer.X >= 0 && bDirty) Hover(ElementAt(Pointer));
		Update();
		CheckFocus();
		if (Depth == 0) CollectIfNeeded();
	}

	bool FPage::Observe()
	{
		bool bAny = false;
		for (FObserver* O : TArray<FObserver*>(Observers))
		{
			bool bChanged = false;
			for (FObserver::FSeen& S : O->Seen)
			{
				const FVector2f Size(S.Of->InnerWidth(), S.Of->InnerHeight());
				if (S.Size.Equals(Size, .01f)) continue;
				S.Size = Size;
				bChanged = true;
			}
			if (!bChanged) continue;
			const TRef<FObserver> Hold(O);
			Guard([&] { Call(O->Call, {}); });
			bAny = true;
		}
		return bAny;
	}

	// ---- styles ----
	static bool SameInherited(const FStyle& A, const FStyle& B)
	{
		const auto Dye = [](const FDye& X, const FDye& Y) { return X.Kind == Y.Kind && X.Colour == Y.Colour && X.Id == Y.Id; };
		return A.Vars == B.Vars && A.Font == B.Font && A.Ink == B.Ink && A.Leading == B.Leading && A.TextAlign == B.TextAlign && A.Space == B.Space && A.Cursor == B.Cursor && A.bAnywhere == B.bAnywhere && A.bHidden == B.bHidden
			&& A.bNoPointer == B.bNoPointer && A.bStrokePointer == B.bStrokePointer && A.bNoSelect == B.bNoSelect && A.TextShadow.Num() == B.TextShadow.Num() && Dye(A.Fill, B.Fill) && Dye(A.Stroke, B.Stroke) && A.StrokeWidth == B.StrokeWidth
			&& A.DashOffset == B.DashOffset && A.FillOpacity == B.FillOpacity && A.StrokeOpacity == B.StrokeOpacity && A.Dash == B.Dash && A.Cap == B.Cap && A.Join == B.Join && A.Anchor == B.Anchor && A.bStrokeFirst == B.bStrokeFirst && A.Display == B.Display;
	}

	/** Whether a value that can change over time is the same in both. */
	static bool SameWay(const FStyle& A, const FStyle& B, EProp P)
	{
		switch (P)
		{
		case EProp::color: return A.Ink == B.Ink;
		case EProp::background: case EProp::background_color: return A.Back == B.Back;
		case EProp::border_color: for (int32 I = 0; I < 4; ++I) if (!((A.bEdgeInk[I] ? A.EdgeInk[I] : A.Ink) == (B.bEdgeInk[I] ? B.EdgeInk[I] : B.Ink))) return false; return true;
		case EProp::opacity: return A.Opacity == B.Opacity;
		case EProp::width: return A.Width == B.Width;
		case EProp::height: return A.Height == B.Height;
		case EProp::left: return A.Inset[3] == B.Inset[3];
		case EProp::top: return A.Inset[0] == B.Inset[0];
		case EProp::transform:
			if (A.Moves.Num() != B.Moves.Num()) return false;
			for (int32 I = 0; I < A.Moves.Num(); ++I) if (A.Moves[I].Kind != B.Moves[I].Kind || !(A.Moves[I].X == B.Moves[I].X) || !(A.Moves[I].Y == B.Moves[I].Y) || A.Moves[I].A != B.Moves[I].A || A.Moves[I].B != B.Moves[I].B) return false;
			return true;
		case EProp::box_shadow:
			if (A.Shadows.Num() != B.Shadows.Num()) return false;
			for (int32 I = 0; I < A.Shadows.Num(); ++I) if (!(A.Shadows[I].Ink == B.Shadows[I].Ink) || A.Shadows[I].Blur != B.Shadows[I].Blur || A.Shadows[I].Spread != B.Shadows[I].Spread || A.Shadows[I].X != B.Shadows[I].X || A.Shadows[I].Y != B.Shadows[I].Y) return false;
			return true;
		case EProp::filter: if (A.Filters.Num() != B.Filters.Num()) return false; for (int32 I = 0; I < A.Filters.Num(); ++I) if (A.Filters[I].Amount != B.Filters[I].Amount) return false; return true;
		case EProp::stroke: return A.Stroke.Kind == B.Stroke.Kind && A.Stroke.Colour == B.Stroke.Colour;
		case EProp::fill: return A.Fill.Kind == B.Fill.Kind && A.Fill.Colour == B.Fill.Colour;
		case EProp::stroke_dashoffset: return A.DashOffset == B.DashOffset;
		default: return true;
		}
	}

	/** The values that place a box. A style that changes one of them moves the box on purpose, and the scroll stays. */
	static bool Reshapes(const FStyle& A, const FStyle& B)
	{
		for (int32 I = 0; I < 4; ++I) if (!(A.Margin[I] == B.Margin[I] && A.Padding[I] == B.Padding[I] && A.Inset[I] == B.Inset[I])) return true;
		return A.Position != B.Position || !SameWay(A, B, EProp::transform) || !(A.Width == B.Width && A.Height == B.Height && A.MinWidth == B.MinWidth && A.MinHeight == B.MinHeight && A.MaxWidth == B.MaxWidth && A.MaxHeight == B.MaxHeight);
	}

	static bool IsFrame(const FStyle& S) { return S.Position != EPosition::Static || S.Moves.Num() > 0; }

	static void Rehome(FElement& E)
	{
		for (FNode* N = E.First; N; N = N->Next)
			if (FElement* C = N->Element())
			{
				if (C->Style && (C->Style->Position == EPosition::Absolute || C->Style->Position == EPosition::Fixed)) { C->Untie(); C->MarkFlow(); }
				Rehome(*C);
			}
	}

	void FPage::PseudoOf(FElement& E, EPseudo Pseudo, TRef<FElement>& Slot)
	{
		if (!Sheet.HasPseudo(Pseudo)) return;
		const TSharedRef<const FStyle> New = Sheet.Compute(E, E.Base, Pseudo, View);
		if (!New->bContent || New->Display == EDisplay::None)
		{
			if (!Slot) return;
			Slot->Untie();
			Slot->MarkFlow();
			Slot->Parent = nullptr;
			Slot.Reset();
			return;
		}
		const bool bNew = !Slot;
		if (bNew)
		{
			Slot = new FElement(FStr::Intern(TEXT("::pseudo")), false);
			Slot->Parent = &E;
			Slot->Pseudo = Pseudo;
		}
		if (Slot->Base == New) return;
		const TSharedPtr<const FStyle> Old = Slot->Base;
		Slot->Base = New;
		Slot->Style = New;
		if (!Old || Old->Content != New->Content) { Slot->Clear(); if (!New->Content.IsEmpty()) { Slot->Insert(new FTextNode(New->Content), nullptr); } Slot->bRestyle = Slot->bBelow = Slot->bAllBelow = false; }
		if (!Old || !FLayout::SamePlace(*Old, *New)) { Slot->Untie(); Slot->bKids = true; Slot->MarkFlow(); }
		else StartMotion(*Slot, Old, New);
		bDirty = true;
	}

	void FPage::StyleOne(FElement& E, const TSharedPtr<const FStyle>& Parent)
	{
		const TSharedRef<const FStyle> New = Sheet.Compute(E, Parent, EPseudo::None, View);
		++StyledCount;
		if (E.Base != New)
		{
			const TSharedPtr<const FStyle> Old = E.Base, Shown = E.Style;
			E.Base = New;
			E.Style = New;
			bDirty = true;
			if (!Old || Old->Display != New->Display || Old->Position != New->Position || Old->Order != New->Order)
			{
				E.Untie();
				E.bKids = true;
				E.MarkFlow();
			}
			else if (!FLayout::SamePlace(*Old, *New))
			{
				E.bKids = true;
				const EDisplay D = New->Display;
				if (D == EDisplay::Inline || D == EDisplay::Contents || D == EDisplay::InlineBlock || D == EDisplay::InlineFlex || D == EDisplay::InlineGrid) E.MarkFlow(); else E.MarkLayout();
			}
			if (Old && IsFrame(*Old) != IsFrame(*New)) Rehome(E);
			if (New->Display != EDisplay::None && (New->Transitions.Num() || New->Plays.Num() || E.Motion)) StartMotion(E, Old && Old->Display != EDisplay::None ? Shown : nullptr, New);
			if (Shown && Reshapes(*Shown, *E.Style)) E.Reshaped = Laps;
		}
		PseudoOf(E, EPseudo::Before, E.Before);
		PseudoOf(E, EPseudo::After, E.After);
	}

	void FPage::StyleTree(FElement& E, const TSharedPtr<const FStyle>& Parent, bool bAll)
	{
		bool bKids = bAll || E.bAllBelow;
		const bool bBelow = E.bBelow;
		if (bAll || E.bRestyle)
		{
			const TSharedPtr<const FStyle> Old = E.Base;
			StyleOne(E, Parent);
			bKids |= !Old || Old != E.Base && !SameInherited(*Old, *E.Base);
		}
		E.bRestyle = E.bBelow = E.bAllBelow = false;
		if (E.Base->Display == EDisplay::None) { if (bKids) E.bAllBelow = E.bBelow = true; return; } // it is worked out when it shows
		if (bKids || bBelow) for (FNode* N = E.First; N; N = N->Next) if (FElement* C = N->Element()) StyleTree(*C, E.Base, bKids);
	}

	void FPage::Resize(float W, float H, float InScale)
	{
		if (View.Width == W && View.Height == H && Scale == InScale) return;
		View.Width = W;
		View.Height = H;
		Scale = InScale;
		Sheet.Forget();
		if (!Html) return;
		Html->bRestyle = Html->bAllBelow = Html->bBelow = true;
		Html->MarkLayout();
		bStyles = bPlaces = bDirty = true;
		Fire(*Window, TEXT("resize"), false);
	}

	// ---- a scroll that follows its content, as browsers have it ----
	namespace
	{
		bool IsInline(const FElement& E) { return E.Style->Display == EDisplay::Contents || E.Style->Display == EDisplay::Inline && !E.bSvg; }

		/** Finds what keeps its place: the first box or text that is all to be seen. In a box that is cut off it goes on inside. */
		struct FTopBox
		{
			const FElement& In;
			const FLayout& Layout;
			FNode* Found = nullptr;

			FTopBox(const FElement& E, const FLayout& InLayout) : In(E), Layout(InLayout), View(FVector2f(E.Border[3], E.Border[0]), FVector2f(E.Border[3] + E.ViewWidth(), E.Border[0] + E.ViewHeight())) {}

			/** Where something stands in the frame. Nothing for what does not scroll along. */
			bool Place(const FNode& N, FBox2f& Out)
			{
				FBox2f B;
				FSlateRenderTransform T;
				if (const FTextNode* Text = N.TextNode())
				{
					const FElement* Block = N.Parent;
					while (Block && Block->Style && IsInline(*Block)) Block = Block->Parent;
					if (!Block || !Block->Style || !Layout.TextBox(*Block, *Text, Hint, B) || !Go(Block)) return false;
					T = (Block->Style->Clips() ? FSlateRenderTransform(FVector2f(-Block->ScrollX, -Block->ScrollY)) : FSlateRenderTransform()).Concatenate(Way);
				}
				else
				{
					const FElement& E = *N.Element();
					if (!Go(E.Holder)) return false;
					T = Step(E).Concatenate(Way);
					B = FBox2f(FVector2f::ZeroVector, FVector2f(E.W, FMath::Max(E.H, E.ReachY)));
				}
				Out = FBox2f(ForceInit);
				for (const FVector2f P : {B.Min, FVector2f(B.Max.X, B.Min.Y), FVector2f(B.Min.X, B.Max.Y), B.Max}) Out += T.TransformPoint(P);
				return true;
			}

			/** Answers whether something was found, so that nothing after it counts. */
			bool Look(FNode& N)
			{
				static const FStr* const Svg = FStr::Intern(TEXT("svg"));
				bool bCut = false;
				FElement* const E = N.Element();
				if (E && (!E->Shows() || E->bSvg && E->Tag != Svg)) return false;
				if (!E || !IsInline(*E))
				{
					if (E && (E->Style->Position == EPosition::Fixed || E->Style->Position == EPosition::Sticky)) return false;
					FBox2f B;
					if (!Place(N, B) || B.Max.X <= B.Min.X || B.Max.Y <= B.Min.Y || B.Min.X >= View.Max.X || B.Max.X <= View.Min.X || B.Min.Y >= View.Max.Y || B.Max.Y <= View.Min.Y) return false;
					Found = &N;
					if (!E || B.Min.X >= View.Min.X && B.Max.X <= View.Max.X && B.Min.Y >= View.Min.Y && B.Max.Y <= View.Max.Y) return true;
					bCut = true;
				}
				if (!E->bSvg && !E->IsField()) for (FNode* C = E->First; C; C = C->Next) if (Look(*C)) return true;
				return bCut;
			}

		private:
			static FSlateRenderTransform Step(const FElement& E)
			{
				FVector2f At(E.X, E.Y);
				if (E.Holder->Style && E.Holder->Style->Clips()) At -= FVector2f(E.Holder->ScrollX, E.Holder->ScrollY);
				return FPage::MovesOf(E).Concatenate(FSlateRenderTransform(At));
			}

			/** The way from the corner of a box to that of the frame. */
			bool Go(const FElement* From)
			{
				if (From == Around) return bInside;
				Around = From;
				Way = FSlateRenderTransform();
				for (; From && From != &In; From = From->Holder)
				{
					if (!From->Holder) { From = nullptr; break; }
					Way = Way.Concatenate(Step(*From));
				}
				return bInside = From != nullptr;
			}

			const FBox2f View;
			FLayout::FHint Hint;
			const FElement* Around = nullptr;
			FSlateRenderTransform Way;
			bool bInside = false;
		};
	}

	void FPage::Follow(FElement& E)
	{
		if (E.ScrollY != 0 && !E.IsField() && !Stays.ContainsByPredicate([&](const FStay& S) { return S.In == &E; })) Stays.Emplace_GetRef().In = &E;
	}

	/** Before a layout: what has to keep its place, and where it stands. */
	void FPage::Remember(FStay& S)
	{
		const auto Up = [&](const FElement* U) { return U == S.In ? nullptr : U->Parent; };
		if (S.Box) for (const FElement* U = S.Box->bText ? S.Box->Parent : S.Box->Element(); U; U = Up(U)) if (!U->Shows()) { S.Box = nullptr; break; }
		if (!S.bWaits)
		{
			if (S.In->ScrollY == 0 || !S.In->Shows()) { S.Box = nullptr; return; }
			if (!S.Box)
			{
				FTopBox Top(*S.In, Layout);
				for (FNode* N = S.In->First; N; N = N->Next) if (Top.Look(*N)) break;
				FBox2f B;
				if (!Top.Found || !Top.Place(*Top.Found, B)) return;
				S.Box = Top.Found;
				S.At = B.Min.Y;
			}
			S.bWaits = true;
			S.bReshaped = false;
		}
		if (S.Box) for (const FElement* U = S.Box->bText ? S.Box->Parent : S.Box->Element(); U && !S.bReshaped; U = Up(U)) S.bReshaped = U->Reshaped == Laps;
	}

	/** After it: scrolls as far as that has moved. */
	void FPage::Settle()
	{
		for (FStay& S : Stays)
		{
			if (!S.bWaits) continue;
			S.bWaits = false;
			if (!S.Box) continue;
			FBox2f B;
			if (!FTopBox(*S.In, Layout).Place(*S.Box, B)) { S.Box = nullptr; continue; }
			const float By = FMath::RoundToFloat(B.Min.Y) - FMath::RoundToFloat(S.At);
			if (By == 0) continue;
			if (S.bReshaped) { S.Box = nullptr; continue; }
			const float To = FMath::Clamp(S.In->ScrollY + By, 0.f, ScrollRoom(*S.In).Y);
			bDirty |= To != S.In->ScrollY;
			S.In->ScrollY = To;
		}
		Stays.RemoveAll([](const FStay& S) { return S.In->ScrollY == 0; });
	}

	void FPage::FixScroll(FElement& E, bool& bChanged)
	{
		if (E.Style && E.Style->Clips())
		{
			const FVector2f Room = E.ScrollX != 0 || E.ScrollY != 0 ? ScrollRoom(E) : FVector2f::ZeroVector;
			const float X = FMath::Clamp(E.ScrollX, 0.f, Room.X), Y = FMath::Clamp(E.ScrollY, 0.f, Room.Y);
			if (X != E.ScrollX || Y != E.ScrollY) { E.ScrollX = X; E.ScrollY = Y; bChanged = true; }
			Follow(E);
		}
		for (FNode* N = E.First; N; N = N->Next) if (FElement* C = N->Element()) if (C->Shows()) FixScroll(*C, bChanged);
	}

	/** Containers whose width decides about rules inside. */
	static bool ContainersMoved(FElement& E)
	{
		bool bAny = false;
		if (E.Style && E.Style->Container && E.StyledWidth != E.InnerWidth()) { E.StyledWidth = E.InnerWidth(); E.bAllBelow = E.bBelow = true; for (FElement* U = E.Parent; U; U = U->Parent) U->bBelow = true; bAny = true; }
		for (FNode* N = E.First; N; N = N->Next) if (FElement* C = N->Element()) if (C->Shows()) bAny |= ContainersMoved(*C);
		return bAny;
	}

	void FPage::Update()
	{
		if (bUpdating || !Html || !bStyles && !bPlaces) return;
		bUpdating = bReach = true;
		for (int32 Turn = 0; Turn < 4 && (bStyles || bPlaces); ++Turn)
		{
			if (bStyles) { bStyles = false; StyleTree(*Html, nullptr, false); }
			if (bPlaces)
			{
				for (FStay& S : Stays) Remember(S);
				bPlaces = false;
				Layout.Run(*Html, View.Width, View.Height);
				++Laps;
				bDirty = true;
			}
			if (ContainersMoved(*Html)) bStyles = true;
		}
		Settle();
		FixScroll(*Html, bDirty);
		bUpdating = false;
	}

	void FPage::CheckFocus()
	{
		if (!Active) return;
		bool bGone = Active->bDisabled || !Active->Style || Active->Style->bHidden;
		for (const FElement* U = Active; U && !bGone; U = U->Parent) bGone = !U->Shows();
		if (bGone) Focus(nullptr, false);
	}

	void FPage::Forget(FTextNode& T)
	{
		for (FStay& S : Stays) if (S.Box == &T) S.Box = nullptr;
	}

	void FPage::Forget(FElement& E)
	{
		if (Struck && E.Contains(Struck)) Struck.Reset();
		if (Went && E.Contains(Went)) { FElement* const Before = E.Beside(-1); bPast = Before != nullptr; Went = Before ? Before : E.Parent; }
		if (Active && E.Contains(Active)) { Active->bFocus = Active->bFocusSeen = false; for (FElement* U = Active; U; U = U->Parent) U->bFocusIn = false; Active.Reset(); }
		if (Hovered && E.Contains(Hovered)) Hover(E.Parent);
		for (TRef<FElement>& P : Pressed) if (P && E.Contains(P)) P = E.Parent;
		Moving.RemoveAll([&](FElement* M) { return E.Contains(M); });
		Stays.RemoveAll([&](const FStay& S) { return E.Contains(S.In); });
		for (FStay& S : Stays) if (S.Box && E.Contains(S.Box)) S.Box = nullptr;
	}

	static FLen Between(const FLen& A, const FLen& B, float T)
	{
		if (!A.IsSet() || !B.IsSet() || A.Pick || B.Pick) return T < .5f ? A : B;
		return FLen::Of(FMath::Lerp(A.Px, B.Px, T), FMath::Lerp(A.Share, B.Share, T));
	}

	static void Blend(FStyle& Out, const FStyle& A, const FStyle& B, EProp P, float T)
	{
		switch (P)
		{
		case EProp::color: Out.Ink = FInk::Mix(A.Ink, B.Ink, T); break;
		case EProp::background: case EProp::background_color: Out.Back = FInk::Mix(A.Back, B.Back, T); break;
		case EProp::border_color: for (int32 I = 0; I < 4; ++I) { Out.EdgeInk[I] = FInk::Mix(A.bEdgeInk[I] ? A.EdgeInk[I] : A.Ink, B.bEdgeInk[I] ? B.EdgeInk[I] : B.Ink, T); Out.bEdgeInk[I] = true; } break;
		case EProp::opacity: Out.Opacity = FMath::Lerp(A.Opacity, B.Opacity, T); break;
		case EProp::width: Out.Width = Between(A.Width, B.Width, T); break;
		case EProp::height: Out.Height = Between(A.Height, B.Height, T); break;
		case EProp::left: Out.Inset[3] = Between(A.Inset[3], B.Inset[3], T); break;
		case EProp::top: Out.Inset[0] = Between(A.Inset[0], B.Inset[0], T); break;
		case EProp::transform:
		{
			const TArray<FMove>& Long = A.Moves.Num() >= B.Moves.Num() ? A.Moves : B.Moves;
			Out.Moves.Reset();
			for (int32 I = 0; I < Long.Num(); ++I)
			{
				FMove None;
				None.Kind = Long[I].Kind;
				if (None.Kind == FMove::Rotate) None.A = 0;
				const FMove& X = A.Moves.IsValidIndex(I) && A.Moves[I].Kind == Long[I].Kind ? A.Moves[I] : None;
				const FMove& Y = B.Moves.IsValidIndex(I) && B.Moves[I].Kind == Long[I].Kind ? B.Moves[I] : None;
				FMove M;
				M.Kind = Long[I].Kind;
				M.X = Between(X.X, Y.X, T);
				M.Y = Between(X.Y, Y.Y, T);
				M.A = FMath::Lerp(X.A, Y.A, T);
				M.B = FMath::Lerp(X.B, Y.B, T);
				Out.Moves.Add(M);
			}
			break;
		}
		case EProp::box_shadow:
		{
			const TArray<FShadow>& Long = A.Shadows.Num() >= B.Shadows.Num() ? A.Shadows : B.Shadows;
			Out.Shadows.Reset();
			for (int32 I = 0; I < Long.Num(); ++I)
			{
				FShadow None;
				None.bInset = Long[I].bInset;
				const FShadow& X = A.Shadows.IsValidIndex(I) ? A.Shadows[I] : None;
				const FShadow& Y = B.Shadows.IsValidIndex(I) ? B.Shadows[I] : None;
				FShadow S = Long[I];
				S.X = FMath::Lerp(X.X, Y.X, T);
				S.Y = FMath::Lerp(X.Y, Y.Y, T);
				S.Blur = FMath::Lerp(X.Blur, Y.Blur, T);
				S.Spread = FMath::Lerp(X.Spread, Y.Spread, T);
				S.Ink = FInk::Mix(X.Ink, Y.Ink, T);
				Out.Shadows.Add(S);
			}
			break;
		}
		case EProp::filter:
		{
			const TArray<FFilter>& Long = A.Filters.Num() >= B.Filters.Num() ? A.Filters : B.Filters;
			Out.Filters = Long;
			for (int32 I = 0; I < Long.Num(); ++I)
			{
				const float None = Long[I].Kind == FFilter::Grayscale || Long[I].Kind == FFilter::Blur ? 0 : 1;
				Out.Filters[I].Amount = FMath::Lerp(A.Filters.IsValidIndex(I) ? A.Filters[I].Amount : None, B.Filters.IsValidIndex(I) ? B.Filters[I].Amount : None, T);
			}
			break;
		}
		case EProp::stroke: if (A.Stroke.Kind == FDye::Ink && B.Stroke.Kind == FDye::Ink) Out.Stroke.Colour = FInk::Mix(A.Stroke.Colour, B.Stroke.Colour, T); break;
		case EProp::fill: if (A.Fill.Kind == FDye::Ink && B.Fill.Kind == FDye::Ink) Out.Fill.Colour = FInk::Mix(A.Fill.Colour, B.Fill.Colour, T); break;
		case EProp::stroke_dashoffset: Out.DashOffset = FMath::Lerp(A.DashOffset, B.DashOffset, T); break;
		default: break;
		}
	}

	static float Eased(const float (&E)[4], float X)
	{
		if (X <= 0 || X >= 1) return FMath::Clamp(X, 0.f, 1.f);
		const auto At = [](float P1, float P2, float T) { const float U = 1 - T; return 3 * U * U * T * P1 + 3 * U * T * T * P2 + T * T * T; };
		float Low = 0, High = 1;
		for (int32 I = 0; I < 16; ++I) { const float Mid = (Low + High) / 2; (At(E[0], E[2], Mid) < X ? Low : High) = Mid; }
		return At(E[1], E[3], (Low + High) / 2);
	}

	static const EProp Animated[] = {EProp::color, EProp::background_color, EProp::border_color, EProp::opacity, EProp::width, EProp::height, EProp::left, EProp::top, EProp::transform, EProp::box_shadow, EProp::filter, EProp::stroke, EProp::fill};

	void FPage::StartMotion(FElement& E, const TSharedPtr<const FStyle>& From, const TSharedRef<const FStyle>& To)
	{
		TSharedPtr<FMotion> M = E.Motion ? E.Motion : MakeShared<FMotion>();
		if (From)
		{
			// What is on its way to somewhere else now starts from where it is.
			M->Ways.RemoveAll([&](const FMotion::FWay& W) { return !SameWay(*From, *To, W.How.Prop) || true; });
			for (const FMotionOf& T : To->Transitions)
			{
				if (T.Time <= 0) continue;
				for (const EProp P : Animated)
				{
					const bool bMine = T.bAll || T.Prop == P || T.Prop == EProp::background && P == EProp::background_color;
					if (!bMine || SameWay(*From, *To, P)) continue;
					FMotion::FWay W;
					W.How = T;
					W.How.Prop = P;
					W.How.bAll = false;
					W.Begin = Now;
					W.From = From;
					M->Ways.RemoveAll([P](const FMotion::FWay& O) { return O.How.Prop == P; });
					M->Ways.Add(W);
				}
			}
		}
		for (const FPlay& Play : To->Plays)
		{
			if (M->Shows.ContainsByPredicate([&](const FMotion::FShow& S) { return S.Play.Name == Play.Name; })) continue;
			const TArray<FFrame>* const Frames_ = Sheet.Frames(Play.Name);
			if (!Frames_ || Play.Time <= 0) continue;
			FMotion::FShow S;
			S.Play = Play;
			S.Begin = Now + Play.Delay;
			const auto Add = [&](float At, const TArray<FDecl>* Decls)
			{
				TArray<EProp> Props;
				TSharedPtr<const FStyle> Style = To;
				if (Decls)
				{
					const TSharedRef<FStyle> Made = MakeShared<FStyle>(*To);
					Sheet.Apply(*Made, *Decls, *To, View);
					for (const FDecl& D : *Decls) Props.Add(D.Prop);
					Style = Made;
				}
				S.Frames.Emplace(At, Style);
				S.Props.Add(Props);
			};
			if (Frames_->IsEmpty() || (*Frames_)[0].At > 0) Add(0, nullptr);
			for (const FFrame& F : *Frames_) Add(F.At, &F.Decls);
			if (S.Frames.Last().Key < 1) Add(1, nullptr);
			M->Shows.Add(MoveTemp(S));
		}
		M->Shows.RemoveAll([&](const FMotion::FShow& S) { return !To->Plays.ContainsByPredicate([&](const FPlay& P) { return P.Name == S.Play.Name; }); });
		if (!M->Ways.Num() && !M->Shows.Num()) { E.Motion.Reset(); Moving.Remove(&E); return; }
		E.Motion = M;
		Moving.AddUnique(&E);
	}

	void FPage::AdvanceMotions()
	{
		for (int32 At = 0; At < Moving.Num(); ++At)
		{
			FElement& E = *Moving[At];
			FMotion& M = *E.Motion;
			const TSharedRef<FStyle> Shown = MakeShared<FStyle>(*E.Base);
			bool bPlace = false, bGoes = false;
			const auto Set = [&](const FStyle& A, const FStyle& B, EProp P, float T) { Blend(*Shown, A, B, P, T); bReach |= P != EProp::opacity && P != EProp::color && P != EProp::background_color && P != EProp::border_color; bPlace |= P == EProp::width || P == EProp::height || P == EProp::left || P == EProp::top; };
			for (int32 I = 0; I < M.Ways.Num();)
			{
				const FMotion::FWay& W = M.Ways[I];
				const float T = (float)((Now - W.Begin - W.How.Delay) / W.How.Time);
				if (T >= 1) { bPlace |= W.How.Prop == EProp::width || W.How.Prop == EProp::height || W.How.Prop == EProp::left || W.How.Prop == EProp::top; M.Ways.RemoveAt(I); continue; }
				Set(*W.From, *E.Base, W.How.Prop, Eased(W.How.Ease, T));
				bGoes = true;
				++I;
			}
			for (FMotion::FShow& S : M.Shows)
			{
				double T = (Now - S.Begin) / S.Play.Time;
				if (T < 0) { bGoes = true; if (!S.Play.bBackwards) continue; T = 0; }
				if (T >= S.Play.Times) { if (!S.Play.bForwards) continue; T = 1; } else { bGoes = true; T = FMath::Fmod(T, 1.); }
				int32 I = 0;
				while (I + 2 < S.Frames.Num() && S.Frames[I + 1].Key <= T) ++I;
				const float From = S.Frames[I].Key, To = S.Frames[I + 1].Key, Part = Eased(S.Play.Ease, To > From ? ((float)T - From) / (To - From) : 1);
				TArray<EProp> Props = S.Props[I];
				for (const EProp P : S.Props[I + 1]) Props.AddUnique(P);
				for (const EProp P : Props) Set(*S.Frames[I].Value, *S.Frames[I + 1].Value, P, Part);
			}
			if (Reshapes(*E.Style, *Shown)) E.Reshaped = Laps;
			E.Style = Shown;
			if (bPlace) { E.MarkLayout(); }
			bDirty = true;
			if (!bGoes)
			{
				if (!M.Shows.ContainsByPredicate([](const FMotion::FShow& S) { return S.Play.bForwards; })) E.Style = E.Base;
				bReach = true;
				Moving.RemoveAt(At--);
			}
		}
	}

	// ---- places ----
	FSlateRenderTransform FPage::MovesOf(const FElement& E)
	{
		FSlateRenderTransform T;
		if (!E.Style || !E.Style->Moves.Num()) return T;
		const FVector2f Origin(E.Style->OriginX.Get(E.W), E.Style->OriginY.Get(E.H));
		T = FSlateRenderTransform(-Origin);
		for (int32 I = E.Style->Moves.Num() - 1; I >= 0; --I)
		{
			const FMove& M = E.Style->Moves[I];
			if (M.Kind == FMove::Translate) T = T.Concatenate(FSlateRenderTransform(FVector2f(M.X.Get(E.W), M.Y.Get(E.H))));
			else if (M.Kind == FMove::Scale) T = T.Concatenate(FSlateRenderTransform(FScale2f(M.A, M.B)));
			else T = T.Concatenate(FSlateRenderTransform(FQuat2f(FMath::DegreesToRadians(M.A))));
		}
		return T.Concatenate(FSlateRenderTransform(Origin));
	}

	FVector2f FPage::StickyShift(const FElement& E)
	{
		if (!E.Style || E.Style->Position != EPosition::Sticky || !E.Holder) return FVector2f::ZeroVector;
		const FElement* Around = E.Holder;
		while (Around->Holder && (Around->Style->Display == EDisplay::TableRow || Around->Style->Display == EDisplay::TableHead || Around->Style->Display == EDisplay::TableBody)) Around = Around->Holder;
		FVector2f At(E.X, E.Y), Box = At;
		const FElement* S = E.Holder;
		for (; S && !S->Style->Scrolls(); S = S->Holder) { if (S == Around) Box = At; At += FVector2f(S->X, S->Y); }
		if (!S) return FVector2f::ZeroVector;
		if (Around->Style->Scrolls()) Box = At;
		FVector2f Out = FVector2f::ZeroVector;
		const FLen* const I = E.Style->Inset;
		// At is where it stands in what scrolls, Box is where it stands in the box that it may not leave.
		if (I[0].IsSet()) Out.Y = FMath::Clamp(S->ScrollY + S->Border[0] + I[0].Get(S->ViewHeight()) - At.Y, 0.f, FMath::Max(0.f, (Around == S ? S->SpanH + S->Border[0] : Around->H - Around->Border[2] - Around->Padding[2]) - Box.Y - E.H));
		else if (I[2].IsSet()) Out.Y = -FMath::Clamp(At.Y + E.H - (S->ScrollY + S->Border[0] + S->ViewHeight() - I[2].Get(S->ViewHeight())), 0.f, FMath::Max(0.f, Box.Y));
		if (I[3].IsSet()) Out.X = FMath::Clamp(S->ScrollX + S->Border[3] + I[3].Get(S->ViewWidth()) - At.X, 0.f, FMath::Max(0.f, (Around == S ? S->SpanW + S->Border[3] : Around->W) - Box.X - E.W));
		return Out;
	}

	FSlateRenderTransform ForeignPlace(const FElement& E); // ESGPaint.cpp

	FSlateRenderTransform FPage::ToScreen(const FElement& E)
	{
		if (E.bRoot || !E.Holder) return FSlateRenderTransform();
		static const FStr* const Foreign = FStr::Intern(TEXT("foreignObject"));
		if (E.Tag == Foreign) return ForeignPlace(E).Concatenate(ToScreen(*E.Holder));
		const FElement& H = *E.Holder;
		FVector2f At(E.X, E.Y);
		if (H.Style && H.Style->Clips()) At -= FVector2f(H.ScrollX, H.ScrollY);
		At += StickyShift(E);
		return MovesOf(E).Concatenate(FSlateRenderTransform(At)).Concatenate(ToScreen(H));
	}

	static FBox2f Turned(const FSlateRenderTransform& T, float W, float H)
	{
		FBox2f B(ForceInit);
		for (const FVector2f P : {FVector2f(0, 0), FVector2f(W, 0), FVector2f(0, H), FVector2f(W, H)}) B += T.TransformPoint(P);
		return B;
	}

	FBox2f DrawnBox(FPage& Page, const FElement& E); // ESGPaint.cpp

	FBox2f FPage::RectOf(const FElement& E)
	{
		if (!E.Style || E.Style->Display == EDisplay::None || E.Style->Display == EDisplay::Contents) return FBox2f(FVector2f::ZeroVector, FVector2f::ZeroVector);
		for (const FElement* U = E.Parent; U; U = U->Parent) if (!U->Style || U->Style->Display == EDisplay::None) return FBox2f(FVector2f::ZeroVector, FVector2f::ZeroVector);
		static const FStr* const Svg = FStr::Intern(TEXT("svg"));
		if (E.bSvg && E.Tag != Svg) return DrawnBox(*this, E);
		return Turned(ToScreen(E), E.W, E.H);
	}

	FBox2f FPage::SeenOf(const FElement& E)
	{
		FBox2f R = RectOf(E);
		const FElement* From = &E;
		static const FStr* const Svg = FStr::Intern(TEXT("svg"));
		while (From->bSvg && From->Tag != Svg && From->Parent) From = From->Parent;
		for (const FElement* H = From->Holder; H; H = H->Holder)
			if (H->Style && H->Style->Clips())
			{
				const FBox2f C = RectOf(*H);
				R.Min = FVector2f::Max(R.Min, C.Min);
				R.Max = FVector2f::Min(R.Max, C.Max);
			}
		R.Max = FVector2f::Max(R.Min, R.Max);
		return R;
	}

	FVector2f FPage::ScrollRoom(const FElement& E)
	{
		// Both ends of what is inside and of the frame stand on whole pixels.
		const FVector2f At = RectOf(E).Min + FVector2f(E.Border[3], E.Border[0]);
		const auto Room = [](float From, float Span, float View) { return FMath::Max(0.f, FMath::RoundToFloat(From + Span) - FMath::RoundToFloat(From + View)); };
		return FVector2f(Room(At.X, E.SpanW, E.ViewWidth()), Room(At.Y, E.SpanH, E.ViewHeight()));
	}

	void FPage::ScrollBy(FElement& E, float X, float Y)
	{
		if (E.Style && E.Style->OverflowX == EOverflow::Cut) return;
		const FVector2f Room = ScrollRoom(E);
		const float Nx = FMath::Clamp(FMath::RoundToFloat(E.ScrollX + X), 0.f, Room.X), Ny = FMath::Clamp(FMath::RoundToFloat(E.ScrollY + Y), 0.f, Room.Y);
		if (Nx == E.ScrollX && Ny == E.ScrollY) return;
		E.ScrollX = Nx;
		E.ScrollY = Ny;
		for (FStay& S : Stays) if (S.In->Contains(&E)) S.Box = nullptr;
		Follow(E);
		bDirty = true;
		Fire(E, TEXT("scroll"), false);
	}

	FElement* FPage::BarAt(FVector2f At, bool& bDown)
	{
		FElement* const E = ElementAt(At);
		if (!E || !E->Style || !E->Style->Scrolls()) return nullptr;
		const FVector2f P = ToScreen(*E).Inverse().TransformPoint(At);
		bDown = E->BarX > 0 && P.X >= E->W - E->Border[1] - E->BarX;
		return bDown || E->BarY > 0 && P.Y >= E->H - E->Border[2] - E->BarY ? E : nullptr;
	}

	void FPage::Reveal(FElement& E, TFunctionRef<FBox2f()> Part, EShow How)
	{
		for (FElement* S = E.Holder; S; S = S->Holder)
		{
			if (!S->Style || !S->Style->Clips()) continue;
			const FBox2f R = Part(), V = RectOf(*S);
			const float Zoom = S->W > 0 ? (V.Max.X - V.Min.X) / S->W : 1;
			const auto Way = [&](float Low, float High, float From, float To)
			{
				if (How == EShow::Middle) return ((Low + High) - (From + To)) / 2;
				if (Low >= From && High <= To || Low <= From && High >= To) return 0.f;
				if (How == EShow::Focus && (High <= From || Low >= To)) return ((Low + High) - (From + To)) / 2;
				return (Low < From) == (High - Low < To - From) ? Low - From : High - To;
			};
			const FVector2f In0 = V.Min + FVector2f(S->Border[3], S->Border[0]) * Zoom, In1 = In0 + FVector2f(S->ViewWidth(), S->ViewHeight()) * Zoom;
			const float X = How == EShow::Middle && R.Min.X >= In0.X && R.Max.X <= In1.X ? 0 : FMath::Abs(Way(R.Min.X, R.Max.X, In0.X, In1.X)) < .5f ? 0 : (R.Min.X < In0.X ? R.Min.X - In0.X : R.Max.X > In1.X ? FMath::Min(R.Min.X - In0.X, R.Max.X - In1.X) : 0);
			const float Y = Way(R.Min.Y, R.Max.Y, In0.Y, In1.Y);
			ScrollBy(*S, X / Zoom, Y / Zoom);
		}
	}

	// ---- what the user does ----
	static FEvent* PointerEvent(const TCHAR* Type, FVector2f At, FHeld Held)
	{
		FEvent* const E = new FEvent(Type);
		E->X = At.X;
		E->Y = At.Y;
		E->bShift = Held.bShift;
		E->bCtrl = Held.bCtrl;
		E->bAlt = Held.bAlt;
		return E;
	}

	void FPage::Hover(FElement* E)
	{
		if (Hovered == E) { if (E) Cursor = CursorOf(*E); return; }
		const TRef<FElement> Old = Hovered, New(E);
		Hovered = E;
		TArray<TRef<FElement>> Left, Entered;
		for (FElement* U = Old; U; U = U->Parent) if (!E || !U->Contains(E)) { Left.Add(U); if (U->bHover) { U->bHover = false; if (Sheet.ReactsToHover(*U)) { U->bAllBelow = true; if (FElement* N = U->Beside(1)) N->bRestyle = true; U->Restyle(); } } }
		for (FElement* U = E; U; U = U->Parent) if (!U->bHover) { Entered.Add(U); U->bHover = true; if (Sheet.ReactsToHover(*U)) { U->bAllBelow = true; if (FElement* N = U->Beside(1)) N->bRestyle = true; U->Restyle(); } }
		Cursor = E ? CursorOf(*E) : ECursor::Default;
		const auto Tell = [&](FElement* To, const TCHAR* Type, bool bBubbles, FElement* Other) { const TRef<FEvent> Ev(PointerEvent(Type, Pointer, FHeld())); Ev->bBubbles = bBubbles; Ev->Related = Other; Dispatch(*Ev, *To); };
		if (Old) { Tell(Old, TEXT("pointerout"), true, E); for (const TRef<FElement>& U : Left) Tell(U, TEXT("pointerleave"), false, E); }
		if (E) { Tell(E, TEXT("pointerover"), true, Old); for (int32 I = Entered.Num() - 1; I >= 0; --I) Tell(Entered[I], TEXT("pointerenter"), false, Old); }
	}

	ECursor FPage::CursorOf(const FElement& E)
	{
		if (!E.Style || E.Style->Cursor == ECursor::Auto) return ECursor::Default;
		return E.Style->Cursor;
	}

	void FPage::PointerMove(FVector2f At, FHeld Held)
	{
		const bool bStill = Pointer == At;
		Pointer = At;
		Update();
		FElement* const E = ElementAt(At);
		Hover(E);
		if (bStill) return;
		const TRef<FEvent> Ev(PointerEvent(TEXT("pointermove"), At, Held));
		Ev->Buttons = Buttons;
		Dispatch(*Ev, E ? *(FTarget*)E : *Document);
	}

	void FPage::PointerLeave()
	{
		if (Buttons) return;
		Pointer = FVector2f(-1, -1);
		Hover(nullptr);
	}

	void FPage::SetActive(FElement* E, bool bOn)
	{
		for (; E; E = E->Parent) if (E->bActive != bOn) { E->bActive = bOn; if (Sheet.ReactsToHover(*E)) { E->bAllBelow = true; E->Restyle(); } }
	}

	static FElement* FocusableOf(FElement* E)
	{
		static const FStr* const TabIndex = FStr::Intern(TEXT("tabindex"));
		static const FStr* const Button = FStr::Intern(TEXT("button"));
		for (; E; E = E->Parent) if (!E->bDisabled && (E->IsField() || E->Tag == Button || E->Attr(TabIndex))) return E;
		return nullptr;
	}

	void FPage::PointerDown(int32 Button, FHeld Held, int32 Count)
	{
		Update();
		FElement* const E = ElementAt(Pointer);
		if (!E) return;
		const TRef<FElement> Hold(E);
		bKeyboard = false;
		Buttons |= Button == 0 ? 1 : Button == 2 ? 2 : 4;
		Pressed[Button] = E;
		if (Button == 0) SetActive(E, true);
		const TRef<FEvent> Ev(PointerEvent(TEXT("pointerdown"), Pointer, Held));
		Ev->Button = Button;
		Ev->Buttons = Buttons;
		Ev->Detail = Count;
		const bool bGoOn = Dispatch(*Ev, *E);
		if (E->IsConnected()) { Went = Struck = E; bPast = false; }
		if (bGoOn && E->IsConnected())
		{
			FElement* const F = FocusableOf(E);
			if (F != Active) Focus(F, F && F->IsField());
		}
	}

	void FPage::PointerUp(int32 Button, FHeld Held)
	{
		Update();
		Buttons &= ~(Button == 0 ? 1 : Button == 2 ? 2 : 4);
		FElement* const E = ElementAt(Pointer);
		const TRef<FElement> Down = Pressed[Button], Hold(E);
		Pressed[Button].Reset();
		if (Button == 0 && Down) SetActive(Down, false);
		const TRef<FEvent> Ev(PointerEvent(TEXT("pointerup"), Pointer, Held));
		Ev->Button = Button;
		Ev->Buttons = Buttons;
		Dispatch(*Ev, E ? *(FTarget*)E : *Document);
		// A click belongs to what holds both ends of it.
		FElement* Both = Down && Down->IsConnected() ? Down.Get() : nullptr;
		while (Both && !(E && Both->Contains(E))) Both = Both->Parent;
		if (!Both) return;
		if (Button == 0)
		{
			const int32 Count = Now - Clicked < .5 ? 2 : 1;
			Clicked = Count == 2 ? 0 : Now;
			Click(*Both, Held, Count);
			if (Count == 2 && Both->IsConnected()) { const TRef<FEvent> Twice(PointerEvent(TEXT("dblclick"), Pointer, Held)); Dispatch(*Twice, *Both); }
		}
		else if (Button == 2) { const TRef<FEvent> Menu(PointerEvent(TEXT("contextmenu"), Pointer, Held)); Menu->Button = 2; Dispatch(*Menu, *Both); }
	}

	void FPage::PointerCancel()
	{
		if (!Buttons) return;
		Buttons = 0;
		for (TRef<FElement>& P : Pressed) { if (P) SetActive(P, false); P.Reset(); }
		const TRef<FEvent> Ev(PointerEvent(TEXT("pointercancel"), Pointer, FHeld()));
		Dispatch(*Ev, *Window);
	}

	void FPage::Click(FElement& E, FHeld Held, int32 Count)
	{
		static const FStr* const Label = FStr::Intern(TEXT("label"));
		static const FStr* const Type = FStr::Intern(TEXT("type"));
		static const FStr* const Button = FStr::Intern(TEXT("button"));
		for (const FElement* U = &E; U; U = U->Parent) if (U->Tag == Button) { if (U->bDisabled) return; break; }
		const TRef<FElement> Hold(&E);
		const auto IsBox = [&](const FElement& X) { const FStr* const T = X.Attr(Type); return X.IsField() && T && SameText(T->View(), TEXT("checkbox")); };
		const bool bBox = IsBox(E) && !E.bDisabled, bWas = E.bChecked;
		if (bBox) { E.bChecked = !E.bChecked; bDirty = true; }
		const TRef<FEvent> Ev(PointerEvent(TEXT("click"), Pointer, Held));
		Ev->Detail = Count;
		const bool bGoOn = Dispatch(*Ev, E);
		if (bBox)
		{
			if (!bGoOn) { E.bChecked = bWas; return; }
			Fire(E, TEXT("input"));
			Fire(E, TEXT("change"));
			return;
		}
		// A click on a label counts for the field in it.
		if (!bGoOn || E.IsField()) return;
		for (FElement* U = &E; U; U = U->Parent)
		{
			if (U->Tag != Label) continue;
			TFunction<FElement*(FElement&)> Find = [&](FElement& In) -> FElement* { for (FNode* N = In.First; N; N = N->Next) if (FElement* C = N->Element()) { if (C->IsField()) return C; if (FElement* D = Find(*C)) return D; } return nullptr; };
			if (FElement* F = Find(*U)) { if (IsBox(*F)) Click(*F, Held); else Focus(F, true); }
			return;
		}
	}

	bool FPage::Wheel(float Delta, FHeld Held)
	{
		Update();
		FElement* const E = ElementAt(Pointer);
		if (!E) return false;
		const TRef<FEvent> Ev(PointerEvent(TEXT("wheel"), Pointer, Held));
		(Held.bShift ? Ev->DeltaX : Ev->DeltaY) = -Delta * 100;
		if (!Dispatch(*Ev, *E)) return true;
		for (FElement* S = E; S; S = S->bSvg && S->Parent ? S->Parent : S->Holder)
		{
			if (!S->Style || S->bSvg) continue;
			const bool bX = Held.bShift;
			if ((bX ? S->Style->OverflowX : S->Style->OverflowY) != EOverflow::Auto) continue;
			const float Room = bX ? ScrollRoom(*S).X : ScrollRoom(*S).Y, At = bX ? S->ScrollX : S->ScrollY;
			if (Room <= .5f || (Delta > 0 ? At <= 0 : At >= Room)) continue;
			ScrollBy(*S, bX ? -Delta * 100 : 0, bX ? 0 : -Delta * 100);
			Update();
			Hover(ElementAt(Pointer));
			return true;
		}
		return false;
	}

	void FPage::Focus(FElement* E, bool bSeen)
	{
		if (E && (E->bDisabled || FocusableOf(E) != E)) return;
		bSeen |= bKeyboard;
		if (Active == E) return;
		const TRef<FElement> Old = Active, New(E);
		if (Old)
		{
			Active.Reset();
			Old->bFocus = Old->bFocusSeen = false;
			if (Old->IsField()) { Old->Left = FIntPoint(Caret.From, Caret.To); if (!Old->Runs.Num()) Old->ScrollX = 0; } // it shows its beginning again
			for (FElement* U = Old; U; U = U->Parent) { U->bFocusIn = false; U->Restyle(); }
			// A field whose text the user changed says so when it is left.
			if (Old->bTyped) { Old->bTyped = false; Fire(*Old, TEXT("change")); }
			const TRef<FEvent> Ev(new FEvent(TEXT("blur")));
			Ev->bBubbles = false;
			Ev->Related = E;
			Dispatch(*Ev, *Old);
			Fire(*Old, TEXT("focusout"));
		}
		if (Active || !E || !E->IsConnected()) { bDirty = true; return; } // the script moved it on
		Active = E;
		Caret = FCaret();
		Caret.Since = Now;
		Went = E;
		bPast = false;
		E->bFocus = true;
		E->bFocusSeen = bSeen;
		for (FElement* U = E; U; U = U->Parent) { U->bFocusIn = true; U->Restyle(); }
		const TRef<FEvent> Ev(new FEvent(TEXT("focus")));
		Ev->bBubbles = false;
		Ev->Related = Old.Get();
		Dispatch(*Ev, *E);
		Fire(*E, TEXT("focusin"));
		bDirty = true;
	}

	/** Everything that the Tab key can reach, in order. Before and Past say how many of them come before and up to the end of From. */
	static void Fields(FElement& E, TArray<FElement*>& Out, const FElement* From, int32& Before, int32& Past)
	{
		if (&E == From) Before = Past = Out.Num();
		static const FStr* const TabIndex = FStr::Intern(TEXT("tabindex"));
		static const FStr* const Button = FStr::Intern(TEXT("button"));
		if (!E.Shows()) return;
		const FStr* const Tab = E.Attr(TabIndex);
		if (!E.bDisabled && !E.Style->bHidden && (Tab ? !SameText(Tab->View(), TEXT("-1")) : E.IsField() || E.Tag == Button)) Out.Add(&E);
		for (FNode* N = E.First; N; N = N->Next) if (FElement* C = N->Element()) Fields(*C, Out, From, Before, Past);
		if (&E == From) Past = Out.Num();
	}

	bool FPage::KeyDown(const FString& Key, FHeld Held, bool bRepeat)
	{
		bKeyboard = true;
		FTarget& To = Active ? *(FTarget*)Active : *Body;
		const TRef<FTarget> Hold(&To);
		const TRef<FEvent> Ev(PointerEvent(TEXT("keydown"), FVector2f::ZeroVector, Held));
		Ev->Key = Key;
		Ev->bRepeat = bRepeat;
		if (!Dispatch(*Ev, To)) return true;
		if (Key == TEXT("Tab"))
		{
			TArray<FElement*> List;
			Update();
			int32 Before = 0, Past = 0;
			Fields(*Html, List, Went, Before, Past);
			if (!List.Num()) return true;
			int32 At = Active ? List.Find(Active) : INDEX_NONE;
			if (At >= 0) At += Held.bShift ? -1 : 1;
			else if (bPast) At = Held.bShift ? Past - 1 : Past;
			else At = Held.bShift ? Before - 1 : List.IsValidIndex(Before) && List[Before] == Went ? Before + 1 : Before;
			FElement* const Next = List[(At + List.Num()) % List.Num()];
			Focus(Next, true);
			if (Active == Next) { ScrollIntoView(*Next, EShow::Focus); bSelectAll = Next->IsField(); }
			return true;
		}
		// Submitting a popover can restore focus to its opener. The same keystroke
		// must not click that button again and leave a new popover blocking updates.
		if ((Key == TEXT("Enter") || Key == TEXT(" ")) && Active.Get() != &To) return true;
		if (Active && !Active->IsField() && !Held.bCtrl && !Held.bAlt && (Key == TEXT("Enter") || Key == TEXT(" "))) { if (!bRepeat) Click(*Active, Held); return true; }
		static const FStr* const Type_ = FStr::Intern(TEXT("type"));
		if (Active && Active->IsField() && Held.bCtrl && !Held.bAlt && (Key.Equals(TEXT("z"), ESearchCase::IgnoreCase) || Key.Equals(TEXT("y"), ESearchCase::IgnoreCase)))
		{
			Untype(*Active, Held.bShift || Key.Equals(TEXT("y"), ESearchCase::IgnoreCase));
			return true;
		}
		if (!(Active && Active->IsField()) && !Held.bAlt && ScrollByKey(Key)) return true;
		if (Active && Key == TEXT(" ") && Active->IsField() && Active->Attr(Type_)) { Click(*Active, Held); return true; }
		return false;
	}

	bool FPage::ScrollByKey(const FString& Key)
	{
		const bool bAcross = Key == TEXT("ArrowLeft") || Key == TEXT("ArrowRight");
		Update();
		for (FElement* S = Active ? Active.Get() : Struck.Get(); S; S = S->bSvg && S->Parent ? S->Parent : S->Holder)
		{
			if (!S->Style || S->bSvg || (bAcross ? S->Style->OverflowX : S->Style->OverflowY) != EOverflow::Auto) continue;
			const float Room = bAcross ? ScrollRoom(*S).X : ScrollRoom(*S).Y, At = bAcross ? S->ScrollX : S->ScrollY, Page_ = FMath::Max(40.f, S->ViewHeight() * .875f);
			const float Way = Key == TEXT("ArrowDown") || Key == TEXT("ArrowRight") ? 40 : Key == TEXT("ArrowUp") || Key == TEXT("ArrowLeft") ? -40 : Key == TEXT("PageDown") ? Page_ : Key == TEXT("PageUp") ? -Page_ : Key == TEXT("End") ? Room : Key == TEXT("Home") ? -Room : 0;
			if (Way == 0) return false;
			if (Way < 0 ? At <= 0 : At >= Room) continue;
			ScrollBy(*S, bAcross ? Way : 0, bAcross ? 0 : Way);
			return true;
		}
		return false;
	}

	void FPage::KeyUp(const FString& Key, FHeld Held)
	{
		const TRef<FEvent> Ev(PointerEvent(TEXT("keyup"), FVector2f::ZeroVector, Held));
		Ev->Key = Key;
		Dispatch(*Ev, Active ? *(FTarget*)Active : *Body);
	}

	void FPage::Type(FElement& Field, const FString& Text)
	{
		if (Field.Value.Equals(Text, ESearchCase::CaseSensitive)) return;
		const TRef<FElement> Hold(&Field);
		if (!Field.Written) Field.Written = MakeShared<FWritten>();
		// What is typed without a pause is taken back at once.
		FWritten& W = *Field.Written;
		const bool bShorter = Text.Len() < Field.Value.Len();
		if (!W.Past.Num() || W.Later.Num() || Now - W.At > 1.5 || W.bShorter != bShorter && !W.bShorter) W.Past.Add(Field.Value);
		W.At = Now;
		W.bShorter = bShorter;
		W.Later.Reset();
		Write(Field, Text);
	}

	void FPage::Write(FElement& Field, const FString& Text)
	{
		Field.Value = Text;
		Field.bTyped = true;
		if (Field.Style && (Field.Style->bFieldSizing || Field.Attr(FStr::Intern(TEXT("rows"))))) Field.MarkLayout();
		bDirty = true;
		Fire(Field, TEXT("input"));
	}

	bool FPage::Untype(FElement& Field, bool bAgain)
	{
		if (!Field.Written) return false;
		const TSharedPtr<FWritten> W = Field.Written;
		TArray<FString>& From = bAgain ? W->Later : W->Past;
		if (!From.Num()) return false;
		const TRef<FElement> Hold(&Field);
		(bAgain ? W->Past : W->Later).Add(Field.Value);
		W->At = 0;
		Write(Field, From.Pop());
		return true;
	}

	void FPage::Leave()
	{
		PointerCancel();
		Focus(nullptr, false);
	}

	bool FPage::AskToClose()
	{
		return Fire(*Window, TEXT("beforeunload"), false);
	}

	void FPage::DropFile(const FString& Path, FVector2f At)
	{
		if (Outside.Profile) return;
		Pointer = At;
		Update();
		FElement* const E = ElementAt(At);
		const TRef<FEvent> Ev(PointerEvent(TEXT("drop"), At, FHeld()));
		Ev->Data = DroppedFile(Path);
		Dispatch(*Ev, E ? *(FTarget*)E : *Document);
	}
}
