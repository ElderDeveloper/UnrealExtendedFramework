// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "../Script/ESGValue.h"
#include "ESGStyle.h"

namespace ESG::Page
{
	class FPage;
	struct FElement;
	struct FTextNode;

	/** Names that elements, events and the window answer to. */
	#define ESG_NAMES(X) \
		X(activeElement) X(addEventListener) X(altKey) X(append) X(appendChild) X(attributes) X(blur) X(body) X(bottom) X(button) X(buttons) X(cancelable) X(checked) X(childNodes) X(children) X(classList) X(className) X(click) \
		X(clientHeight) X(clientWidth) X(clientX) X(clientY) X(closest) X(contains) X(createElement) X(createElementNS) X(createTextNode) X(ctrlKey) X(currentTarget) X(dataTransfer) X(dataset) X(defaultPrevented) \
		X(deltaMode) X(deltaX) X(deltaY) X(detail) X(disabled) X(dispatchEvent) X(documentElement) X(elementFromPoint) X(execCommand) X(files) X(firstChild) X(focus) X(getAttribute) X(getBoundingClientRect) X(getElementById) \
		X(hasAttribute) X(height) X(id) X(indeterminate) X(innerHTML) X(innerText) X(insertBefore) X(isConnected) X(key) X(lastChild) X(left) X(matches) X(metaKey) X(name) X(nextSibling) X(nodeType) X(nodeValue) X(offsetHeight) \
		X(offsetLeft) X(offsetParent) X(offsetTop) X(offsetWidth) X(ownerSVGElement) X(parentElement) X(parentNode) X(pointerId) X(pointerType) X(preventDefault) X(previousSibling) X(querySelector) X(querySelectorAll) X(relatedTarget) X(remove) \
		X(removeAttribute) X(removeChild) X(removeEventListener) X(repeat) X(replaceChild) X(right) X(scrollHeight) X(scrollIntoView) X(scrollLeft) X(scrollTop) X(scrollWidth) X(select) X(selected) X(setAttribute) X(shiftKey) \
		X(stopImmediatePropagation) X(stopPropagation) X(style) X(tagName) X(target) X(textContent) X(title) X(toggle) X(top) X(type) X(value) X(width) X(x) X(y)

	enum class EName : uint16
	{
		None,
		#define X(Name) Name,
		ESG_NAMES(X)
		#undef X
	};
	void InitNames();
	inline EName NameOf(const FStr* Atom) { return (EName)Atom->Host; }

	struct FListener
	{
		TRef<FStr> Type;
		FVal Call;
		bool bCapture = false;
		bool bGone = false;
	};

	/** Something that hears events: an element, the document or the window. */
	struct FTarget : FHost
	{
		TArray<FListener> Listeners;
		int32 Hearing = 0;

		virtual void Visit(void (*Call)(FBox*, void*), void* Data) const override { for (const FListener& L : Listeners) Each(L.Call, Call, Data); }
		virtual void Drop() override { Listeners.Empty(); }
		void Listen(const FCall& C, bool bAdd);
		bool Hears(const FStr* Type) const { return Listeners.ContainsByPredicate([Type](const FListener& L) { return L.Type == Type && !L.bGone; }); }
	};

	struct FNode : FTarget
	{
		FElement* Parent = nullptr;
		FNode* Prev = nullptr;
		FNode* Next = nullptr;
		const bool bText;

		explicit FNode(bool bInText) : bText(bInText) {}
		FElement* Element() const { return bText ? nullptr : (FElement*)this; }
		FTextNode* TextNode() const { return bText ? (FTextNode*)this : nullptr; }
		void Detach();
		bool IsConnected() const;
	};

	struct FTextNode final : FNode
	{
		FString Data;
		/** Whether the lines that were laid out last hold it. */
		mutable bool bLaid = false;

		explicit FTextNode(FStringView InData) : FNode(true), Data(InData) {}
		void SetData(FStringView InData);
		virtual FVal Get(FStr* Key) override;
		virtual bool Set(FStr* Key, const FVal& Value) override;
		virtual bool Can(FStr* Method) const override;
		virtual FVal Send(FStr* Method, const FCall& C) override;
	};

	// ---- where things stand ----

	/** What a box is asked to fit into. A number that is not known is NaN. */
	struct FFit
	{
		/** The content box of what is around, for shares and for filling. */
		float W = 0, H = NAN;
		/** The border box, if what is around decides it. */
		float SetW = NAN, SetH = NAN;
		/** As wide as the content needs, not as wide as there is room. */
		bool bShrink = false;
		/** Whatever height the style says. */
		bool bOwnHeight = false;

		static bool Eq(float A, float B) { return A == B || A != A && B != B; }
		bool operator==(const FFit& O) const { return Eq(W, O.W) && Eq(H, O.H) && Eq(SetW, O.SetW) && Eq(SetH, O.SetH) && bShrink == O.bShrink && bOwnHeight == O.bOwnHeight; }
	};
	struct FMemo { FFit Fit; float W = 0, H = 0, Base = NAN; };

	/** A part of a line: letters, a box in the line, or the background of an inline element. */
	struct FPiece
	{
		enum EKind : uint8 { Letters, Atom, Span };
		EKind Kind = Letters;
		/** The element whose style counts. */
		FElement* Of = nullptr;
		TSharedPtr<const FShaped> Shaped;
		int32 From = 0, To = 0;
		/** The letters of the run that it shows. */
		int32 Begin = 0, End = 0;
		/** Left edge, and for letters the base line, in the run. */
		float X = 0, Y = 0, W = 0, H = 0;
		bool bOpens = false, bEnds = false;
	};
	/** First and Num count pieces, From and To letters. */
	struct FLine { float Y = 0, H = 0, Base = 0, W = 0; int32 First = 0, Num = 0, From = 0, To = 0; };

	/** Text and boxes that flow in lines. */
	struct FRun
	{
		TArray<FNode*> Nodes;
		float X = 0, Y = 0, W = 0, H = 0;
		TArray<FLine> Lines;
		TArray<FPiece> Pieces;
		TArray<FElement*> Spans;
		float Least = -1, Most = -1;
		float LaidW = -1;
		bool bCut = false;
		TSharedPtr<struct FInlineText> Text;
	};

	/** A child in the flow: a box, or a run of lines. */
	struct FKid
	{
		FElement* Box = nullptr;
		int32 Run = -1;
	};

	/** The texts that a field held before and after the present one. */
	struct FWritten
	{
		TArray<FString> Past, Later;
		double At = 0;
		bool bShorter = false;
	};

	/** Values that change over time, on top of the style. */
	struct FMotion;

	struct FElement final : FNode
	{
		TRef<FStr> Tag;
		const bool bSvg;
		FNode* First = nullptr;
		FNode* Last = nullptr;
		TArray<TPair<TRef<FStr>, TRef<FStr>>> Attrs;
		TRef<FStr> Id;
		TArray<TRef<FStr>> Classes;
		TArray<FDecl> Inline;
		TRef<FObj> Extra;
		/** Text of a field, and whether a box is ticked. */
		FString Value;
		bool bChecked = false, bHalf = false, bTyped = false;
		/** Where the caret was when the focus left. */
		FIntPoint Left = FIntPoint(-1, -1);
		/** What was typed, to take it back. */
		TSharedPtr<struct FWritten> Written;

		bool bHover = false, bFocus = false, bFocusSeen = false, bFocusIn = false, bActive = false, bDisabled = false, bRoot = false;
		/** For ::before and ::after. */
		EPseudo Pseudo = EPseudo::None;
		TRef<FElement> Before, After;

		// ---- style ----
		TSharedPtr<const FStyle> Base;
		/** What is shown: the style, or a copy of it while something moves. */
		TSharedPtr<const FStyle> Style;
		TSharedPtr<FMotion> Motion;
		/** This one, something below it, and everything below it, wait for their style. */
		bool bRestyle = true, bBelow = true, bAllBelow = true;
		mutable FString Own;
		mutable bool bOwn = false;

		// ---- layout ----
		bool bKids = true, bPlaced = false;
		/** Place in the document, for the order of painting. */
		int32 Order = 0;
		/** What it and everything in it can draw on, in its own place. bFar: that cannot be said, so it is never left out. */
		FBox2f Reach = FBox2f(ForceInit);
		bool bFar = true;
		/** Names what a drawing shows. 0 when it has to be found out again. */
		mutable uint32 DrawnHash = 0;
		TArray<FKid> Kids;
		TArray<FRun> Runs;
		/** Boxes that stand outside the flow, and those for which this one is the frame. */
		TArray<FElement*> Loose;
		/** The box whose corner X and Y count from. */
		FElement* Holder = nullptr;
		/** Whether it stands in the Loose list of its holder. */
		bool bLoose = false;
		float X = 0, Y = 0, W = 0, H = 0, Baseline = NAN;
		/** Half of the lines that a cell shares with the ones above and below it. */
		float SharedTop = -1, SharedEnd = -1;
		/** Where it would stand in the flow, for a loose one. */
		float FlowX = 0, FlowY = 0, RunX = 0, RunY = 0;
		float Border[4] = {}, Padding[4] = {}, Margin[4] = {};
		float BarX = 0, BarY = 0;
		/** The size of what is inside, from the inner edge of the border. */
		float SpanW = 0, SpanH = 0;
		/** How far it reaches with everything that stands out of it, from its corner. */
		float ReachX = 0, ReachY = 0;
		float ScrollX = 0, ScrollY = 0;
		/** After which layout its style last gave it another size or place. */
		int32 Reshaped = -1;
		/** The width for which the rules of a container were chosen. */
		float StyledWidth = -1;
		TArray<FMemo, TInlineAllocator<4>> Memo;
		FFit Last_;
		bool bLast = false;
		float Least = -1, Most = -1;
		/** The same for what is inside, whatever width the style says. */
		float InLeast = -1, InMost = -1;
		/** Tracks of a table or grid that the painter needs. */
		TArray<float> Lines;

		FElement(FStr* InTag, bool bInSvg) : FNode(false), Tag(InTag), bSvg(bInSvg) {}
		virtual ~FElement() override;

		// ---- tree ----
		void Insert(FNode* Node, FNode* BeforeNode);
		void Clear();
		FElement* Beside(int32 Way) const;
		bool IsRoot() const { return bRoot; }
		bool HasClass(const FStr* Name) const { for (const TRef<FStr>& C : Classes) if (C.Get() == Name) return true; return false; }
		FStr* Attr(const FStr* Name) const { for (const auto& A : Attrs) if (A.Key.Get() == Name) return A.Value; return nullptr; }
		void SetAttr(FStr* Name, FStr* Value);
		bool Contains(const FNode* Node) const;
		FString TextInside() const;
		void SetHtml(FStringView Html);

		// ---- style ----
		const FString& OwnStyle() const;
		void DrawingAttributes(TArray<FDecl>& Out) const;
		void SetInline(FStringView Name, const FString& Text);
		void Restyle();
		void Replace(TArray<TRef<FStr>>&& NewClasses);
		void MarkLayout();
		/** The boxes around have to gather their children again. */
		void MarkFlow();
		void MarkKids();
		void Tie(FElement& Frame);
		void Untie();

		// ---- layout ----
		float InnerWidth() const { return W - Border[1] - Border[3] - Padding[1] - Padding[3] - BarX; }
		float InnerHeight() const { return H - Border[0] - Border[2] - Padding[0] - Padding[2] - BarY; }
		float ViewWidth() const { return W - Border[1] - Border[3] - BarX; }
		float ViewHeight() const { return H - Border[0] - Border[2] - BarY; }
		bool Shows() const { return Style && Style->Display != EDisplay::None; }
		bool IsField() const;

		virtual void Visit(void (*Call)(FBox*, void*), void* Data) const override;
		virtual void Drop() override;
		virtual FVal Get(FStr* Key) override;
		virtual bool Set(FStr* Key, const FVal& Value) override;
		virtual bool Can(FStr* Method) const override;
		virtual FVal Send(FStr* Method, const FCall& C) override;
		virtual bool IsA(FStr* Name) const override { return SameText(Name->View(), TEXT("Element")); }
	};

	/** An event on its way. */
	struct FEvent final : FHost
	{
		TRef<FStr> Type;
		TRef<FTarget> Target, Current, Related;
		float X = 0, Y = 0, DeltaX = 0, DeltaY = 0;
		int32 Button = 0, Buttons = 0, Detail = 0;
		bool bShift = false, bCtrl = false, bAlt = false, bMeta = false, bRepeat = false;
		FString Key;
		FVal Data;
		bool bBubbles = true, bPrevented = false, bStopped = false, bStoppedNow = false;

		explicit FEvent(const TCHAR* InType) : Type(FStr::Intern(InType)) {}
		virtual void Visit(void (*Call)(FBox*, void*), void* Data) const override;
		virtual FVal Get(FStr* Key) override;
		virtual bool Can(FStr* Method) const override;
		virtual FVal Send(FStr* Method, const FCall& C) override;
	};

	/** What a selector finds below an element: the first one, or a list of all. */
	FVal QueryIn(FElement& E, const FVal& Selector, bool bAll);
}
