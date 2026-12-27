// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "../Script/ESGValue.h"
#include "ESGText.h"

namespace ESG::Page
{
	struct FElement;

	/** The properties that the page's styles use. A name with an underscore is written with a dash in CSS. */
	#define ESG_PROPS(X) \
		X(align_content) X(align_items) X(align_self) X(animation) X(animation_delay) X(aspect_ratio) X(background) X(background_color) X(border) X(border_bottom) X(border_bottom_color) X(border_bottom_width) \
		X(border_collapse) X(border_color) X(border_left) X(border_left_color) X(border_left_width) X(border_radius) X(border_right) X(border_right_color) X(border_right_width) X(border_style) X(border_top) \
		X(border_top_color) X(border_top_width) X(border_width) X(bottom) X(box_shadow) X(box_sizing) X(break_inside) X(clip_path) X(color) X(column_gap) X(columns) X(container) X(content) X(cursor) X(display) \
		X(field_sizing) X(fill) X(fill_opacity) X(filter) X(flex) X(flex_direction) X(flex_wrap) X(font) X(font_family) X(font_size) X(font_style) X(font_variant_numeric) X(font_weight) X(gap) X(grid_column) \
		X(grid_row) X(grid_template_columns) X(grid_template_rows) X(height) X(inset) X(justify_content) X(justify_items) X(justify_self) X(left) X(letter_spacing) X(line_clamp) X(line_height) X(margin) \
		X(margin_bottom) X(margin_left) X(margin_right) X(margin_top) X(max_height) X(max_width) X(min_height) X(min_width) X(opacity) X(order) X(outline) X(outline_offset) X(outline_style) X(overflow) \
		X(overflow_wrap) X(padding) X(padding_bottom) X(padding_left) X(padding_right) X(padding_top) X(paint_order) X(place_items) X(pointer_events) X(position) X(right) X(row_gap) X(scrollbar_color) \
		X(scrollbar_gutter) X(scrollbar_width) X(stop_color) X(stop_opacity) X(stroke) X(stroke_dasharray) X(stroke_dashoffset) X(stroke_linecap) X(stroke_linejoin) X(stroke_opacity) X(stroke_width) \
		X(text_align) X(text_anchor) X(text_decoration) X(text_overflow) X(text_shadow) X(top) X(transform) X(transform_origin) X(transition) X(user_select) X(vertical_align) X(visibility) X(white_space) \
		X(width) X(z_index)

	enum class EProp : uint8
	{
		None,
		#define X(Name) Name,
		ESG_PROPS(X)
		#undef X
		Custom
	};

	EProp PropOf(FStringView Name);

	/** A length: pixels and a share of what is around, or one of the words. */
	struct FLen
	{
		enum EKind : uint8 { Auto, None, Set, MinContent, MaxContent, Fraction };
		EKind Kind = Auto;
		/** min() and max() keep a second length. */
		uint8 Pick = 0;
		float Px = 0, Share = 0, Px2 = 0, Share2 = 0;

		static FLen Of(float Px, float Share = 0) { FLen L; L.Kind = Set; L.Px = Px; L.Share = Share; return L; }
		bool IsSet() const { return Kind == Set; }
		bool IsAuto() const { return Kind == Auto; }
		bool HasShare() const { return Kind == Set && (Share != 0 || Pick && Share2 != 0); }
		float Get(float Around) const
		{
			const float A = Px + (Share != 0 ? Share * Around : 0);
			if (!Pick) return A;
			const float B = Px2 + (Share2 != 0 ? Share2 * Around : 0);
			return Pick == 1 ? FMath::Min(A, B) : FMath::Max(A, B);
		}
		bool operator==(const FLen& O) const { return Kind == O.Kind && Pick == O.Pick && Px == O.Px && Share == O.Share && Px2 == O.Px2 && Share2 == O.Share2; }
	};

	/** A colour with the values that a screen gets, 0 to 1. */
	struct FInk
	{
		float R = 0, G = 0, B = 0, A = 0;

		FInk() = default;
		FInk(float InR, float InG, float InB, float InA = 1) : R(InR), G(InG), B(InB), A(InA) {}
		bool operator==(const FInk& O) const { return R == O.R && G == O.G && B == O.B && A == O.A; }
		static FInk Mix(const FInk& A, const FInk& B, float T);
	};

	struct FGradient
	{
		struct FStop { FInk Ink; FLen At; };
		bool bRadial = false, bRepeats = false, bCircle = false, bClosest = false;
		float Angle = 180;
		FLen Cx = FLen::Of(0, .5f), Cy = FLen::Of(0, .5f), Rx, Ry;
		TArray<FStop> Stops;
	};

	struct FLayer
	{
		TSharedPtr<const FGradient> Gradient;
		FLen X = FLen::Of(0), Y = FLen::Of(0), W, H;
	};

	struct FShadow
	{
		float X = 0, Y = 0, Blur = 0, Spread = 0;
		FInk Ink;
		bool bInset = false;
	};

	struct FFilter
	{
		enum EKind : uint8 { Drop, Saturate, Brightness, Grayscale, Blur } Kind = Drop;
		float Amount = 1;
		FShadow Shadow;
	};

	struct FMove
	{
		enum EKind : uint8 { Translate, Scale, Rotate } Kind = Translate;
		FLen X = FLen::Of(0), Y = FLen::Of(0);
		float A = 1, B = 1;
	};

	struct FTrack { FLen Min, Max; };
	struct FTracks
	{
		TArray<FTrack> List;
		/** repeat(auto-fill, ...): as many of these as fit, from this place in the list. */
		TArray<FTrack> Fill;
		int32 FillAt = 0;
		/** auto-fit: those that stay empty take no room. */
		bool bFit = false;
	};

	struct FGridPlace { int32 From = 0, To = 0; bool bSpan = false; };

	/** fill and stroke of a drawing. */
	struct FDye
	{
		enum EKind : uint8 { None, Ink, Current, Link } Kind = None;
		FInk Colour;
		TRef<FStr> Id;
	};

	struct FMotionOf { EProp Prop = EProp::None; bool bAll = false; float Time = 0, Delay = 0; float Ease[4] = {.25f, .1f, .25f, 1}; };
	struct FPlay
	{
		TRef<FStr> Name;
		float Time = 0, Delay = 0, Times = 1;
		bool bForwards = false, bBackwards = false;
		float Ease[4] = {.25f, .1f, .25f, 1};
	};

	enum class EDisplay : uint8 { None, Block, Inline, InlineBlock, Flex, InlineFlex, Grid, InlineGrid, Contents, Table, TableRow, TableCell, TableHead, TableBody, ListItem };
	enum class EPosition : uint8 { Static, Relative, Absolute, Fixed, Sticky };
	enum class EPlace : uint8 { Normal, Start, End, Center, Stretch, Baseline, Between };
	/** Hidden can still be scrolled by the script and by the caret, Cut cannot. */
	enum class EOverflow : uint8 { Visible, Hidden, Auto, Cut };
	enum class ESpace : uint8 { Normal, NoWrap, Pre, PreWrap, PreLine };
	enum class ECursor : uint8 { Auto, Default, Pointer, Grab, Grabbing, Text, Crosshair, Move, ResizeX, ResizeY, ResizeBoth };
	enum class EEdge : uint8 { None, Solid, Dashed };

	struct FVars : TSharedFromThis<FVars>
	{
		TSharedPtr<const FVars> Up;
		TArray<TPair<FStr*, FString>> Own;
		const FString* Find(const FStr* Name) const;
	};

	/** Browsers count places in parts of 1/64 pixel. Doing the same rounds everything the same way. */
	inline float Unit(float V) { return FMath::FloorToFloat(V * 64 + .001f) / 64; }

	/** What an element looks like, with all rules applied. Elements with the same rules share one. */
	struct FStyle
	{
		// ---- goes down to the children ----
		TSharedPtr<const FVars> Vars;
		FFont Font;
		FInk Ink{1, 1, 1, 1};
		/** Line height in pixels. Below 0 it is a factor, and 0 means what the font wants. */
		float Leading = 0;
		EPlace TextAlign = EPlace::Start;
		ESpace Space = ESpace::Normal;
		ECursor Cursor = ECursor::Auto;
		bool bAnywhere = false, bHidden = false, bNoPointer = false, bStrokePointer = false, bNoSelect = false;
		TArray<FShadow> TextShadow;
		FDye Fill{FDye::Ink, FInk(0, 0, 0, 1)}, Stroke;
		float StrokeWidth = 1, DashOffset = 0, FillOpacity = 1, StrokeOpacity = 1;
		TArray<float> Dash;
		uint8 Cap = 0, Join = 0;
		uint8 Anchor = 0;
		bool bStrokeFirst = false;
		FInk Thumb{.4f, .4f, .4f, 1};
		bool bThinBar = false, bNoBar = false;

		// ---- for the element alone ----
		EDisplay Display = EDisplay::Inline;
		EPosition Position = EPosition::Static;
		bool bBorderBox = false;
		FLen Width, Height, MinWidth, MinHeight, MaxWidth{FLen::None}, MaxHeight{FLen::None};
		/** Top, right, bottom, left. */
		FLen Margin[4] = {FLen::Of(0), FLen::Of(0), FLen::Of(0), FLen::Of(0)}, Padding[4] = {FLen::Of(0), FLen::Of(0), FLen::Of(0), FLen::Of(0)}, Inset[4];
		float Border[4] = {};
		EEdge Edge[4] = {};
		FInk EdgeInk[4];
		bool bEdgeInk[4] = {};
		/** Top left, top right, bottom right, bottom left. */
		FLen Radius[4] = {FLen::Of(0), FLen::Of(0), FLen::Of(0), FLen::Of(0)};
		FInk Back;
		TArray<FLayer> Layers;
		TArray<FShadow> Shadows;
		TArray<FFilter> Filters;
		TArray<FMove> Moves;
		FLen OriginX = FLen::Of(0, .5f), OriginY = FLen::Of(0, .5f);
		float Opacity = 1;
		bool bZ = false;
		int32 Z = 0;
		EOverflow OverflowX = EOverflow::Visible, OverflowY = EOverflow::Visible;
		bool bEllipsis = false, bGutter = false;
		int32 Clamp = 0;

		// flex and grid
		bool bColumn = false, bReverse = false, bWrap = false;
		float Grow = 0, Shrink = 1;
		FLen Basis;
		int32 Order = 0;
		float GapX = 0, GapY = 0;
		EPlace AlignItems = EPlace::Normal, AlignSelf = EPlace::Normal, AlignContent = EPlace::Normal, JustifyItems = EPlace::Normal, JustifySelf = EPlace::Normal, JustifyContent = EPlace::Normal;
		bool bAlignSelf = false, bJustifySelf = false;
		FTracks Columns, Rows;
		FGridPlace Column, Row;
		int32 PaperColumns = 0;
		float PaperWidth = 0;
		bool bKeepTogether = false;

		float Aspect = 0;
		/** 0 baseline, 1 middle, 2 bottom, 3 top, 4 moved up by Raise. */
		uint8 Vertical = 0;
		float Raise = 0;
		bool bCollapse = false;
		bool bStrike = false, bUnderline = false;
		bool bFieldSizing = false;
		bool bResizeNone = false;
		TRef<FStr> Container;
		bool bContent = false;
		FString Content;
		/** For clip-path: 1 hides all, 2 is a polygon of points. */
		uint8 Clip = 0;
		TArray<TPair<FLen, FLen>> ClipPoints;
		float Outline = 0, OutlineOffset = 0;
		EEdge OutlineEdge = EEdge::None;
		FInk OutlineInk;
		FInk StopInk{0, 0, 0, 1};
		float StopOpacity = 1;
		TArray<FMotionOf> Transitions;
		TArray<FPlay> Plays;

		/** Starts what a child begins with. */
		static void Inherit(FStyle& Child, const FStyle& Parent);
		float LineHeight(FFonts& Fonts) const;
		bool Scrolls() const { return OverflowX == EOverflow::Auto || OverflowY == EOverflow::Auto; }
		bool Clips() const { return OverflowX != EOverflow::Visible || OverflowY != EOverflow::Visible; }
	};

	// ---- values ----
	struct FToken
	{
		enum EKind : uint8 { Word, Number, Colour, Function, Comma, Slash, Text };
		EKind Kind = Word;
		FString Text_;
		float Number_ = 0;
		/** Unit of a number: 0 none, 1 px, 2 %, 3 fr, 4 deg, 5 s, 6 em, 7 vw, 8 vh, 9 ch. */
		uint8 Unit = 0;
		FInk Ink;
		TArray<FToken> Args;
	};
	using FTokens = TArray<FToken>;

	/** One declaration of a rule. */
	struct FDecl
	{
		EProp Prop = EProp::None;
		TRef<FStr> Custom;
		FString Value;
		bool bVar = false, bImportant = false;
		mutable TSharedPtr<const FTokens> Tokens;
	};

	enum class EPseudo : uint8 { None, Before, After, Placeholder, Selection };

	struct FSimple
	{
		enum EKind : uint8 { Tag, Id, Class, Attr, First, Last, LastOfType, Hover, Focus, FocusVisible, FocusWithin, Active, Disabled, Root, Not, Has };
		EKind Kind = Tag;
		TRef<FStr> Name;
		FString Value;
		bool bValue = false;
		TArray<FSimple> Inner;
	};
	struct FCompound
	{
		TArray<FSimple> Parts;
		/** How the compound to its left has to stand: ' ', '>', '+' or '~'. */
		TCHAR Link = 0;
	};
	/** The compounds from right to left. */
	struct FSelector
	{
		TArray<FCompound> Chain;
		EPseudo Pseudo = EPseudo::None;
		int32 Weight = 0;
	};
	bool ParseSelectors(FStringView Text, TArray<FSelector>& Out);
	bool Matches(const FElement& Element, const FSelector& Selector);

	struct FRule
	{
		FSelector Selector;
		int32 Block = 0, Order = 0;
		/** The largest width of the window or of the named container for which the rule counts. */
		float Window = MAX_flt, Around = MAX_flt;
		FStr* Container = nullptr;
	};
	struct FFrame { float At = 0; TArray<FDecl> Decls; };

	/** The environment of a value. */
	struct FView
	{
		float Width = 1600, Height = 960;
		bool bReduced = false;
	};

	class FSheet
	{
	public:
		void Load(const FString& Css);
		/** The style of an element. Inline declarations come last. */
		TSharedRef<const FStyle> Compute(const FElement& Element, const TSharedPtr<const FStyle>& Parent, EPseudo Pseudo, const FView& View);
		/** Whether an element looks different, or others because of it, when the pointer is over it. */
		bool ReactsToHover(const FElement& Element) const;
		const TArray<FFrame>* Frames(const FStr* Name) const { return Keyframes.Find(Name); }
		/** Puts declarations on top of a style. */
		void Apply(FStyle& Style, const TArray<FDecl>& Decls, const FStyle& Parent, const FView& View) const;
		void Forget() { Shared.Empty(); }
		bool HasPseudo(EPseudo Pseudo) const { return bPseudo[(int32)Pseudo]; }

		static void ParseDecls(FStringView Text, TArray<FDecl>& Out);
		static TSharedRef<const FTokens> Tokenize(FStringView Text);

	private:
		void Read(FStringView Css, float Window, float Around, FStr* Container, bool bReduced);
		void Collect(const FElement& Element, EPseudo Pseudo, const FView& View, TArray<int32, TInlineAllocator<64>>& Out) const;

		TArray<FRule> Rules;
		TArray<bool> OnlyReduced;
		TArray<TArray<FDecl>> Blocks;
		struct FBuckets { TMap<const FStr*, TArray<int32>> ByClass, ByTag, ById; TArray<int32> Everywhere; } Buckets[5];
		TArray<const FCompound*> Hovering;
		TMap<const FStr*, TArray<FFrame>> Keyframes;
		bool bPseudo[5] = {};
		struct FShare { TArray<int32> Rules; TSharedPtr<const FStyle> Parent; FString Inline; TSharedRef<const FStyle> Style; };
		mutable TMultiMap<uint32, FShare> Shared;
	};

	/** Declarations that this window does not understand. The tests want none. */
	TSet<FString>& UnknownStyles();
}
