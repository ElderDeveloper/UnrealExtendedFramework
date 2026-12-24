// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWindowTree.h"

#include "ESQLWindow.h"
#include "ESQLWindowGrid.h"
#include "ESQLWindowStyle.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"

namespace ESQL::Window
{
namespace
{
	using JsonText::EKind;

	const TCHAR* KindColor(EKind Kind, bool bValue)
	{
		switch (Kind)
		{
		case EKind::Number: return TEXT("#a5dfb5");
		case EKind::String: return TEXT("#f0bb8b");
		case EKind::Array: return TEXT("#ddbcfa");
		case EKind::Boolean: return TEXT("#74d2ef");
		case EKind::Null: return TEXT("#d5a3b6");
		default: return bValue ? TEXT("#9fb2c5") : TEXT("#94b8ee");
		}
	}

	FWidget MonoIn(const TCHAR* Color, const FString& Words)
	{
		FFlex Shape;
		Shape.Ink = Style::Color(Color);
		return Flex({Clip(Text(Words, TEXT("mono")))}, Shape);
	}

	/** On a field that shows its text with JSON escapes. */
	class FEscapes final : public ISlateMetaData
	{
	public:
		SLATE_METADATA_TYPE(FEscapes, ISlateMetaData)
	};

	bool ReadWords(FWindow& W, const FString& Id, FString& Words)
	{
		const auto Control = W.Find(Id);
		const auto Widget = Control ? Control->Widget.Pin() : nullptr;
		const FString Shown = W.Value(Id);
		Words = Shown;
		if (!Widget || !Widget->GetMetaData<FEscapes>() || JsonText::Unquote(Shown, Words)) return true;
		W.Fail(TEXT("Use JSON escapes for quotes, backslashes and line breaks, or edit in Raw."));
		return false;
	}

	FWidget JsonLine(const FJsonTree& Tree, int32 Index, bool bPicked)
	{
		const int32 At = Tree.Lines[Index];
		const auto& Item = Tree.Doc.Node(At);
		const JsonText::FPath Path = Tree.Doc.Path(At);
		const bool bNarrow = Style::Below(1200), bTiny = Style::Below(550);
		const auto Tool = [&Tree, Index](const TCHAR* Act, const TCHAR* Icon, const TCHAR* Tip, bool bOff = false)
		{
			return BtnOf(FString::Printf(TEXT("%s%s:%d"), *Tree.Act, Act, Index), {Ic(Icon, {}, 14)}, {}, TEXT("clear icon"), Tip, bOff);
		};
		FString Name = Path.IsEmpty() ? Tree.Root : Path.Last().Index == INDEX_NONE ? Path.Last().Name : FString::Printf(TEXT("[%d]"), Path.Last().Index);
		if (JsonText::NeedsEscapes(Name, true)) Name = JsonText::Quote(Name, true);
		// The token as it stands in the text, so 1.10 stays 1.10. Nobody reads a very long one in a line.
		const FString Shown = Item.Kind == EKind::Array ? FString::Printf(TEXT("[ %d ]"), Item.Count) : Item.Kind == EKind::Object ? FString::Printf(TEXT("{ %d }"), Item.Count)
			: Item.End - Item.Start > 300 ? Tree.Doc.GetText().Mid(Item.Start, 300) + TEXT("…") : Tree.Doc.Raw(At);
		FItems Tools;
		if (Item.IsContainer()) Tools.Add(Tool(TEXT("Add"), TEXT("plus"), Item.Kind == EKind::Array ? TEXT("Add item") : TEXT("Add key"), Tree.bLocked));
		if (!Path.IsEmpty() && !bNarrow) Tools.Add(Tool(TEXT("Copy"), TEXT("copy"), TEXT("Duplicate entry"), Tree.bLocked));
		if (!Path.IsEmpty()) Tools.Add(Tool(TEXT("Delete"), TEXT("trash"), TEXT("Remove entry"), Tree.bLocked));

		FFlex Bullet;
		Bullet.Pad = FMargin(11.5f, 0);
		FItems Items = {Item.IsContainer() ? Tool(TEXT("Fold"), Tree.IsShut(At) ? TEXT("right") : TEXT("down"), TEXT("Toggle children")) : Flex({Dot(TEXT("#7994ad"), 5)}, Bullet),
			Clip(SNew(SBox).MinDesiredWidth(bTiny ? 75.f : bNarrow ? 95.f : 125.f).MaxDesiredWidth(240.f).VAlign(VAlign_Center)[MonoIn(TEXT("#dae9fa"), Name)])};
		FFlex Badge;
		Badge.Justify = EJustify::Center;
		Badge.Pad = FMargin(5, 2);
		Badge.Ink = Style::Color(KindColor(Item.Kind, false));
		Badge.Back = Style::Box(TEXT("#ffffff0b"), TEXT("#0000"), 3);
		if (!bTiny) Items.Add(Fixed(Flex({Text(JsonText::KindName(Item.Kind), TEXT("mono tiny"))}, Badge), 60));
		Items.Add(Grow(MonoIn(KindColor(Item.Kind, true), Shown)));
		Items.Add(Row(Tools, 0));
		FFlex Shape;
		Shape.Gap = bNarrow ? 4 : 8;
		Shape.Pad = FMargin((bTiny ? 1 : 3) + Path.Num() * (bTiny ? 10 : 20), 3, 8, 3);
		Shape.Min = FVector2f(0, 36);
		FFlex Edge, Under, Whole;
		Edge.Min = FVector2f(3, 36);
		Under.Min = FVector2f(0, 1);
		Under.Back = Style::Box(TEXT("#ffffff09"));
		if (bPicked) { Edge.Back = Style::Box(TEXT("blue")); Whole.Back = Style::Box(TEXT("#1c466c")); }
		Whole.bColumn = true;
		Whole.Gap = 0;
		Whole.Align = EAlign::Stretch;
		return Window::Item(FString::Printf(TEXT("%sSelect:%d"), *Tree.Act, Index), Flex({Row({Fixed(Flex({}, Edge), 3), Grow(Flex(Items, Shape))}, 0), Flex({}, Under)}, Whole),
			JsonText::PathText(Path), Style::Box(TEXT("#2a313b")));
	}
}

bool FJsonTree::IsShut(int32 Node) const { return !Folded.IsEmpty() && Doc.Node(Node).IsContainer() && Folded.Contains(JsonText::PathText(Doc.Path(Node))); }

void FJsonTree::Fold(bool bShut)
{
	Folded.Reset();
	const auto& Nodes = Doc.GetNodes();
	if (!bShut || Nodes.IsEmpty()) return;
	for (int32 I = Nodes[0].First; I != INDEX_NONE; I = Nodes[I].Next)
		if (Nodes[I].IsContainer()) Folded.Add(JsonText::PathText(Doc.Path(I)));
}

void FJsonTree::Toggle(const JsonText::FPath& At)
{
	const FString Name = JsonText::PathText(At);
	if (!Folded.Remove(Name)) Folded.Add(Name);
}

JsonText::FPath FJsonTree::Place(const FString& Line) const
{
	const int32 At = Line.IsNumeric() ? FCString::Atoi(*Line) : INDEX_NONE;
	return Lines.IsValidIndex(At) && Doc.GetNodes().IsValidIndex(Lines[At]) ? Doc.Path(Lines[At]) : Path;
}

FWidget JsonLines(const TSharedRef<FJsonTree>& Tree, const FString& Id)
{
	const auto& Nodes = Tree->Doc.GetNodes();
	int32 Deepest = 0;
	Tree->Lines.Reset();
	const TFunction<void(int32, int32)> Add = [&](int32 At, int32 Depth)
	{
		Tree->Lines.Add(At);
		Deepest = FMath::Max(Deepest, Depth);
		if (!Nodes[At].Count || Tree->IsShut(At)) return;
		for (int32 I = Nodes[At].First; I != INDEX_NONE; I = Nodes[I].Next) Add(I, Depth + 1);
	};
	if (!Nodes.IsEmpty()) Add(0, 0);
	const int32 Chosen = Tree->Chosen();
	const FWidget Rows = List(Id, Tree->Lines.Num(), [Tree, Chosen](int32 Index)
	{
		return Tree->Lines.IsValidIndex(Index) && Tree->Doc.GetNodes().IsValidIndex(Tree->Lines[Index]) ? JsonLine(*Tree, Index, Index == Chosen) : None();
	});
	static const FScrollBoxStyle Plain = FScrollBoxStyle().SetTopShadowBrush(*Style::None()).SetBottomShadowBrush(*Style::None())
		.SetLeftShadowBrush(*Style::None()).SetRightShadowBrush(*Style::None());
	// A deep value needs more room than the page has. All lines then move sideways together. A long text does not widen them.
	const TSharedRef<SWidget> Wide = SNew(SScrollBox).Orientation(Orient_Horizontal).Style(&Plain).ScrollBarStyle(&Style::ScrollBar()).ScrollBarThickness(FVector2D(6, 6))
		.ScrollBarPadding(FMargin(2)).ConsumeMouseWheel(EConsumeMouseWheel::Never).AnimateWheelScrolling(false)
		+ SScrollBox::Slot().FillSize(1.f)[SNew(SBox).WidthOverride(Style::Below(550) ? 365.f : 450.f + Deepest * 20)[Rows]];
	Mark(Wide, Id, TEXT("grid"));
	FFlex Shape;
	Shape.bColumn = true;
	Shape.Align = EAlign::Stretch;
	Shape.Pad = FMargin(7);
	Shape.Back = Style::Box(TEXT("#191c21"));
	return Flex({Grow(Wide)}, Shape);
}

void JsonReveal(FWindow& W, const FJsonTree& Tree, const FString& Id)
{
	const auto Control = W.Find(Id);
	const auto Widget = Control ? Control->Widget.Pin() : nullptr;
	if (const int32 Line = Tree.Chosen(); Widget && Line != INDEX_NONE) ShowRow(Widget.ToSharedRef(), Id, Line);
}

TArray<FOption> JsonKinds()
{
	TArray<FOption> Result;
	for (const FString& Name : JsonText::KindNames()) Result.Add(Name);
	return Result;
}

FString JsonBlank(const FString& Kind)
{
	return Kind == TEXT("array") ? TEXT("[]") : Kind == TEXT("string") ? TEXT("\"\"") : Kind == TEXT("number") ? TEXT("0")
		: Kind == TEXT("boolean") ? TEXT("false") : Kind == TEXT("null") ? TEXT("null") : TEXT("{}");
}

FWidget JsonWords(const FString& Id, const FString& Words, const FInput& Options, bool bKey)
{
	const TCHAR* Title = bKey ? TEXT("Key") : TEXT("Value");
	const bool bEscapes = JsonText::NeedsEscapes(Words, bKey);
	FString Shown = Words;
	if (bEscapes)
	{
		Shown = JsonText::Quote(Words, true);
		Shown = Shown.Mid(1, Shown.Len() - 2);
	}
	const FWidget Control = bKey ? Input(Id, Shown, Options) : TextArea(Id, Shown, 3, Options);
	if (!bEscapes) return Control;
	Control->AddMetadata(MakeShared<FEscapes>());
	return Field(FString(Title) + TEXT(" · JSON escapes"), Control);
}

FWidget JsonValue(const FString& Kind, const FString& Raw, int32 Count, const FString& Id, bool bLocked)
{
	if (Kind == TEXT("null")) return Text(TEXT("null"), TEXT("violet mono"));
	if (Kind == TEXT("object") || Kind == TEXT("array")) return Text(FString::Printf(TEXT("%d %s"), Count, Count == 1 ? TEXT("child") : TEXT("children")), TEXT("mute"));
	FInput Options;
	Options.Label = Kind == TEXT("string") ? TEXT("String value") : TEXT("Value");
	Options.bReadOnly = bLocked;
	Options.bDisabled = bLocked && Kind == TEXT("boolean");
	if (Kind == TEXT("boolean")) return Field(TEXT("Value"), Select(TEXT("bind:jBool"), {TEXT("true"), TEXT("false")}, Raw, Options));
	if (Kind == TEXT("number")) return Field(TEXT("Value"), Input(Id, Raw, Options));
	FString Words;
	JsonText::Unquote(Raw.Mid(1, Raw.Len() - 2), Words);
	return JsonWords(Id, Words, Options, false);
}

bool JsonRead(FWindow& W, const FString& Kind, const FString& Old, const FString& Id, FString& Raw)
{
	FString Words, Before;
	if (Kind == TEXT("number"))
	{
		Words = W.Value(Id).TrimStartAndEnd();
		if (!JsonText::IsNumber(Words, Before)) { W.Fail(Before); return false; }
		Raw = Words;
	}
	else if (Kind == TEXT("string"))
	{
		if (!ReadWords(W, Id, Words)) return false;
		const bool bSame = Old.StartsWith(TEXT("\"")) && JsonText::Unquote(Old.Mid(1, Old.Len() - 2), Before) && Before.Equals(Words, ESearchCase::CaseSensitive);
		Raw = bSame ? Old : JsonText::Quote(Words);
	}
	else Raw = Kind == TEXT("boolean") ? W.Value(TEXT("bind:jBool")) : JsonBlank(Kind);
	return true;
}

bool JsonUpdated(FWindow& W, const FJsonTree& Tree, const FString& Kind, const FString& Id, const FString& KeyId, FString& Text, JsonText::FPath& Path)
{
	const int32 At = Tree.Doc.Find(Tree.Path);
	if (At == INDEX_NONE) return false;
	const auto& Item = Tree.Doc.Node(At);
	Path = Tree.Path;
	Text = Tree.Doc.GetText();
	if (!Item.IsContainer() || Kind != JsonText::KindName(Item.Kind))
	{
		FString Raw;
		if (!JsonRead(W, Kind, Tree.Doc.Raw(At), Id, Raw)) return false;
		Text = Tree.Doc.Replaced(At, Raw);
	}
	if (Item.KeyStart == INDEX_NONE || !W.Find(KeyId)) return true;
	FString Name;
	if (!ReadWords(W, KeyId, Name)) return false;
	if (Name.Equals(Path.Last().Name, ESearchCase::CaseSensitive)) return true;
	if (Name.IsEmpty() || Tree.Doc.Child(Item.Parent, Name) != INDEX_NONE) { W.Fail(TEXT("Use a unique nonempty name.")); return false; }
	Text = Text.Left(Item.KeyStart) + JsonText::Quote(Name) + Text.Mid(Item.KeyEnd); // The key stands before the value.
	Path.Last() = JsonText::FStep(Name);
	return true;
}
}
