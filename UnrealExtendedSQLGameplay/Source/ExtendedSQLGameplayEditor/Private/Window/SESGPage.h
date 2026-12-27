// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "../Dom/ESGPainter.h"
#include "Containers/Ticker.h"
#include "Framework/Text/TextLayout.h"
#include "Layout/Children.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SPanel.h"

class SEditableText;
class SMultiLineEditableText;

/** The page of the gameplay editor as one Slate widget. */
class SESGPage : public SPanel
{
public:
	SLATE_BEGIN_ARGS(SESGPage) {}
	SLATE_END_ARGS()

	SESGPage();
	virtual ~SESGPage() override;
	void Construct(const FArguments& Args, const TSharedRef<ESG::Page::FPage>& InPage);

	ESG::Page::FPage& GetPage() const { return *Page; }
	/** Whether everything has come to rest: nothing moves and nothing waits. */
	bool IsQuiet() const;
	/** Whether the page has asked Slate to draw again although nobody touches anything. */
	bool IsAwake() const { return Alarm.IsValid(); }
	/** The keyboard goes to the page as soon as it lies in a window. */
	void TakeKeys() { bWantsKeys = true; }
	/** Shows what becomes of the project's assets. When the editor starts, the tab is there sooner than they are. */
	void FollowAssets();
	/** The project has other assets than before. */
	void AssetsChanged() { bAssets = true; }
	/** For pictures of the page: the time that it lives in. */
	TOptional<double> Clock;
	int32 Paints = 0;
	double PaintTime = 0;

	virtual void Tick(const FGeometry& Geometry, const double Time, const float Delta) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float Scale) const override { return FVector2D(960, 600); }
	virtual void OnArrangeChildren(const FGeometry& Geometry, FArrangedChildren& Arranged) const override;
	virtual FChildren* GetChildren() override { return &Children; }

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnFocusReceived(const FGeometry& Geometry, const FFocusEvent& Event) override;
	virtual void OnFocusLost(const FFocusEvent& Event) override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event) override { return OnMouseButtonDown(Geometry, Event); }
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void OnMouseLeave(const FPointerEvent& Event) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& Event) override;
	virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply OnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply OnKeyChar(const FGeometry& Geometry, const FCharacterEvent& Event) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) const override;
	virtual FReply OnDragOver(const FGeometry& Geometry, const FDragDropEvent& Event) override;
	virtual FReply OnDrop(const FGeometry& Geometry, const FDragDropEvent& Event) override;

private:
	using FElement = ESG::Page::FElement;
	/** Slate rests while nobody touches anything. This wakes it for what moves on the page and for the next timer. */
	void StayAwake();
	EActiveTimerReturnType OnAwake(double Time, float Delta);
	void WakeIn(double Seconds);
	/** Runs between two frames. A tab behind another one is not drawn, but its timers go on. A draft is kept there too. */
	bool OnBetween(float Delta);
	/** Loads some of the thumbnails that the last picture of the page missed. */
	void GrantWishes();
	/** Lets the page ask again which assets there are. */
	void TellAssets();
	/** Gives the field with the focus a text box of Slate, or takes it away. */
	void SyncField();
	/** Takes over where the caret stands in the text box. */
	void ReadCaret();
	void Choose(int32 From, int32 To, bool bKeepWish = false);
	int32 LetterOf(const FTextLocation& At) const;
	FTextLocation LocationOf(int32 Letter) const;
	int32 LetterUnder(FVector2f At) const;
	FReply Focused(FReply Reply) const;
	FReply OnFieldKey(const FGeometry& Geometry, const FKeyEvent& Event);
	void OnFieldText(const FText& Text);
	static FString KeyName(const FKeyEvent& Event);
	static ESG::Page::FHeld HeldOf(const FInputEvent& Event) { return {Event.IsShiftDown(), Event.IsControlDown() || Event.IsCommandDown(), Event.IsAltDown()}; }

	TSharedPtr<ESG::Page::FPage> Page;
	TWeakPtr<FActiveTimerHandle> Alarm;
	double AlarmAt = 0, Ticked = 0;
	FTSTicker::FDelegateHandle Between;
	TSharedPtr<ESG::Page::FSheetOfArt> Art;
	mutable ESG::Page::FPageCanvas Canvas;
	mutable bool bRepaint = true;
	mutable float PaintedScale = 0;
	TSlotlessChildren<SWidget> Children;
	TSharedPtr<SEditableText> Line;
	TSharedPtr<SMultiLineEditableText> Lines;
	ESG::Page::TRef<FElement> Field;
	bool bWriting = false, bWantsKeys = false, bAssets = false;
	/** Whether the pointer is choosing text, and how often it was pressed at one place. */
	bool bChoosing = false;
	int32 Presses = 0;
	double Pressed = 0;
	FVector2f PressedAt = FVector2f::ZeroVector;
	struct FGrab { ESG::Page::TRef<FElement> Of; bool bDown = true; float At = 0, From = 0; } Grab;
};
