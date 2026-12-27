// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGNode.h"

#include "../Script/ESGScript.h"
#include "ESGDocument.h"

namespace ESG::Page
{
	namespace
	{
		FStr* Keep(const TCHAR* Text)
		{
			FStr* const Atom = FStr::Intern(Text);
			Atom->AddRef();
			return Atom;
		}
		struct FAttrNames
		{
			FStr *Class = Keep(TEXT("class")), *Id = Keep(TEXT("id")), *Style = Keep(TEXT("style")), *Disabled = Keep(TEXT("disabled")), *Type = Keep(TEXT("type")), *Input = Keep(TEXT("input")), *Area = Keep(TEXT("textarea")),
				*Button = Keep(TEXT("button")), *Svg = Keep(TEXT("svg"));
		};
		const FAttrNames& Names()
		{
			static const FAttrNames N;
			return N;
		}
		FPage& Page() { return *FPage::Get(); }

		/** fooBar as foo-bar, for data attributes and styles. */
		FString Dashed(FStringView Name)
		{
			FString Out;
			for (const TCHAR C : Name) { if (FChar::IsUpper(C)) { Out.AppendChar('-'); Out.AppendChar(FChar::ToLower(C)); } else Out.AppendChar(C); }
			return Out;
		}
	}

	void InitNames()
	{
		static bool bDone = false;
		if (bDone) return;
		bDone = true;
		#define X(Name) Keep(TEXT(#Name))->Host = (uint16)EName::Name;
		ESG_NAMES(X)
		#undef X
	}

	// ---- events ----
	void FTarget::Listen(const FCall& C, bool bAdd)
	{
		const TRef<FStr> Type(ToText(C[0]).Str()->ToAtom());
		const bool bCapture = C[2].Type == EType::Bool ? C[2].Bool : C[2].Obj() && Truthy(ESG::Page::Get(C[2], FStr::Intern(TEXT("capture"))));
		if (bAdd) { FListener L; L.Type = Type; L.Call = C[1]; L.bCapture = bCapture; Listeners.Add(L); return; }
		for (int32 At = 0; At < Listeners.Num(); ++At)
			if (Listeners[At].Type == Type && Listeners[At].bCapture == bCapture && Same(Listeners[At].Call, C[1]))
			{
				if (Hearing) Listeners[At].bGone = true; else Listeners.RemoveAt(At);
				return;
			}
	}

	void FEvent::Visit(void (*Call)(FBox*, void*), void* D) const
	{
		if (Target) Call(Target, D);
		if (Current) Call(Current, D);
		if (Related) Call(Related, D);
		Each(Data, Call, D);
	}

	FVal FEvent::Get(FStr* K)
	{
		switch (NameOf(K))
		{
		case EName::type: return FVal(Type.Get());
		case EName::target: return FVal(Target.Get());
		case EName::currentTarget: return FVal(Current.Get());
		case EName::relatedTarget: return FVal(Related.Get());
		case EName::clientX: case EName::x: return FVal((double)X);
		case EName::clientY: case EName::y: return FVal((double)Y);
		case EName::deltaX: return FVal((double)DeltaX);
		case EName::deltaY: return FVal((double)DeltaY);
		case EName::deltaMode: return FVal(0.);
		case EName::button: return FVal(Button);
		case EName::buttons: return FVal(Buttons);
		case EName::detail: return FVal(Detail);
		case EName::shiftKey: return FVal(bShift);
		case EName::ctrlKey: return FVal(bCtrl);
		case EName::altKey: return FVal(bAlt);
		case EName::metaKey: return FVal(bMeta);
		case EName::key: return Text(Key);
		case EName::repeat: return FVal(bRepeat);
		case EName::pointerId: return FVal(1.);
		case EName::pointerType: return Text(TEXT("mouse"));
		case EName::defaultPrevented: return FVal(bPrevented);
		case EName::dataTransfer: return Data;
		default: return FVal();
		}
	}

	bool FEvent::Can(FStr* M) const
	{
		const EName N = NameOf(M);
		return N == EName::preventDefault || N == EName::stopPropagation || N == EName::stopImmediatePropagation;
	}

	FVal FEvent::Send(FStr* M, const FCall& C)
	{
		const EName N = NameOf(M);
		if (N == EName::preventDefault) bPrevented = true;
		else { bStopped = true; if (N == EName::stopImmediatePropagation) bStoppedNow = true; }
		return FVal();
	}

	// ---- the tree ----
	bool FNode::IsConnected() const
	{
		const FNode* N = this;
		while (N->Parent) N = N->Parent;
		return !N->bText && ((const FElement*)N)->bRoot;
	}

	void FElement::Tie(FElement& Frame)
	{
		if (bLoose && Holder == &Frame) return;
		Untie();
		Holder = &Frame;
		bLoose = true;
		Frame.Loose.Add(this);
	}

	void FElement::Untie()
	{
		if (bLoose && Holder) Holder->Loose.Remove(this);
		bLoose = false;
		Holder = nullptr;
	}

	/** What leaves the page forgets where it stood. */
	static void UntieAll(FElement& E)
	{
		E.Untie();
		E.bKids = true;
		E.bLast = false;
		E.Memo.Reset();
		for (FNode* N = E.First; N; N = N->Next) if (FElement* C = N->Element()) UntieAll(*C); else N->TextNode()->bLaid = false;
		if (E.Before) UntieAll(*E.Before);
		if (E.After) UntieAll(*E.After);
	}

	void FNode::Detach()
	{
		if (!Parent) return;
		FElement* const P = Parent;
		if (FElement* E = Element())
		{
			if (FPage* Of = FPage::Get()) Of->Forget(*E);
			UntieAll(*E);
		}
		else
		{
			if (FPage* Of = FPage::Get()) Of->Forget(*TextNode());
			TextNode()->bLaid = false;
		}
		for (FElement* U = P; U && U->bSvg; U = U->Parent) U->DrawnHash = 0;
		(Prev ? Prev->Next : P->First) = Next;
		(Next ? Next->Prev : P->Last) = Prev;
		// :last-child and :first-child of what is left can be true now.
		if (FPage::Get()) { for (FNode* N = P->First; N; N = N->Next) if (FElement* C = N->Element()) { C->bRestyle = true; break; } for (FNode* N = P->Last; N; N = N->Prev) if (FElement* C = N->Element()) { C->bRestyle = true; break; } P->bBelow = true; P->Restyle(); P->MarkKids(); }
		Prev = Next = nullptr;
		Parent = nullptr;
		Release();
	}

	FElement::~FElement()
	{
		Untie();
		for (FElement* L : Loose) { L->bLoose = false; L->Holder = nullptr; }
		for (FNode* N = First; N;)
		{
			FNode* const After_ = N->Next;
			N->Parent = nullptr;
			N->Prev = N->Next = nullptr;
			N->Release();
			N = After_;
		}
		for (FElement* P : {Before.Get(), After.Get()}) if (P) P->Parent = nullptr;
	}

	void FElement::Insert(FNode* Node, FNode* BeforeNode)
	{
		Node->AddRef();
		Node->Detach();
		Node->Parent = this;
		Node->Next = BeforeNode;
		Node->Prev = BeforeNode ? BeforeNode->Prev : Last;
		(Node->Prev ? Node->Prev->Next : First) = Node;
		(BeforeNode ? BeforeNode->Prev : Last) = Node;
		if (FElement* E = Node->Element())
		{
			E->bRestyle = E->bBelow = E->bAllBelow = true;
			for (const int32 Way : {-1, 1}) if (FElement* B = E->Beside(Way)) B->bRestyle = true;
		}
		for (FElement* U = this; U && U->bSvg; U = U->Parent) U->DrawnHash = 0;
		if (FPage::Get()) { bBelow = true; Restyle(); MarkKids(); }
	}

	void FElement::Clear()
	{
		while (First) First->Detach();
	}

	FElement* FElement::Beside(int32 Way) const
	{
		for (FNode* N = Way < 0 ? Prev : Next; N; N = Way < 0 ? N->Prev : N->Next) if (FElement* E = N->Element()) return E;
		return nullptr;
	}

	bool FElement::Contains(const FNode* Node) const
	{
		for (; Node; Node = Node->Parent) if (Node == this) return true;
		return false;
	}

	FString FElement::TextInside() const
	{
		FString Out;
		for (const FNode* N = First; N; N = N->Next) Out += N->bText ? ((const FTextNode*)N)->Data : ((const FElement*)N)->TextInside();
		return Out;
	}

	void FElement::Visit(void (*Call)(FBox*, void*), void* D) const
	{
		FTarget::Visit(Call, D);
		for (FNode* N = First; N; N = N->Next) Call(N, D);
		if (Extra) Call(Extra, D);
		if (Before) Call(Before, D);
		if (After) Call(After, D);
	}

	void FElement::Drop()
	{
		FTarget::Drop();
		Extra.Reset();
		while (First)
		{
			FNode* const N = First;
			First = N->Next;
			if (First) First->Prev = nullptr; else Last = nullptr;
			N->Parent = nullptr;
			N->Next = N->Prev = nullptr;
			N->Release();
		}
		Before.Reset();
		After.Reset();
	}

	// ---- attributes and styles ----
	bool FElement::IsField() const
	{
		return Tag == Names().Input || Tag == Names().Area;
	}

	void FElement::Restyle()
	{
		bRestyle = true;
		for (FElement* U = Parent; U && !U->bBelow; U = U->Parent) U->bBelow = true;
		if (FPage* P = FPage::Get()) P->StylesChanged();
	}

	void FElement::MarkLayout()
	{
		for (FElement* E = this; E; E = E->Parent)
		{
			E->bLast = false;
			E->Memo.Reset();
			E->Least = E->Most = E->InLeast = E->InMost = -1;
			for (FRun& R : E->Runs) { R.LaidW = -1; R.Least = -1; }
		}
		if (FPage* P = FPage::Get()) P->PlacesChanged();
	}

	void FElement::MarkKids()
	{
		bKids = true;
		if (Style && (Style->Display == EDisplay::Inline || Style->Display == EDisplay::Contents)) MarkFlow();
		MarkLayout();
	}

	void FElement::MarkFlow()
	{
		for (FElement* U = Parent; U; U = U->Parent)
		{
			U->bKids = true;
			if (!U->Style || U->Style->Display != EDisplay::Inline && U->Style->Display != EDisplay::Contents) break;
		}
		MarkLayout();
	}

	void FElement::Replace(TArray<TRef<FStr>>&& NewClasses)
	{
		Classes = MoveTemp(NewClasses);
		bAllBelow = true;
		// Rules can look at the elements before, and with :has() at those inside.
		if (FElement* N = Beside(1)) N->bRestyle = true;
		Restyle();
	}

	void FElement::SetAttr(FStr* Name, FStr* NewValue)
	{
		const FAttrNames& N = Names();
		const TRef<FStr> HoldName(Name), HoldValue(NewValue);
		const int32 At = Attrs.IndexOfByPredicate([Name](const auto& A) { return A.Key.Get() == Name; });
		if (NewValue) { if (At >= 0) { if (Attrs[At].Value->Equals(*NewValue)) return; Attrs[At].Value = NewValue; } else Attrs.Emplace(Name, NewValue); }
		else { if (At < 0) return; Attrs.RemoveAt(At); }
		bOwn = false;
		if (Name == N.Class)
		{
			TArray<TRef<FStr>> New;
			if (NewValue)
			{
				const FStringView V = NewValue->View();
				for (int32 From = 0; From < V.Len();)
				{
					while (From < V.Len() && FChar::IsWhitespace(V[From])) ++From;
					int32 To = From;
					while (To < V.Len() && !FChar::IsWhitespace(V[To])) ++To;
					if (To > From) New.Add(FStr::Intern(V.Mid(From, To - From)));
					From = To;
				}
			}
			Replace(MoveTemp(New));
			return;
		}
		if (Name == N.Id) Id = NewValue ? NewValue->ToAtom() : nullptr;
		else if (Name == N.Style) { Inline.Reset(); if (NewValue) FSheet::ParseDecls(NewValue->View(), Inline); }
		else if (Name == N.Disabled) bDisabled = NewValue != nullptr;
		if (bSvg) { MarkLayout(); for (FElement* U = this; U && U->bSvg; U = U->Parent) U->DrawnHash = 0; }
		bAllBelow |= Name->Len > 4 && (FMemory::Memcmp(Name->Text, TEXT("data"), 4 * sizeof(TCHAR)) == 0 || FMemory::Memcmp(Name->Text, TEXT("aria"), 4 * sizeof(TCHAR)) == 0) || Name == N.Disabled;
		Restyle();
	}

	void FElement::SetInline(FStringView Name, const FString& Text)
	{
		const bool bCustom = Name.StartsWith(TEXT("--"));
		const TRef<FStr> Custom(bCustom ? FStr::Intern(Name) : nullptr);
		const EProp Prop = bCustom ? EProp::Custom : PropOf(Name);
		if (Prop == EProp::None) return;
		const int32 At = Inline.IndexOfByPredicate([&](const FDecl& D) { return D.Prop == Prop && D.Custom == Custom; });
		if (Text.IsEmpty()) { if (At < 0) return; Inline.RemoveAt(At); }
		else
		{
			if (At >= 0 && Inline[At].Value.Equals(Text, ESearchCase::CaseSensitive)) return;
			FDecl D;
			D.Prop = Prop;
			D.Custom = Custom;
			D.Value = Text;
			D.bVar = Text.Contains(TEXT("var("), ESearchCase::CaseSensitive);
			if (At >= 0) Inline.RemoveAt(At);
			Inline.Add(MoveTemp(D));
		}
		bOwn = false;
		bAllBelow |= bCustom;
		Restyle();
	}

	static bool IsDrawingAttribute(const FStr* Name)
	{
		static const TSet<const FStr*> Set = []
		{
			TSet<const FStr*> S;
			for (const TCHAR* N : {TEXT("fill"), TEXT("stroke"), TEXT("stroke-width"), TEXT("stroke-linecap"), TEXT("stroke-linejoin"), TEXT("stroke-dasharray"), TEXT("stroke-dashoffset"), TEXT("opacity"), TEXT("fill-opacity"), TEXT("stroke-opacity"),
				TEXT("text-anchor"), TEXT("font-size"), TEXT("font-weight"), TEXT("font-family"), TEXT("stop-color"), TEXT("stop-opacity"), TEXT("color"), TEXT("display"), TEXT("visibility"), TEXT("pointer-events"), TEXT("paint-order"), TEXT("letter-spacing")}) S.Add(Keep(N));
			return S;
		}();
		return Set.Contains(Name);
	}

	void FElement::DrawingAttributes(TArray<FDecl>& Out) const
	{
		static const FStr* const Image = Keep(TEXT("img"));
		if (!bSvg && Tag != Image) return;
		static const FStr* const Width_ = Keep(TEXT("width"));
		static const FStr* const Height_ = Keep(TEXT("height"));
		for (const auto& A : Attrs)
		{
			const bool bSize = (A.Key.Get() == Width_ || A.Key.Get() == Height_) && (Tag == Names().Svg || Tag == Image);
			if (!bSize && !IsDrawingAttribute(A.Key)) continue;
			FDecl D;
			D.Prop = PropOf(A.Key->View());
			D.Value = A.Value->View();
			D.bVar = D.Value.Contains(TEXT("var("), ESearchCase::CaseSensitive);
			if (D.Prop != EProp::None) Out.Add(MoveTemp(D));
		}
	}

	const FString& FElement::OwnStyle() const
	{
		if (bOwn) return Own;
		bOwn = true;
		Own.Reset();
		for (const FDecl& D : Inline)
		{
			if (D.Custom) Own += D.Custom->View(); else Own.AppendInt((int32)D.Prop);
			Own.AppendChar(':');
			Own += D.Value;
			Own.AppendChar(';');
		}
		TArray<FDecl> List;
		DrawingAttributes(List);
		if (List.Num())
		{
			for (const FDecl& D : List) { Own.AppendInt((int32)D.Prop); Own.AppendChar('='); Own += D.Value; Own.AppendChar(';'); }
		}
		return Own;
	}

	// ---- reading HTML ----
	void FElement::SetHtml(FStringView Html)
	{
		Clear();
		TArray<FElement*> Open = {this};
		const auto Decoded = [](FStringView S)
		{
			FString Out(S);
			if (Out.Contains(TEXT("&"))) Out = Out.Replace(TEXT("&lt;"), TEXT("<")).Replace(TEXT("&gt;"), TEXT(">")).Replace(TEXT("&quot;"), TEXT("\"")).Replace(TEXT("&nbsp;"), TEXT("\u00a0")).Replace(TEXT("&amp;"), TEXT("&"));
			return Out;
		};
		for (int32 At = 0; At < Html.Len();)
		{
			if (Html[At] != '<')
			{
				int32 End = At;
				while (End < Html.Len() && Html[End] != '<') ++End;
				Open.Last()->Insert(new FTextNode(Decoded(Html.Mid(At, End - At))), nullptr);
				At = End;
				continue;
			}
			if (At + 1 < Html.Len() && Html[At + 1] == '/')
			{
				while (At < Html.Len() && Html[At] != '>') ++At;
				++At;
				if (Open.Num() > 1) Open.Pop();
				continue;
			}
			int32 End = ++At;
			while (End < Html.Len() && !FChar::IsWhitespace(Html[End]) && Html[End] != '>' && Html[End] != '/') ++End;
			const FStringView Name = Html.Mid(At, End - At);
			FElement* const E = new FElement(FStr::Intern(Name), Open.Last()->bSvg || Name == TEXT("svg"));
			At = End;
			bool bClosed = false;
			while (At < Html.Len() && Html[At] != '>')
			{
				if (FChar::IsWhitespace(Html[At])) { ++At; continue; }
				if (Html[At] == '/') { bClosed = true; ++At; continue; }
				End = At;
				while (End < Html.Len() && Html[End] != '=' && Html[End] != '>' && Html[End] != '/' && !FChar::IsWhitespace(Html[End])) ++End;
				const FStringView Attr_ = Html.Mid(At, End - At);
				FString Value_;
				At = End;
				if (At < Html.Len() && Html[At] == '=')
				{
					++At;
					const TCHAR Quote = Html[At] == '"' || Html[At] == '\'' ? Html[At++] : 0;
					End = At;
					while (End < Html.Len() && (Quote ? Html[End] != Quote : !FChar::IsWhitespace(Html[End]) && Html[End] != '>')) ++End;
					Value_ = Decoded(Html.Mid(At, End - At));
					At = End + (Quote ? 1 : 0);
				}
				E->SetAttr(FStr::Intern(Attr_), FStr::Make(Value_));
			}
			++At;
			Open.Last()->Insert(E, nullptr);
			if (!bClosed && Name != TEXT("br")) Open.Add(E);
		}
	}

	// ---- text nodes in the script ----
	void FTextNode::SetData(FStringView InData)
	{
		if (SameText(Data, InData)) return;
		Data = InData;
		if (Parent)
		{
			// The run that holds it may belong to a box further up.
			Parent->MarkKids();
		}
	}

	static FVal NodeGet(FNode& N, EName Name)
	{
		switch (Name)
		{
		case EName::parentNode: case EName::parentElement: return FVal(N.Parent);
		case EName::nextSibling: return FVal(N.Next);
		case EName::previousSibling: return FVal(N.Prev);
		case EName::isConnected: return FVal(N.IsConnected());
		default: return FVal();
		}
	}

	FVal FTextNode::Get(FStr* K)
	{
		switch (NameOf(K))
		{
		case EName::nodeValue: case EName::textContent: return Text(Data);
		case EName::nodeType: return FVal(3.);
		default: return NodeGet(*this, NameOf(K));
		}
	}

	bool FTextNode::Set(FStr* K, const FVal& Value)
	{
		if (NameOf(K) == EName::nodeValue || NameOf(K) == EName::textContent) SetData(ToFString(Value));
		return true;
	}

	bool FTextNode::Can(FStr* M) const { return NameOf(M) == EName::remove; }
	FVal FTextNode::Send(FStr* M, const FCall& C) { const TRef<FTextNode> Hold(this); Detach(); return FVal(); }

	// ---- parts of an element that the script talks to ----
	namespace
	{
		struct FFacet final : FHost
		{
			enum EKind : uint8 { Data, Class, Styles };
			TRef<FElement> Of;
			const EKind Kind;

			FFacet(FElement* InOf, EKind InKind) : Of(InOf), Kind(InKind) {}
			virtual void Visit(void (*Call)(FBox*, void*), void* D) const override { Call(Of, D); }
			virtual FVal Get(FStr* K) override
			{
				if (Kind == Data)
				{
					FStr* const V = Of->Attr(FStr::Intern(TEXT("data-") + Dashed(K->View())));
					return V ? FVal(V) : FVal();
				}
				if (Kind == Styles)
				{
					const EProp P = PropOf(Dashed(K->View()));
					for (const FDecl& D : Of->Inline) if (D.Prop == P && P != EProp::Custom) return Text(D.Value);
					return Text(TEXT(""));
				}
				return FVal();
			}
			virtual bool Set(FStr* K, const FVal& V) override
			{
				if (Kind == Data) Of->SetAttr(FStr::Intern(TEXT("data-") + Dashed(K->View())), IsUndef(V) ? nullptr : ToText(V).Str());
				else if (Kind == Styles) Of->SetInline(Dashed(K->View()), IsNil(V) ? FString() : ToFString(V));
				return true;
			}
			virtual bool Can(FStr* M) const override
			{
				static const FStr* const Own[] = {Keep(TEXT("add")), Keep(TEXT("remove")), Keep(TEXT("toggle")), Keep(TEXT("contains")), Keep(TEXT("setProperty")), Keep(TEXT("removeProperty"))};
				for (int32 I = Kind == Class ? 0 : 4; I < (Kind == Class ? 4 : Kind == Styles ? 6 : 4); ++I) if (Own[I] == M) return true;
				return false;
			}
			virtual FVal Send(FStr* M, const FCall& C) override
			{
				const FStringView N = M->View();
				if (Kind == Styles) { Of->SetInline(ToFString(C[0]), N == TEXT("setProperty") && !IsNil(C[1]) ? ToFString(C[1]) : FString()); return FVal(); }
				if (N == TEXT("contains")) return FVal(Of->HasClass(ToText(C[0]).Str()->ToAtom()));
				TArray<TRef<FStr>> New = Of->Classes;
				bool bNow = false;
				for (int32 I = 0; I < (N == TEXT("toggle") ? 1 : C.Num); ++I)
				{
					const TRef<FStr> Name(ToText(C[I]).Str()->ToAtom());
					const bool bHas = New.ContainsByPredicate([&](const TRef<FStr>& X) { return X.Get() == Name.Get(); });
					bNow = N == TEXT("add") || N == TEXT("toggle") && (IsUndef(C[1]) ? !bHas : Truthy(C[1]));
					if (bNow && !bHas) New.Add(Name);
					else if (!bNow && bHas) New.RemoveAll([&](const TRef<FStr>& X) { return X.Get() == Name.Get(); });
				}
				if (New.Num() != Of->Classes.Num() || !New.IsEmpty() && FMemory::Memcmp(New.GetData(), Of->Classes.GetData(), New.Num() * sizeof(New[0])) != 0)
				{
					FString Text;
					for (const TRef<FStr>& X : New) Text += (Text.IsEmpty() ? TEXT("") : TEXT(" ")) + FString(X->View());
					Of->SetAttr(Names().Class, FStr::Make(Text));
				}
				return FVal(bNow);
			}
		};

		const TArray<FSelector>& SelectorsOf(const FVal& V)
		{
			static TTextMap<TArray<FSelector>> Known;
			const FString Text = ToFString(V);
			if (const TArray<FSelector>* Found = Known.Find(Text)) return *Found;
			TArray<FSelector> List;
			if (!ParseSelectors(Text, List)) ThrowError(FString::Printf(TEXT("'%s' is not a valid selector"), *Text), TEXT("SyntaxError"));
			return Known.Add(Text, MoveTemp(List));
		}
		bool MatchesAny(const FElement& E, const TArray<FSelector>& List)
		{
			for (const FSelector& S : List) if (Matches(E, S)) return true;
			return false;
		}
		void Query(const FElement& E, const TArray<FSelector>& List, bool bAll, TArray<FVal>& Out)
		{
			for (FNode* N = E.First; N; N = N->Next)
				if (FElement* C = N->Element())
				{
					if (MatchesAny(*C, List)) { Out.Add(FVal(C)); if (!bAll) return; }
					Query(*C, List, bAll, Out);
					if (!bAll && Out.Num()) return;
				}
		}
		FNode* NodeOf(const FVal& V)
		{
			if (V.IsText() || V.IsNumber()) return new FTextNode(ToFString(V));
			return V.Is(EKind::Host) ? static_cast<FNode*>(V.As<FHost>()) : nullptr;
		}
	}

	FVal QueryIn(FElement& E, const FVal& Selector, bool bAll)
	{
		TArray<FVal> Out;
		Query(E, SelectorsOf(Selector), bAll, Out);
		return bAll ? ArrOf(MoveTemp(Out)) : Out.Num() ? Out[0] : Null;
	}

	FVal FElement::Get(FStr* K)
	{
		const EName N = NameOf(K);
		const auto Laid = [&]() -> FElement& { Page().Update(); return *this; };
		switch (N)
		{
		case EName::None: break;
		case EName::id: return Id ? FVal(Id.Get()) : Text(TEXT(""));
		case EName::className: { FStr* const V = Attr(Names().Class); return V ? FVal(V) : Text(TEXT("")); }
		case EName::tagName: return Text(bSvg ? FString(Tag->View()) : FString(Tag->View()).ToUpper());
		case EName::nodeType: return FVal(1.);
		case EName::dataset: return FVal(new FFacet(this, FFacet::Data));
		case EName::classList: return FVal(new FFacet(this, FFacet::Class));
		case EName::style: return FVal(new FFacet(this, FFacet::Styles));
		case EName::value: return Text(Value);
		case EName::checked: return FVal(bChecked);
		case EName::indeterminate: return FVal(bHalf);
		case EName::disabled: return FVal(bDisabled);
		case EName::type: case EName::name: case EName::title: { FStr* const V = Attr(K); return V ? FVal(V) : Text(TEXT("")); }
		case EName::textContent: case EName::innerText: return Text(TextInside());
		case EName::firstChild: return FVal(First);
		case EName::lastChild: return FVal(Last);
		case EName::children: case EName::childNodes: { TArray<FVal> List; for (FNode* C = First; C; C = C->Next) if (N == EName::childNodes || !C->bText) List.Add(FVal(C)); return ArrOf(MoveTemp(List)); }
		case EName::offsetWidth: return FVal((double)FMath::RoundToFloat(Laid().W));
		case EName::offsetHeight: return FVal((double)FMath::RoundToFloat(Laid().H));
		case EName::offsetLeft: Laid(); return FVal((double)FMath::RoundToFloat(X - (Holder ? Holder->Border[3] : 0)));
		case EName::offsetTop: Laid(); return FVal((double)FMath::RoundToFloat(Y - (Holder ? Holder->Border[0] : 0)));
		case EName::offsetParent: Laid(); return FVal(Holder);
		case EName::ownerSVGElement: for (FElement* U = bSvg ? Parent : nullptr; U; U = U->Parent) if (U->Tag == Names().Svg) return FVal(U); return Null;
		case EName::clientWidth: return FVal((double)FMath::RoundToFloat(Laid().bRoot ? Page().View.Width : FMath::Max(0.f, ViewWidth())));
		case EName::clientHeight: return FVal((double)FMath::RoundToFloat(Laid().bRoot ? Page().View.Height : FMath::Max(0.f, ViewHeight())));
		case EName::scrollWidth: Laid(); return FVal((double)FMath::RoundToFloat(FMath::Max(SpanW, ViewWidth())));
		case EName::scrollHeight: Laid(); return FVal((double)FMath::RoundToFloat(FMath::Max(SpanH, ViewHeight())));
		case EName::scrollLeft: return FVal((double)Laid().ScrollX);
		case EName::scrollTop: return FVal((double)Laid().ScrollY);
		default:
			if (const FVal V = NodeGet(*this, N); !IsUndef(V)) return V;
		}
		if (Extra) if (const FVal* V = Extra->Peek(K)) return *V;
		if (FStr* const V = Attr(K)) return FVal(V);
		return FVal();
	}

	bool FElement::Set(FStr* K, const FVal& V)
	{
		switch (NameOf(K))
		{
		case EName::id: SetAttr(Names().Id, ToText(V).Str()); return true;
		case EName::className: SetAttr(Names().Class, ToText(V).Str()); return true;
		case EName::value: { const FString New = ToFString(V); if (!New.Equals(Value, ESearchCase::CaseSensitive)) { Value = New; Written.Reset(); Left = FIntPoint(-1, -1); if (Style && (Style->bFieldSizing || Tag == Names().Area)) MarkLayout(); Page().Changed(); } return true; }
		case EName::checked: bChecked = Truthy(V); Page().Changed(); return true;
		case EName::indeterminate: bHalf = Truthy(V); Page().Changed(); return true;
		case EName::disabled: if (bDisabled != Truthy(V)) { bDisabled = Truthy(V); bAllBelow = true; Restyle(); } return true;
		case EName::textContent: case EName::innerText: { Clear(); const FString Text = ToFString(V); if (!Text.IsEmpty() && !IsNil(V)) Insert(new FTextNode(Text), nullptr); return true; }
		case EName::innerHTML: SetHtml(ToFString(V)); return true;
		case EName::title: case EName::type: case EName::name: SetAttr(K, ToText(V).Str()); return true;
		case EName::scrollTop: Page().Update(); Page().ScrollBy(*this, 0, (float)Num(V) - ScrollY); return true;
		case EName::scrollLeft: Page().Update(); Page().ScrollBy(*this, (float)Num(V) - ScrollX, 0); return true;
		default: break;
		}
		if (!Extra) Extra = new FObj();
		Extra->Set(K, V);
		return true;
	}

	bool FElement::Can(FStr* M) const
	{
		switch (NameOf(M))
		{
		case EName::addEventListener: case EName::removeEventListener: case EName::dispatchEvent: case EName::append: case EName::appendChild: case EName::insertBefore: case EName::replaceChild: case EName::removeChild: case EName::remove:
		case EName::setAttribute: case EName::getAttribute: case EName::hasAttribute: case EName::removeAttribute: case EName::closest: case EName::matches: case EName::contains: case EName::querySelector: case EName::querySelectorAll:
		case EName::getBoundingClientRect: case EName::scrollIntoView: case EName::focus: case EName::blur: case EName::click: return true;
		case EName::select: return IsField();
		default: return false;
		}
	}

	FVal FElement::Send(FStr* M, const FCall& C)
	{
		switch (NameOf(M))
		{
		case EName::addEventListener: Listen(C, true); return FVal();
		case EName::removeEventListener: Listen(C, false); return FVal();
		case EName::append: for (int32 I = 0; I < C.Num; ++I) if (FNode* N = NodeOf(C[I])) Insert(N, nullptr); return FVal();
		case EName::appendChild: Insert(NodeOf(C[0]), nullptr); return C[0];
		case EName::insertBefore: Insert(NodeOf(C[0]), IsNil(C[1]) ? nullptr : NodeOf(C[1])); return C[0];
		case EName::replaceChild: { FNode* const Old = NodeOf(C[1]); const FVal Hold = C[1]; Insert(NodeOf(C[0]), Old); Old->Detach(); return Hold; }
		case EName::removeChild: { const FVal Hold = C[0]; NodeOf(C[0])->Detach(); return Hold; }
		case EName::remove: Detach(); return FVal();
		case EName::setAttribute: SetAttr(ToText(C[0]).Str()->ToAtom(), ToText(C[1]).Str()); return FVal();
		case EName::getAttribute: { FStr* const V = Attr(ToText(C[0]).Str()->ToAtom()); return V ? FVal(V) : Null; }
		case EName::hasAttribute: return FVal(Attr(ToText(C[0]).Str()->ToAtom()) != nullptr);
		case EName::removeAttribute: SetAttr(ToText(C[0]).Str()->ToAtom(), nullptr); return FVal();
		case EName::matches: return FVal(MatchesAny(*this, SelectorsOf(C[0])));
		case EName::closest: { const TArray<FSelector>& List = SelectorsOf(C[0]); for (FElement* E = this; E; E = E->Parent) if (MatchesAny(*E, List)) return FVal(E); return Null; }
		case EName::contains: return FVal(C[0].Is(EKind::Host) && Contains(static_cast<FNode*>(C[0].As<FHost>())));
		case EName::querySelector: return QueryIn(*this, C[0], false);
		case EName::querySelectorAll: return QueryIn(*this, C[0], true);
		case EName::getBoundingClientRect:
		{
			Page().Update();
			const FBox2f R = Page().RectOf(*this);
			static FStr* const Keys[] = {Keep(TEXT("x")), Keep(TEXT("y")), Keep(TEXT("width")), Keep(TEXT("height")), Keep(TEXT("left")), Keep(TEXT("top")), Keep(TEXT("right")), Keep(TEXT("bottom"))};
			const double L = R.Min.X, T = R.Min.Y, W_ = R.Max.X - R.Min.X, H_ = R.Max.Y - R.Min.Y;
			return Obj({{Keys[0], FVal(L)}, {Keys[1], FVal(T)}, {Keys[2], FVal(W_)}, {Keys[3], FVal(H_)}, {Keys[4], FVal(L)}, {Keys[5], FVal(T)}, {Keys[6], FVal(L + W_)}, {Keys[7], FVal(T + H_)}});
		}
		case EName::scrollIntoView:
		{
			static FStr* const Block = Keep(TEXT("block"));
			Page().Update();
			if (Page().Went) { Page().Went = this; Page().bPast = false; } // the Tab key goes on from here
			Page().ScrollIntoView(*this, C[0].Obj() && ToFString(ESG::Page::Get(C[0], Block)) == TEXT("center") ? FPage::EShow::Middle : FPage::EShow::Nearest);
			return FVal();
		}
		case EName::focus:
		{
			static FStr* const Still = Keep(TEXT("preventScroll"));
			const bool bNew = Page().Active != this;
			Page().Focus(this, IsField());
			if (bNew && Page().Active == this && !(C[0].Obj() && Truthy(ESG::Page::Get(C[0], Still)))) { Page().Update(); Page().ScrollIntoView(*this, FPage::EShow::Focus); }
			return FVal();
		}
		case EName::blur: if (Page().Active == this) Page().Focus(nullptr, false); return FVal();
		case EName::click: if (!bDisabled) Page().Click(*this); return FVal();
		case EName::select: if (Page().Active != this) Page().Focus(this, true); Page().bSelectAll = true; return FVal();
		default: return FVal();
		}
	}
}
