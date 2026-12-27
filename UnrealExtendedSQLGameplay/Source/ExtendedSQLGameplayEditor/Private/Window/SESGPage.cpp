// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "SESGPage.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformTime.h"
#include "Input/DragAndDrop.h"
#include "Layout/ArrangedChildren.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Text/SMultiLineEditableText.h"

using namespace ESG::Page;

SESGPage::SESGPage() : Art(MakeShared<FSheetOfArt>()), Canvas(*Art), Children(this)
{
	SetCanTick(true);
	bCanSupportFocus = true;
}

SESGPage::~SESGPage()
{
	FTSTicker::RemoveTicker(Between);
	Children.Empty();
	Field.Reset();
	Grab.Of.Reset();
}

void SESGPage::Construct(const FArguments& Args, const TSharedRef<FPage>& InPage)
{
	Page = InPage;
	SetClipping(EWidgetClipping::ClipToBounds);
	Between = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(this, &SESGPage::OnBetween));
}

bool SESGPage::IsQuiet() const
{
	return !Page->IsMoving() && !Page->Wishes.Num() && Page->NextTimer() > .5;
}

void SESGPage::Tick(const FGeometry& Geometry, const double Time, const float Delta)
{
	const FVector2f Size = Geometry.GetLocalSize();
	if (Size.X < 1 || Size.Y < 1 || Page->IsWaiting()) return;
	Ticked = Clock.Get(FPlatformTime::Seconds());
	Page->Resize(FMath::RoundToFloat(Size.X), FMath::RoundToFloat(Size.Y), Geometry.Scale);
	TellAssets();
	Page->Tick(Ticked);
	SyncField();
	ReadCaret();
	if (bWantsKeys && !HasAnyUserFocusOrFocusedDescendants()) FSlateApplication::Get().SetKeyboardFocus(SharedThis(this), EFocusCause::SetDirectly);
	bWantsKeys = false;
	// The caret blinks while the keyboard is here.
	const bool bCaret = Field && Children.Num() && Children.GetChildAt(0)->HasAnyUserFocus() && FMath::Fmod(Page->Now - Page->Caret.Since, 1.) < .55;
	if (bCaret != Page->Caret.bShown) { Page->Caret.bShown = bCaret; bRepaint = true; }
	if (Page->TakeDirty()) bRepaint = true;
	if (Clock.IsSet()) GrantWishes(); else StayAwake();
}

void SESGPage::StayAwake()
{
	double Wait = Page->IsMoving() ? 0 : Page->NextTimer();
	if (Field && Children.Num() && Children.GetChildAt(0)->HasAnyUserFocus()) Wait = FMath::Min(Wait, .1); // the caret
	if (Wait < 3600) WakeIn(Wait);
}

void SESGPage::WakeIn(double Seconds)
{
	const TSharedPtr<FActiveTimerHandle> Set = Alarm.Pin();
	if (Set && AlarmAt <= Ticked + Seconds) return;
	if (Set) UnRegisterActiveTimer(Set.ToSharedRef());
	Alarm = RegisterActiveTimer((float)Seconds, FWidgetActiveTimerDelegate::CreateSP(this, &SESGPage::OnAwake));
	AlarmAt = Ticked + Seconds;
}

EActiveTimerReturnType SESGPage::OnAwake(double, float)
{
	Alarm.Reset();
	return EActiveTimerReturnType::Stop;
}

bool SESGPage::OnBetween(float)
{
	if (Clock.IsSet() || Page->IsWaiting()) return true;
	TellAssets();
	const double Now = FPlatformTime::Seconds();
	if (Now - Ticked > .5 && Page->NextTimer() < Now - Page->Now) Page->Tick(Now);
	GrantWishes();
	return true;
}

void SESGPage::FollowAssets()
{
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.OnFilesLoaded().AddSP(this, &SESGPage::AssetsChanged);
	// While the editor still looks for its assets, thousands of them come one by one. One word at the end is enough.
	const auto Other = [this, &Registry](const FAssetData&) { if (!Registry.IsLoadingAssets()) AssetsChanged(); };
	Registry.OnAssetAdded().AddSPLambda(this, Other);
	Registry.OnAssetRemoved().AddSPLambda(this, Other);
	Registry.OnAssetRenamed().AddSPLambda(this, [Other](const FAssetData& Asset, const FString&) { Other(Asset); });
	Registry.OnAssetUpdatedOnDisk().AddSPLambda(this, [this](const FAssetData& Asset)
	{
		// A page may name an asset with or without the object in its package.
		Art->Forget(GetTypeHash(Asset.PackageName.ToString()));
		Art->Forget(GetTypeHash(Asset.GetObjectPathString()));
		bRepaint = true;
		WakeIn(0);
	});
}

void SESGPage::TellAssets()
{
	if (!bAssets) return;
	bAssets = false;
	Page->Fire(*Page->Window, TEXT("assets"), false);
	if (!Clock.IsSet()) WakeIn(0);
}

void SESGPage::GrantWishes()
{
	const double Until = FPlatformTime::Seconds() + .03;
	while (Page->Wishes.Num() && FPlatformTime::Seconds() < Until)
	{
		const FPage::FWish Wish = Page->Wishes.Pop();
		TArray<FColor> Pixels;
		if (!Page->Outside.Picture || !Page->Outside.Picture(Wish.Asset, Wish.Size, Pixels)) Pixels.Init(FColor(255, 255, 255, 0), Wish.Size * Wish.Size);
		Art->Add(Wish.Key, Wish.Size, Wish.Size, Pixels);
		bRepaint = true;
		if (!Clock.IsSet()) WakeIn(0);
	}
}

int32 SESGPage::OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const
{
	if (!Page->Html || !Page->Html->Style) return Layer;
	if ((bRepaint || PaintedScale != Geometry.Scale) && !Page->IsWaiting())
	{
		const double Begin = FPlatformTime::Seconds();
		bRepaint = false;
		PaintedScale = Geometry.Scale;
		FPainter(*Page, &Canvas).Paint(Geometry.Scale);
		SESGPage* const Self = const_cast<SESGPage*>(this);
		++Self->Paints;
		Self->PaintTime += FPlatformTime::Seconds() - Begin;
	}
	Art->Upload();
	const FVector2f At(Geometry.GetAccumulatedRenderTransform().GetTranslation());
	Canvas.Submit(Out, Layer, FSlateRenderTransform(FVector2f(FMath::RoundToFloat(At.X), FMath::RoundToFloat(At.Y))));
	// The text box shows nothing. It is here for its clock and for input methods, which ask where it stands.
	FArrangedChildren Arranged(EVisibility::Visible);
	OnArrangeChildren(Geometry, Arranged);
	for (int32 I = 0; I < Arranged.Num(); ++I) Arranged[I].Widget->Paint(Args.WithNewParent(this), Arranged[I].Geometry, Cull, Out, Layer, Style, bEnabled);
	return Layer + 1;
}

// ---- the field that is typed in ----
// Its letters, the caret and what is chosen are drawn by the page like all others. A text box of Slate that nobody sees takes the keys,
// the clipboard and input methods, and decides where the caret is.
void SESGPage::OnArrangeChildren(const FGeometry& Geometry, FArrangedChildren& Arranged) const
{
	if (!Field || !Children.Num()) return;
	const FSlateRenderTransform T = Page->ToScreen(*Field);
	float A, B, C, D;
	T.GetMatrix().GetMatrix(A, B, C, D);
	const float Zoom = FMath::Max(.05f, FMath::Sqrt(FMath::Abs(A * D - B * C)));
	const FVector2f In(Field->Border[3] + Field->Padding[3], Field->Border[0] + Field->Padding[0]), Size(FMath::Max(1.f, Field->InnerWidth()), FMath::Max(1.f, Field->InnerHeight()));
	Arranged.AddWidget(Geometry.MakeChild(ConstCastSharedRef<SWidget>(Children.GetChildAt(0)), Size, FSlateLayoutTransform(Zoom, T.TransformPoint(In))));
}

void SESGPage::OnFieldText(const FText& Text)
{
	if (!Field || bWriting) return;
	Page->Type(*Field, Text.ToString().Replace(TEXT("\r\n"), TEXT("\n")));
	bRepaint = true;
}

int32 SESGPage::LetterOf(const FTextLocation& At) const
{
	int32 Letter = 0;
	for (int32 Left = At.GetLineIndex(); Left > 0; --Left)
	{
		const int32 End = Field->Value.Find(TEXT("\n"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Letter);
		if (End < 0) break;
		Letter = End + 1;
	}
	return Letter + FMath::Max(0, At.GetOffset());
}

FTextLocation SESGPage::LocationOf(int32 Letter) const
{
	int32 Row = 0, From = 0;
	if (Lines) for (int32 I = 0; I < Letter; ++I) if (Field->Value[I] == '\n') { ++Row; From = I + 1; }
	return FTextLocation(Row, Letter - From);
}

void SESGPage::Choose(int32 From, int32 To, bool bKeepWish)
{
	if (Line) Line->SelectText(LocationOf(From), LocationOf(To)); else if (Lines) Lines->SelectText(LocationOf(From), LocationOf(To));
	Page->SetCaret(From, To, bKeepWish);
	bRepaint = true;
}

void SESGPage::ReadCaret()
{
	if (!Field || !Line && !Lines) return;
	const FTextSelection Chosen = Line ? Line->GetSelection() : Lines->GetSelection();
	const int32 From = LetterOf(Chosen.LocationA), To = LetterOf(Chosen.LocationB);
	if (From == Page->Caret.From && To == Page->Caret.To) return;
	Page->SetCaret(From, To);
	bRepaint = true;
}

void SESGPage::SyncField()
{
	static const FStr* const Type = FStr::Intern(TEXT("type"));
	static const FStr* const Area = FStr::Intern(TEXT("textarea"));
	FElement* const Now = Page->Active && Page->Active->IsField() && !Page->Active->Attr(Type) && Page->Active->Style ? Page->Active.Get() : nullptr;
	FSlateApplication& App = FSlateApplication::Get();
	if (Field != Now)
	{
		const bool bHad = Children.Num() && Children.GetChildAt(0)->HasAnyUserFocusOrFocusedDescendants();
		bWriting = true; // leaving the box must not write into the page again
		Children.Empty();
		Line.Reset();
		Lines.Reset();
		Field = Now;
		bWriting = bChoosing = false;
		bRepaint = true;
		if (!Now) { if (bHad) App.SetKeyboardFocus(SharedThis(this), EFocusCause::SetDirectly); Page->bSelectAll = false; return; }
		const FText Text = FText::FromString(Now->Value);
		if (Now->Tag == Area)
		{
			SAssignNew(Lines, SMultiLineEditableText).Text(Text).AutoWrapText(false).AllowMultiLine(true).ClearKeyboardFocusOnCommit(false).OnTextChanged(this, &SESGPage::OnFieldText).OnKeyDownHandler(this, &SESGPage::OnFieldKey);
			Children.Add(Lines.ToSharedRef());
		}
		else
		{
			SAssignNew(Line, SEditableText).Text(Text).SelectAllTextWhenFocused(false).RevertTextOnEscape(false).ClearKeyboardFocusOnCommit(false).SelectAllTextOnCommit(false).OnTextChanged(this, &SESGPage::OnFieldText).OnKeyDownHandler(this, &SESGPage::OnFieldKey);
			Children.Add(Line.ToSharedRef());
		}
		const TSharedRef<SWidget> Box = Children.GetChildAt(0);
		Box->SetVisibility(EVisibility::HitTestInvisible);
		Box->SetRenderOpacity(0);
		if (HasAnyUserFocusOrFocusedDescendants() || bHad) App.SetKeyboardFocus(Box, EFocusCause::SetDirectly);
		const FIntPoint Was = Now->Left.X < 0 ? FIntPoint(Now->Value.Len(), Now->Value.Len()) : Now->Left;
		Choose(Was.X, Was.Y);
	}
	if (!Field) return;
	// The script can put another text into the field.
	const FString Text = Line ? Line->GetText().ToString() : Lines->GetText().ToString().Replace(TEXT("\r\n"), TEXT("\n"));
	if (!Text.Equals(Field->Value, ESearchCase::CaseSensitive))
	{
		bWriting = true;
		if (Line) Line->SetText(FText::FromString(Field->Value)); else Lines->SetText(FText::FromString(Field->Value));
		bWriting = false;
	}
	if (Page->bSelectAll)
	{
		Page->bSelectAll = false;
		Choose(0, Field->Value.Len());
	}
}

FReply SESGPage::OnFieldKey(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FString Key = KeyName(Event);
	const FHeld Held = HeldOf(Event);
	const TRef<FElement> Was = Field;
	const bool bUsed = Page->KeyDown(Key, Held, Event.IsRepeat());
	Page->Update();
	SyncField();
	bRepaint = true;
	if (bUsed || Field != Was || !Field) return FReply::Handled();
	// Up, down and the ends of a line follow the lines as the page has them.
	const int32 At = Page->Caret.To, Rows = FMath::Max(1, FMath::FloorToInt(Field->InnerHeight() / Field->Style->LineHeight(Page->Fonts)) - 1);
	int32 To = INDEX_NONE, Way = 0;
	if (Held.bAlt) return FReply::Unhandled();
	if (Key == TEXT("Home")) To = Held.bCtrl ? 0 : Page->LineEnd(*Field, At, false);
	else if (Key == TEXT("End")) To = Held.bCtrl ? Field->Value.Len() : Page->LineEnd(*Field, At, true);
	else if (!Held.bCtrl) Way = Key == TEXT("ArrowUp") ? -1 : Key == TEXT("ArrowDown") ? 1 : Key == TEXT("PageUp") ? -Rows : Key == TEXT("PageDown") ? Rows : 0;
	if (Way) To = Page->LetterBeside(*Field, At, Way);
	if (To == INDEX_NONE) return FReply::Unhandled();
	Choose(Held.bShift ? Page->Caret.From : To, To, Way != 0);
	return FReply::Handled();
}

// ---- focus ----
FReply SESGPage::Focused(FReply Reply) const
{
	const TSharedRef<SWidget> To = Children.Num() ? ConstCastSharedRef<SWidget>(Children.GetChildAt(0)) : ConstCastSharedRef<SWidget>(AsShared());
	return Reply.SetUserFocus(To, EFocusCause::Mouse);
}

FReply SESGPage::OnFocusReceived(const FGeometry& Geometry, const FFocusEvent& Event)
{
	return Children.Num() ? FReply::Handled().SetUserFocus(Children.GetChildAt(0), Event.GetCause()) : FReply::Handled();
}

void SESGPage::OnFocusLost(const FFocusEvent& Event) {}

// ---- pointer ----
static int32 ButtonOf(const FPointerEvent& Event)
{
	return Event.GetEffectingButton() == EKeys::RightMouseButton ? 2 : Event.GetEffectingButton() == EKeys::MiddleMouseButton ? 1 : 0;
}

int32 SESGPage::LetterUnder(FVector2f At) const
{
	return Page->LetterAt(*Field, Page->ToScreen(*Field).Inverse().TransformPoint(At));
}

FReply SESGPage::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	const FVector2f At = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	const int32 Button = ButtonOf(Event);
	Page->PointerMove(At, HeldOf(Event));
	if (Button == 0)
	{
		bool bDown = true;
		if (FElement* Of = Page->BarAt(At, bDown))
		{
			Grab.Of = Of;
			Grab.bDown = bDown;
			Grab.At = bDown ? At.Y : At.X;
			Grab.From = bDown ? Of->ScrollY : Of->ScrollX;
			return FReply::Handled().CaptureMouse(SharedThis(this));
		}
	}
	Page->PointerDown(Button, HeldOf(Event));
	Page->Update();
	const bool bAll = Page->bSelectAll;
	SyncField();
	bRepaint = true;
	if (Field && Page->ElementAt(At) == Field)
	{
		const int32 Letter = LetterUnder(At), From = FMath::Min(Page->Caret.From, Page->Caret.To), To = FMath::Max(Page->Caret.From, Page->Caret.To);
		// One press puts the caret there, a second one chooses the word and a third one the line.
		Presses = Button == 0 && Page->Now - Pressed < .5 && (PressedAt - At).SizeSquared() < 16 ? Presses % 3 + 1 : 1;
		Pressed = Page->Now;
		PressedAt = At;
		if (Button == 0 && Presses == 2) { const TPair<int32, int32> Word = Page->WordAt(*Field, Letter); Choose(Word.Key, Word.Value); }
		else if (Button == 0 && Presses == 3) Choose(Page->LineEnd(*Field, Letter, false), Page->LineEnd(*Field, Letter, true));
		else if (Button == 0 && !bAll) { Choose(Event.IsShiftDown() ? Page->Caret.From : Letter, Letter); bChoosing = true; }
		else if (Button == 2 && (Letter < From || Letter > To)) Choose(Letter, Letter);
	}
	return Focused(FReply::Handled()).CaptureMouse(SharedThis(this));
}

FReply SESGPage::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	const FReply Reply = HasMouseCapture() && FSlateApplication::Get().GetPressedMouseButtons().Num() == 0 ? FReply::Handled().ReleaseMouseCapture() : FReply::Handled();
	if (Grab.Of) { Grab.Of.Reset(); return Reply; }
	bChoosing = false;
	const FVector2f At = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	Page->PointerMove(At, HeldOf(Event));
	Page->PointerUp(ButtonOf(Event), HeldOf(Event));
	SyncField();
	bRepaint = true;
	if (ButtonOf(Event) == 2 && Field && Children.Num() && Page->ElementAt(At) == Field)
	{
		// The menu for cut, copy and paste is that of the text box.
		FArrangedChildren Arranged(EVisibility::Visible);
		OnArrangeChildren(Geometry, Arranged);
		if (Arranged.Num()) Children.GetChildAt(0)->OnMouseButtonUp(Arranged[0].Geometry, Event);
	}
	return Reply;
}

FReply SESGPage::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	const FVector2f At = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	if (Grab.Of)
	{
		FElement& E = *Grab.Of;
		const float Room = Grab.bDown ? E.ViewHeight() : E.ViewWidth(), Span = Grab.bDown ? E.SpanH : E.SpanW, Long = FMath::Max(20.f, Room * Room / Span);
		const float To = Grab.From + ((Grab.bDown ? At.Y : At.X) - Grab.At) * (Span - Room) / FMath::Max(1.f, Room - Long);
		Page->ScrollBy(E, Grab.bDown ? 0 : To - E.ScrollX, Grab.bDown ? To - E.ScrollY : 0);
		return FReply::Handled();
	}
	Page->PointerMove(At, HeldOf(Event));
	if (bChoosing && Field) Choose(Page->Caret.From, LetterUnder(At));
	return FReply::Handled();
}

void SESGPage::OnMouseLeave(const FPointerEvent& Event)
{
	if (!HasMouseCapture()) Page->PointerLeave();
}

void SESGPage::OnMouseCaptureLost(const FCaptureLostEvent& Event)
{
	Grab.Of.Reset();
	bChoosing = false;
	Page->PointerCancel();
}

FReply SESGPage::OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event)
{
	Page->PointerMove(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()), HeldOf(Event));
	return Page->Wheel(Event.GetWheelDelta(), HeldOf(Event)) ? FReply::Handled() : FReply::Unhandled();
}

FCursorReply SESGPage::OnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) const
{
	switch (Page->Cursor)
	{
	case ECursor::Pointer: return FCursorReply::Cursor(EMouseCursor::Hand);
	case ECursor::Grab: return FCursorReply::Cursor(EMouseCursor::GrabHand);
	case ECursor::Grabbing: return FCursorReply::Cursor(EMouseCursor::GrabHandClosed);
	case ECursor::Text: return FCursorReply::Cursor(EMouseCursor::TextEditBeam);
	case ECursor::Crosshair: return FCursorReply::Cursor(EMouseCursor::Crosshairs);
	case ECursor::Move: return FCursorReply::Cursor(EMouseCursor::CardinalCross);
	case ECursor::ResizeX: return FCursorReply::Cursor(EMouseCursor::ResizeLeftRight);
	case ECursor::ResizeY: return FCursorReply::Cursor(EMouseCursor::ResizeUpDown);
	case ECursor::ResizeBoth: return FCursorReply::Cursor(EMouseCursor::ResizeSouthEast);
	default: return FCursorReply::Cursor(EMouseCursor::Default);
	}
}

// ---- keys ----
FString SESGPage::KeyName(const FKeyEvent& Event)
{
	static const TMap<FKey, const TCHAR*> Names = {{EKeys::Enter, TEXT("Enter")}, {EKeys::Escape, TEXT("Escape")}, {EKeys::BackSpace, TEXT("Backspace")}, {EKeys::Delete, TEXT("Delete")}, {EKeys::Tab, TEXT("Tab")}, {EKeys::SpaceBar, TEXT(" ")},
		{EKeys::Left, TEXT("ArrowLeft")}, {EKeys::Right, TEXT("ArrowRight")}, {EKeys::Up, TEXT("ArrowUp")}, {EKeys::Down, TEXT("ArrowDown")}, {EKeys::Home, TEXT("Home")}, {EKeys::End, TEXT("End")}, {EKeys::PageUp, TEXT("PageUp")}, {EKeys::PageDown, TEXT("PageDown")},
		{EKeys::LeftShift, TEXT("Shift")}, {EKeys::RightShift, TEXT("Shift")}, {EKeys::LeftControl, TEXT("Control")}, {EKeys::RightControl, TEXT("Control")}, {EKeys::LeftAlt, TEXT("Alt")}, {EKeys::RightAlt, TEXT("Alt")}, {EKeys::F1, TEXT("F1")}, {EKeys::F2, TEXT("F2")}};
	if (const TCHAR* const* Name = Names.Find(Event.GetKey())) return *Name;
	const TCHAR C = (TCHAR)Event.GetCharacter();
	if (!C) return Event.GetKey().ToString();
	return FString::Chr(Event.IsShiftDown() ? FChar::ToUpper(C) : FChar::ToLower(C));
}

FReply SESGPage::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	const FString Key = KeyName(Event);
	// A letter comes again as a character, after whatever the keyboard makes of it. Until then nobody else takes the key.
	if (Key.Len() == 1 && Key != TEXT(" ") && !Event.IsControlDown() && !Event.IsCommandDown() && !Event.IsAltDown()) return FReply::Handled();
	const bool bUsed = Page->KeyDown(Key, HeldOf(Event), Event.IsRepeat());
	SyncField();
	bRepaint = true;
	return bUsed ? FReply::Handled() : FReply::Unhandled();
}

FReply SESGPage::OnKeyChar(const FGeometry& Geometry, const FCharacterEvent& Event)
{
	const TCHAR C = Event.GetCharacter();
	if (C <= ' ' || C == 127 || Event.IsControlDown() || Event.IsAltDown()) return FReply::Unhandled();
	const bool bUsed = Page->KeyDown(FString::Chr(C), HeldOf(Event), Event.IsRepeat());
	SyncField();
	bRepaint = true;
	return bUsed ? FReply::Handled() : FReply::Unhandled();
}

FReply SESGPage::OnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event)
{
	Page->KeyUp(KeyName(Event), HeldOf(Event));
	return FReply::Unhandled();
}

// ---- files ----
FReply SESGPage::OnDragOver(const FGeometry& Geometry, const FDragDropEvent& Event)
{
	const TSharedPtr<FExternalDragOperation> Files = Event.GetOperationAs<FExternalDragOperation>();
	return Files && Files->HasFiles() ? FReply::Handled() : FReply::Unhandled();
}

FReply SESGPage::OnDrop(const FGeometry& Geometry, const FDragDropEvent& Event)
{
	const TSharedPtr<FExternalDragOperation> Files = Event.GetOperationAs<FExternalDragOperation>();
	if (!Files || !Files->HasFiles()) return FReply::Unhandled();
	Page->DropFile(Files->GetFiles()[0], Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()));
	return FReply::Handled();
}
