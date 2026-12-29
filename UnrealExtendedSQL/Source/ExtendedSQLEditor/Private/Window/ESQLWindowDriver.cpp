// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLWindowDriver.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLToolHost.h"
#include "ESQLWindowPan.h"
#include "ESQLWindowStyle.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "ImageUtils.h"
#include "Input/HittestGrid.h"
#include "Misc/FileHelper.h"
#include "Rendering/DrawElements.h"
#include "Slate/WidgetRenderer.h"
#include "TextureResource.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SVirtualWindow.h"
#include "Widgets/Text/SMultiLineEditableText.h"

namespace ESQL::Window
{
FProjectCopy::FProjectCopy(const FString& From)
	: Root(FPaths::Combine(FPlatformProcess::UserTempDir(), TEXT("ESQL-Window-") + FGuid::NewGuid().ToString()))
{
	Work = Root / TEXT("Work");
	if (From.IsEmpty())
	{
		Source = Root / TEXT("Database/game_data");
		const auto Request = MakeShared<FJsonObject>();
		Request->SetStringField(TEXT("profile"), TEXT("game_data"));
		Request->SetStringField(TEXT("table"), TEXT("items"));
		Request->SetBoolField(TEXT("durable"), true);
		Request->SetBoolField(TEXT("preview"), false);
		TSharedPtr<FJsonObject> Reply;
		FString Error;
		if (!Bench().Run(TEXT("setup_project"), Request, Reply, Error))
		{
			UE_LOG(LogTemp, Error, TEXT("Could not create an empty SQL project: %s"), *Error);
		}
		return;
	}
	const FString Folder = FPaths::ConvertRelativePathToFull(From);
	Source = Root / FPaths::GetCleanFilename(Folder);
	auto& Files = FPlatformFileManager::Get().GetPlatformFile();
	if (!Files.CreateDirectoryTree(*Source) || !Files.CopyDirectoryTree(*Source, *Folder, true)) UE_LOG(LogTemp, Error, TEXT("Could not copy %s"), *Folder);
}

FProjectCopy::~FProjectCopy() { IFileManager::Get().DeleteDirectory(*Root, false, true); }

FString FProjectCopy::Read(const FString& Relative) const
{
	FString Text;
	FFileHelper::LoadFileToString(Text, *(Source / Relative));
	return Text;
}

bool FProjectCopy::Write(const FString& Relative, const FString& Text) const
{
	return FFileHelper::SaveStringToFile(Text, *(Source / Relative), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

FDriver::FDriver(const FOptions& Options, FIntPoint InSize) : Size(InSize) { Open(Options); }

FDriver::FDriver(const FProjectCopy& Project, FIntPoint InSize) : Size(InSize) { Open(Quiet(Project.Bench())); }

FOptions FDriver::Quiet(const FESQLWorkbench& Bench)
{
	FOptions Options;
	Options.Bench = Bench;
	// A test that needs an answer sets it on Window().Outside.
	Options.Outside.PickFolder = [](const FString&, const FString&, FString&) { return false; };
	Options.Outside.PickFile = [](const FString&, const FString&, const FString&, FString&) { return false; };
	Options.Outside.SaveFile = [](const FString&, const FString&, const FString&, const FString&, FString&) { return false; };
	Options.Outside.Launch = [](const FString&) { return true; };
	Options.Outside.Explore = [](const FString&) {};
	Options.Outside.PickTable = []() -> UDataTable* { return nullptr; };
	Options.Outside.SaveTable = [](const FString&, FString&) { return false; };
	// A clipboard of its own. The real one belongs to whoever sits at this PC.
	const auto Board = MakeShared<FString>();
	Options.Outside.Clipboard = [Board] { return *Board; };
	Options.Outside.Copy = [Board](const FString& Text) { *Board = Text; };
	Options.Outside.OpenGraphs = [] { return TArray<UEdGraph*>(); };
	Options.Outside.ShowNode = [](const UObject&) {};
	return Options;
}

void FDriver::Open(const FOptions& Options)
{
	Time = FSlateApplication::Get().GetCurrentTime();
	Content = MakeWindow(Options);
	Shown = WindowOf(Content.ToSharedRef());
	Surface = SNew(SVirtualWindow).Size(FVector2D(Size));
	Surface->SetIsFocusable(true);
	Surface->SetContent(Content.ToSharedRef());
	FSlateApplication::Get().RegisterVirtualWindow(Surface.ToSharedRef());
	MakeTarget();
	Resize(Size);
	FSlateApplication::Get().SetKeyboardFocus(Content, EFocusCause::SetDirectly);
	Settle();
}

void FDriver::Reopen()
{
	FOptions Options = Quiet(Shown->Bench);
	Options.Memory = Shown->Kept();
	FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
	Surface->SetContent(None());
	Shown.Reset();
	Content = MakeWindow(Options);
	Shown = WindowOf(Content.ToSharedRef());
	Surface->SetContent(Content.ToSharedRef());
	FSlateApplication::Get().SetKeyboardFocus(Content, EFocusCause::SetDirectly);
	Settle();
}

FDriver::~FDriver()
{
	auto& App = FSlateApplication::Get();
	App.DismissAllMenus();
	App.ClearKeyboardFocus(EFocusCause::SetDirectly);
	App.ReleaseAllPointerCapture();
	Surface->SetContent(None());
	App.UnregisterVirtualWindow(Surface.ToSharedRef());
	Renderer.Reset();
	Target.Reset();
}

void FDriver::MakeTarget()
{
	if (!FApp::CanEverRender()) return;
	if (!Renderer) Renderer = MakeShared<FWidgetRenderer>(true, true);
	// The shader writes screen colours, as it does for a window. A target that converts them again would be too bright.
	auto* Fresh = NewObject<UTextureRenderTarget2D>();
	Fresh->SRGB = false;
	Fresh->TargetGamma = 1;
	Fresh->InitCustomFormat(Size.X, Size.Y, PF_B8G8R8A8, true);
	Fresh->UpdateResourceImmediate(true);
	Target.Reset(Fresh);
}

void FDriver::Resize(FIntPoint NewSize)
{
	const bool bNew = Size != NewSize;
	Size = NewSize;
	if (bNew) MakeTarget();
	Surface->Resize(FVector2D(Size));
	Settle();
}

/** How long the editor could not answer. Under a sign of work this is expected. */
struct FDriver::FStall
{
	explicit FStall(FDriver& InDriver) : Driver(InDriver), bBusy(InDriver.Shown->IsBusy()), Begin(FPlatformTime::Seconds()) {}
	~FStall() { if (!bBusy) Driver.Longest = FMath::Max(Driver.Longest, FPlatformTime::Seconds() - Begin); }
	FDriver& Driver;
	const bool bBusy;
	const double Begin;
};

void FDriver::Frame(int32 Count)
{
	const FGeometry Geometry = FGeometry::MakeRoot(FVector2f(Size), FSlateLayoutTransform());
	const FSlateRect Clip(0, 0, Size.X, Size.Y);
	for (int32 I = 0; I < Count; ++I)
	{
		const FStall Watch(*this);
		constexpr float Delta = 1.f / 30;
		Time += Delta;
		auto& Grid = Surface->GetHittestGrid();
		const FPaintArgs Args(nullptr, Grid, FVector2f::ZeroVector, Time, Delta);
		if (Renderer && Target.IsValid())
		{
			Renderer->DrawWindow(Args, Target.Get(), Surface.ToSharedRef(), Geometry, Clip, Delta, false);
			continue;
		}
		Surface->SlatePrepass(1);
		Grid.SetHittestArea(FVector2f::ZeroVector, FVector2f(Size));
		Grid.Clear();
		FSlateWindowElementList Elements(Surface);
		Surface->Paint(Args, Geometry, Clip, Elements, 0, FWidgetStyle(), true);
	}
}

void FDriver::Settle()
{
	Frame(4); // Wrapped texts know their height after one frame, the boxes around them after the next ones.
	for (const double End = FPlatformTime::Seconds() + Patience; (Shown->IsBusy() || Shown->IsWaiting()) && FPlatformTime::Seconds() < End;)
	{
		if (Shown->IsWaiting()) FPlatformProcess::Sleep(.002f);
		Frame();
	}
	Frame(2);
}

TSharedPtr<FControl> FDriver::Find(const FString& Id) const
{
	if (const auto Control = Shown->Find(Id)) return Control;
	// The control can lie in a long list, outside the visible lines.
	TSharedPtr<FControl> Found;
	Walk(Content.ToSharedRef(), [&](const FWidget& Widget)
	{
		if (Found || !Widget->GetVisibility().IsVisible()) return false;
		if (Shown->HasModal() && Widget->GetMetaData<FHosted>()) return true;
		const auto Virtual = Widget->GetMetaData<FVirtual>();
		if (!Virtual) return true;
		for (int32 I = 0; I < Virtual->Count() && !Found; ++I)
		{
			const FWidget Line = Virtual->Make(I);
			if (!FindControl(Line, Id)) continue;
			// A list below the visible part of its page makes no lines at all. Sideways nothing moves, or a wide table goes to its end.
			for (TSharedPtr<SWidget> At = Widget->GetParentWidget(); At; At = At->GetParentWidget())
				if (At->GetType() == TEXT("SScrollBox") && StaticCastSharedPtr<SScrollBox>(At)->GetOrientation() == Orient_Vertical)
					StaticCastSharedPtr<SScrollBox>(At)->ScrollDescendantIntoView(Widget, false);
			const_cast<FDriver*>(this)->Frame(3);
			Virtual->Reveal(I);
			const_cast<FDriver*>(this)->Frame(3);
			Found = Shown->Find(Id);
		}
		return false;
	});
	return Found;
}

TSharedPtr<FControl> FDriver::Need(const FString& Id, bool bUsable)
{
	Problem.Reset();
	const auto Control = Find(Id);
	if (!Control || !Control->Widget.IsValid()) { Problem = TEXT("No control ") + Id; return nullptr; }
	if (bUsable && Control->IsDisabled()) { Problem = Id + TEXT(" is disabled"); return nullptr; }
	return Control;
}

bool FDriver::IsDisabled(const FString& Id) const { const auto Control = Find(Id); return Control && Control->IsDisabled(); }
FString FDriver::Value(const FString& Id) const { const auto Control = Find(Id); return Control && Control->Get ? Control->Get() : FString(); }
FString FDriver::Label(const FString& Id) const { const auto Control = Find(Id); return Control ? Control->Label : FString(); }

FString FDriver::Words(const FString& Area) const
{
	FString Result;
	Walk(Content.ToSharedRef(), [&](const FWidget& Widget)
	{
		const auto Part = Widget->GetMetaData<FArea>();
		if (!Part || Part->Name != Area) return true;
		Result += Window::Words(Widget);
		return false;
	});
	return Result;
}

FString FDriver::Focused() const
{
	for (TSharedPtr<SWidget> At = FSlateApplication::Get().GetKeyboardFocusedWidget(); At; At = At->GetParentWidget())
		if (const auto Control = At->GetMetaData<FControl>()) return Control->Id;
	return {};
}

bool FDriver::Aim(TSharedRef<SWidget>& Widget, FVector2f& Point)
{
	// The middle of what is to be seen. A long row goes on behind the edge of its table.
	const auto Middle = [&Widget]
	{
		FSlateRect Seen = Widget->GetPaintSpaceGeometry().GetRenderBoundingRect();
		for (TSharedPtr<SWidget> At = Widget->GetParentWidget(); At; At = At->GetParentWidget())
			if (At->GetClipping() == EWidgetClipping::ClipToBounds || At->GetClipping() == EWidgetClipping::ClipToBoundsAlways)
			{
				bool bOverlap = false;
				const FSlateRect Both = Seen.IntersectionWith(At->GetPaintSpaceGeometry().GetRenderBoundingRect(), bOverlap);
				if (bOverlap) Seen = Both;
			}
		return Seen.GetCenter();
	};
	const auto Control = Widget->GetMetaData<FControl>();
	// First sideways. A cell beyond the edge is hit nowhere, however far its list is scrolled down.
	// An opened list lies over the page and not in the boxes around its select box.
	bool bMoved = false;
	for (TSharedPtr<SWidget> At = Widget->GetParentWidget(); At && At->GetType() != TEXT("SMenuAnchor"); At = At->GetParentWidget())
	{
		if (At->GetType() != TEXT("SScrollBox") || StaticCastSharedPtr<SScrollBox>(At)->GetOrientation() != Orient_Horizontal) continue;
		// A row that is wider than its table is in view already, as for the browser's scrollIntoView. A cell beyond the edge was
		// never painted, so it only has the size that it wants.
		if (FMath::Max<float>(Widget->GetPaintSpaceGeometry().GetLocalSize().X, Widget->GetDesiredSize().X) >= At->GetPaintSpaceGeometry().GetLocalSize().X) continue;
		StaticCastSharedPtr<SScrollBox>(At)->ScrollDescendantIntoView(Widget, false);
		bMoved = true;
	}
	if (bMoved) Frame(3);
	for (TSharedPtr<SWidget> At = Widget->GetParentWidget(); At; At = At->GetParentWidget())
	{
		if (At->GetType() == TEXT("SScrollBox") && StaticCastSharedPtr<SScrollBox>(At)->GetOrientation() == Orient_Vertical)
			StaticCastSharedPtr<SScrollBox>(At)->ScrollDescendantIntoView(Widget, false);
		if (At->GetType() == TEXT("SPan")) StaticCastSharedPtr<SPan>(At)->Reveal(Widget);
		// A line of a long list can exist and still lie below its edge.
		// The sheet of a canvas makes its nodes late too. It has no place of its own, because the pan around it scrolls.
		const auto Virtual = At->GetMetaData<FVirtual>();
		const auto Kept = At->GetMetaData<FKept>();
		if (!Virtual || !Kept || !Control || Control->Id.IsEmpty()) continue;
		// For Slate a line that is half hidden is in view already, and one that has left the view keeps its last place.
		// So only a hit counts. Start with the line at the top and go on by a part of a line at a time.
		const auto Hit = [&]
		{
			auto Hits = Surface->GetHittestGrid().GetBubblePath(FVector2f(Middle()), 0, false, FSlateApplication::CursorUserIndex);
			const FWidgetPath Path(Hits);
			for (int32 I = 0; I < Path.Widgets.Num(); ++I)
				if (const auto Found = Path.Widgets[I].Widget->GetMetaData<FControl>(); Found && Found->Id == Control->Id) return true;
			return false;
		};
		for (int32 Try = 0; Try < 40 && !Hit(); ++Try)
		{
			float Offset = FCString::Atof(*Kept->Save()) + .2f;
			for (int32 I = 0; Try == 0 && I < Virtual->Count(); ++I) if (FindControl(Virtual->Make(I), Control->Id)) { Offset = I; break; }
			Kept->Load(LexToString(Offset));
			Frame(3);
			if (const auto Fresh = Shown->Find(Control->Id); Fresh && Fresh->Widget.IsValid()) Widget = Fresh->Widget.Pin().ToSharedRef();
		}
		break;
	}
	// Lines of different heights need some frames until the list stands still.
	Frame(3);
	Point = FVector2f(Middle());
	for (int32 I = 0; I < 20; ++I)
	{
		Frame();
		const FVector2f Now(Middle());
		if (Now.Equals(Point, .1f)) break;
		Point = Now;
	}
	return Widget->GetPaintSpaceGeometry().GetLocalSize().X > 0;
}

void FDriver::MoveTo(FVector2f Point, const TSet<FKey>& Held)
{
	const FPointerEvent Event(FSlateApplication::CursorUserIndex, FSlateApplication::CursorPointerIndex, Point, Pointer, Held, EKeys::Invalid, 0, FModifierKeysState());
	auto Path = Surface->GetHittestGrid().GetBubblePath(Point, 0, false, FSlateApplication::CursorUserIndex);
	FSlateApplication::Get().RoutePointerMoveEvent(FWidgetPath(Path), Event, false);
	Pointer = Point;
	Frame();
}

bool FDriver::Press(const TSharedRef<SWidget>& Wanted, const FKey& Button, bool bDouble)
{
	TSharedRef<SWidget> Widget = Wanted;
	FVector2f Point;
	if (!Aim(Widget, Point)) { Problem = TEXT("The control has no size"); return false; }
	auto& App = FSlateApplication::Get();
	MoveTo(Point, {});
	auto Hits = Surface->GetHittestGrid().GetBubblePath(Point, 0, false, FSlateApplication::CursorUserIndex);
	const FWidgetPath Path(Hits);
	bool bHit = false;
	const auto Wants = Widget->GetMetaData<FControl>();
	for (int32 I = 0; I < Path.Widgets.Num(); ++I)
	{
		// A long list makes its rows again while it scrolls. The control under the pointer then has the same name and is another widget.
		const auto Found = Path.Widgets[I].Widget->GetMetaData<FControl>();
		bHit |= Path.Widgets[I].Widget == Widget || (Wants && Found && !Wants->Id.IsEmpty() && Found->Id == Wants->Id);
	}
	if (!bHit)
	{
		const FSlateRect Box = Widget->GetPaintSpaceGeometry().GetLayoutBoundingRect();
		Problem = FString::Printf(TEXT("Something lies over the control at %.0f, %.0f (%.0f to %.0f): "), Point.X, Point.Y, Box.Top, Box.Bottom) + (Path.Widgets.Num() ? Path.Widgets.Last().Widget->ToString() : FString(TEXT("nothing")));
		return false;
	}
	const TSet<FKey> Held = {Button};
	const FModifierKeysState None;
	const FPointerEvent Down(FSlateApplication::CursorUserIndex, FSlateApplication::CursorPointerIndex, Point, Point, Held, Button, 0, None);
	const FPointerEvent Up(FSlateApplication::CursorUserIndex, FSlateApplication::CursorPointerIndex, Point, Point, TSet<FKey>(), Button, 0, None);
	const auto Send = [&](bool bSecond)
	{
		const FStall Watch(*this);
		auto Now = Surface->GetHittestGrid().GetBubblePath(Point, 0, false, FSlateApplication::CursorUserIndex);
		if (bSecond) App.RoutePointerDoubleClickEvent(FWidgetPath(Now), Down);
		else App.RoutePointerDownEvent(FWidgetPath(Now), Down);
		Frame();
		Now = Surface->GetHittestGrid().GetBubblePath(Point, 0, false, FSlateApplication::CursorUserIndex);
		App.RoutePointerUpEvent(FWidgetPath(Now), Up);
	};
	Send(false);
	if (bDouble) { Frame(2); Send(true); }
	Settle();
	return true;
}

bool FDriver::Click(const FString& Id, bool bDouble)
{
	const auto Control = Need(Id);
	return Control && Press(Control->Widget.Pin().ToSharedRef(), EKeys::LeftMouseButton, bDouble);
}

bool FDriver::RightClick(const FString& Id)
{
	const auto Control = Need(Id);
	return Control && Press(Control->Widget.Pin().ToSharedRef(), EKeys::RightMouseButton, false);
}

bool FDriver::Drag(const FString& Id, FVector2f Way, FVector2f From)
{
	const auto Control = Need(Id);
	FVector2f Point = Pointer;
	if (!Control) return false;
	TSharedRef<SWidget> Widget = Control->Widget.Pin().ToSharedRef();
	if (!Aim(Widget, Point)) return false;
	if (From.X >= 0) Point = FVector2f(Widget->GetPaintSpaceGeometry().LocalToAbsolute(From));
	auto& App = FSlateApplication::Get();
	MoveTo(Point, {});
	const TSet<FKey> Held = {EKeys::LeftMouseButton};
	const FPointerEvent Down(FSlateApplication::CursorUserIndex, FSlateApplication::CursorPointerIndex, Point, Point, Held, EKeys::LeftMouseButton, 0, FModifierKeysState());
	auto Hits = Surface->GetHittestGrid().GetBubblePath(Point, 0, false, FSlateApplication::CursorUserIndex);
	App.RoutePointerDownEvent(FWidgetPath(Hits), Down);
	for (int32 I = 1; I <= 4; ++I) MoveTo(Point + Way * (I / 4.f), Held);
	const FPointerEvent Up(FSlateApplication::CursorUserIndex, FSlateApplication::CursorPointerIndex, Pointer, Pointer, TSet<FKey>(), EKeys::LeftMouseButton, 0, FModifierKeysState());
	Hits = Surface->GetHittestGrid().GetBubblePath(Pointer, 0, false, FSlateApplication::CursorUserIndex);
	App.RoutePointerUpEvent(FWidgetPath(Hits), Up);
	Settle();
	return true;
}

bool FDriver::Wheel(const FString& Id, float Steps)
{
	const auto Control = Need(Id, false);
	FVector2f Point = Pointer;
	if (!Control) return false;
	TSharedRef<SWidget> Widget = Control->Widget.Pin().ToSharedRef();
	if (!Aim(Widget, Point)) return false;
	MoveTo(Point, {});
	const FPointerEvent Event(FSlateApplication::CursorUserIndex, FSlateApplication::CursorPointerIndex, Point, Point, TSet<FKey>(), EKeys::MouseWheelAxis, Steps, FModifierKeysState());
	auto Hits = Surface->GetHittestGrid().GetBubblePath(Point, 0, false, FSlateApplication::CursorUserIndex);
	{
		const FStall Watch(*this);
		FSlateApplication::Get().RouteMouseWheelOrGestureEvent(FWidgetPath(Hits), Event);
	}
	Settle();
	return true;
}

bool FDriver::Write(const FString& Id, const FString& Text)
{
	const auto Control = Need(Id);
	if (!Control || !Press(Control->Focus.Pin().ToSharedRef(), EKeys::LeftMouseButton, false)) return false;
	if (Control->Kind != TEXT("input") && Control->Kind != TEXT("text")) { Problem = Id + TEXT(" takes no text"); return false; }
	auto& App = FSlateApplication::Get();
	const auto Tap = [&App](const FKey& Name, bool bCtrl, bool bShift = false)
	{
		const FModifierKeysState Mods(bShift, false, bCtrl, false, false, false, false, false, false);
		App.ProcessKeyDownEvent(FKeyEvent(Name, Mods, 0, false, 0, 0));
		App.ProcessKeyUpEvent(FKeyEvent(Name, Mods, 0, false, 0, 0));
	};
	Tap(EKeys::A, true);
	if (Text.IsEmpty()) Tap(EKeys::Delete, false);
	const auto Field = Control->Focus.Pin();
	for (const TCHAR Letter : Text)
	{
		const FStall Watch(*this);
		// A tab comes into a text only by pasting. The key moves the keyboard, or indents code.
		if (Letter == '\t' && Field && Field->GetType() == TEXT("SMultiLineEditableText")) StaticCastSharedPtr<SMultiLineEditableText>(Field)->InsertTextAtCursor(FString(TEXT("\t")));
		else if (Letter == '\n') Tap(EKeys::Enter, false, true); // Without the indentation that a code editor adds.
		else if (Letter != '\r') App.ProcessKeyCharEvent(FCharacterEvent(Letter, FModifierKeysState(), 0, false));
	}
	Settle();
	return true;
}

bool FDriver::Type(const FString& Id, const FString& Text)
{
	if (!Write(Id, Text)) return false;
	if (const auto Control = Shown->Find(Id); Control && Control->Commit)
	{
		const FStall Watch(*this);
		Control->Commit();
	}
	Settle();
	return true;
}

bool FDriver::Pick(const FString& Id, const FString& Choice)
{
	const auto Control = Need(Id);
	if (!Control) return false;
	const auto* Option = Control->Options.FindByPredicate([&Choice](const auto& Item) { return Item.Key.Equals(Choice) || Item.Value.Equals(Choice); });
	if (!Option) { Problem = TEXT("No choice ") + Choice; return false; }
	const FString Wanted = TEXT("option:") + Option->Key;
	const auto Box = Control->Widget.Pin().ToSharedRef();
	if (Control->Get() == Option->Key) return true;
	if (!Press(Box, EKeys::LeftMouseButton, false)) return false;
	TSharedPtr<SWidget> Line;
	Walk(Box, [&](const FWidget& Widget)
	{
		const auto Virtual = Widget->GetMetaData<FVirtual>();
		if (!Virtual) return true;
		Virtual->Reveal(Control->Options.IndexOfByPredicate([Option](const auto& Item) { return Item.Key.Equals(Option->Key); }));
		return false;
	});
	Frame(3);
	if (const auto Found = FindControl(Box, Wanted)) Line = Found->Widget.Pin();
	if (!Line) { Problem = TEXT("The list of ") + Id + TEXT(" did not open"); return false; }
	return Press(Line.ToSharedRef(), EKeys::LeftMouseButton, false);
}

bool FDriver::Key(const FString& Keys)
{
	Problem.Reset();
	TArray<FString> Parts;
	Keys.ParseIntoArray(Parts, TEXT("+"));
	if (Parts.IsEmpty()) return false;
	static const TMap<FString, FKey> Names = {{TEXT("ArrowDown"), EKeys::Down}, {TEXT("ArrowUp"), EKeys::Up}, {TEXT("ArrowLeft"), EKeys::Left}, {TEXT("ArrowRight"), EKeys::Right},
		{TEXT("Space"), EKeys::SpaceBar}, {TEXT(" "), EKeys::SpaceBar}, {TEXT("Backspace"), EKeys::BackSpace}};
	const FString Last = Parts.Pop();
	const FKey Name = Names.Contains(Last) ? Names[Last] : FKey(*(Last.Len() == 1 ? Last.ToUpper() : Last));
	if (!Name.IsValid()) { Problem = TEXT("Unknown key ") + Last; return false; }
	const bool bCtrl = Parts.Contains(TEXT("Ctrl")), bShift = Parts.Contains(TEXT("Shift")), bAlt = Parts.Contains(TEXT("Alt"));
	const FModifierKeysState Mods(bShift, false, bCtrl, false, bAlt, false, false, false, false);
	auto& App = FSlateApplication::Get();
	const auto Focus = App.GetKeyboardFocusedWidget();
	const bool bText = Focus && (Focus->GetType() == TEXT("SEditableText") || Focus->GetType() == TEXT("SMultiLineEditableText"));
	if (bText && ((bCtrl && (Name == EKeys::C || Name == EKeys::X || Name == EKeys::V || Name == EKeys::Insert)) || (bShift && (Name == EKeys::Insert || Name == EKeys::Delete))))
	{
		// Slate's own text fields know nothing of Outside.
		Problem = Keys + TEXT(" would use the real clipboard");
		return false;
	}
	{
		const FStall Watch(*this);
		App.ProcessKeyDownEvent(FKeyEvent(Name, Mods, 0, false, 0, 0));
		if (Last.Len() == 1 && !bCtrl && !bAlt) App.ProcessKeyCharEvent(FCharacterEvent(Last[0], Mods, 0, false));
		App.ProcessKeyUpEvent(FKeyEvent(Name, Mods, 0, false, 0, 0));
	}
	Settle();
	return true;
}

bool FDriver::Shot(const FString& File)
{
	if (!Target.IsValid()) { Problem = TEXT("Pictures need a renderer (-RenderOffScreen)"); return false; }
	Frame(2);
	{
		// Icons are drawn into their atlas when the renderer starts a frame of its own.
		auto* Main = FSlateApplication::Get().GetRenderer();
		auto& Buffer = Main->AcquireDrawBuffer();
		Main->DrawWindows(Buffer);
		Main->ReleaseDrawBuffer(Buffer);
	}
	Frame(2);
	TArray<FColor> Pixels;
	FReadSurfaceDataFlags Flags(RCM_UNorm, CubeFace_MAX);
	Flags.SetLinearToGamma(false); // The renderer has written screen colours.
	if (!Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels, Flags)) return false;
	for (FColor& Pixel : Pixels) Pixel.A = 255;
	return FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), Size.X, Size.Y));
}

TArray<TSharedPtr<FJsonValue>> FDriver::List() const
{
	static const TSet<FString> Kinds = {TEXT("button"), TEXT("link"), TEXT("input"), TEXT("text"), TEXT("check"), TEXT("select"), TEXT("section"), TEXT("item")};
	TArray<TSharedPtr<FJsonValue>> Result;
	TFunction<void(const FWidget&, const FString&)> Visit = [&](const FWidget& Widget, const FString& Around)
	{
		if (Widget == SNullWidget::NullWidget || !Widget->GetVisibility().IsVisible()) return;
		FString Area = Around;
		if (const auto Part = Widget->GetMetaData<FArea>())
			if (Area.IsEmpty() || Area == TEXT("work") || !Part->Name.StartsWith(TEXT("work"))) Area = Part->Name;
		if (const auto Control = Widget->GetMetaData<FControl>(); Control && Kinds.Contains(Control->Kind) && (!Shown->HasModal() || Area == TEXT("modal")))
		{
			const auto Item = Json({{TEXT("area"), Area}, {TEXT("kind"), Control->Kind}, {TEXT("id"), Control->Id}, {TEXT("label"), Control->Label}});
			if (Control->IsDisabled()) Item->SetBoolField(TEXT("disabled"), true);
			if (Control->Kind == TEXT("check")) Item->SetBoolField(TEXT("value"), Control->IsChecked());
			else if (Control->Kind == TEXT("input") || Control->Kind == TEXT("text") || Control->Kind == TEXT("select")) Item->SetStringField(TEXT("value"), Control->Get());
			if (Control->Kind == TEXT("select"))
			{
				TArray<TSharedPtr<FJsonValue>> Texts;
				for (const auto& Option : Control->Options) Texts.Add(MakeShared<FJsonValueString>(Option.Value));
				Item->SetArrayField(TEXT("options"), Texts);
			}
			if (!Control->Tip.IsEmpty()) Item->SetStringField(TEXT("tip"), Control->Tip);
			Result.Add(MakeShared<FJsonValueObject>(Item));
		}
		if (const auto Virtual = Widget->GetMetaData<FVirtual>())
		{
			for (int32 I = 0; I < FMath::Min(Virtual->Count(), 500); ++I) Visit(Virtual->Make(I), Area);
			return;
		}
		if (FChildren* Children = Widget->GetChildren())
			for (int32 I = 0; I < Children->Num(); ++I) Visit(Children->GetChildAt(I), Area);
	};
	Visit(Content.ToSharedRef(), FString());
	return Result;
}

TSharedRef<FJsonObject> FDriver::Texts() const
{
	const auto Result = MakeShared<FJsonObject>();
	TFunction<void(const FWidget&, const FString&)> Visit = [&](const FWidget& Widget, const FString& Around)
	{
		if (Widget == SNullWidget::NullWidget || !Widget->GetVisibility().IsVisible() || Widget->GetMetaData<FSheet>()) return;
		FString Area = Around;
		if (const auto Part = Widget->GetMetaData<FArea>(); Part && !(Area == TEXT("work") && Part->Name.StartsWith(TEXT("work")))) Area = Part->Name;
		if (const auto Control = Widget->GetMetaData<FControl>(); Control && (Control->Kind == TEXT("input") || Control->Kind == TEXT("text") || Control->Kind == TEXT("select"))) return;
		if (const auto Virtual = Widget->GetMetaData<FVirtual>())
		{
			for (int32 I = 0; I < FMath::Min(Virtual->Count(), 500); ++I) Visit(Virtual->Make(I), Area);
			return;
		}
		const bool bText = Widget->GetType() == TEXT("SLabel") || Widget->GetType() == TEXT("STextBlock") || Widget->GetType() == TEXT("SMultiLineEditableText");
		if (bText && !Area.IsEmpty() && (!Shown->HasModal() || Area == TEXT("modal")))
			Result->SetStringField(Area, (Str(*Result, *Area) + TEXT(" ") + Window::Words(Widget)).TrimStart());
		if (FChildren* Children = bText ? nullptr : Widget->GetChildren())
			for (int32 I = 0; I < Children->Num(); ++I) Visit(Children->GetChildAt(I), Area);
	};
	Visit(Content.ToSharedRef(), FString());
	return Result;
}

TArray<TSharedPtr<FJsonValue>> FDriver::Grids() const
{
	TArray<TSharedPtr<FJsonValue>> Result;
	const FString Wanted = Shown->HasModal() ? TEXT("modal") : TEXT("work");
	Walk(Content.ToSharedRef(), [&](const FWidget& Root)
	{
		if (!Root->GetVisibility().IsVisible()) return false;
		const auto Part = Root->GetMetaData<FArea>();
		if (!Part || Part->Name != Wanted) return true;
		Walk(Root, [&Result](const FWidget& Widget)
		{
			if (!Widget->GetVisibility().IsVisible()) return false;
			const auto Sheet = Widget->GetMetaData<FSheet>();
			if (!Sheet) return true;
			FCells Rows;
			const auto Line = [](const TArray<FString>& Texts)
			{
				FCells Values;
				for (const FString& Text : Texts) Values.Add(MakeShared<FJsonValueString>(Text));
				return Values;
			};
			for (int32 I = 0; I < FMath::Min(Sheet->Rows(), 200); ++I) Rows.Add(MakeShared<FJsonValueArray>(Line(Sheet->Row(I))));
			Result.Add(MakeShared<FJsonValueObject>(Json({{TEXT("columns"), Line(Sheet->Columns)}, {TEXT("rows"), Rows}})));
			return false;
		});
		return false;
	});
	return Result;
}

TSharedRef<FJsonObject> FDriver::Step(const FJsonObject& Step, const FString& Out)
{
	const auto Result = Json({{TEXT("step"), MakeShared<FJsonObject>(Step)}});
	FString Text;
	bool bDone = true;
	Problem.Reset();
	// A step ends when all work has ended, unless it is about something that still runs.
	const TGuardValue<double> Wait(Patience, Flag(Step, TEXT("busy")) ? Int(Step, TEXT("wait")) / 1000. : Patience);
	Shown->Tell({}); // Report only what this step says.
	Longest = 0;
	const double Begin = FPlatformTime::Seconds();
	const auto& Host = FToolHost::Get();
	const double Asked = Host.Seconds;
	const int32 Requests = Host.NumRequests;
	if (Flag(Step, TEXT("reload"))) Reopen();
	// Another person changes a file of the project between two steps.
	if (const auto Change = Member(Step, TEXT("disk")))
	{
		const FString Path = Shown->Bench.GetSourceDirectory() / Str(*Change, TEXT("path"));
		FString Old;
		bDone = FFileHelper::LoadFileToString(Old, *Path) && Old.Contains(Str(*Change, TEXT("from")), ESearchCase::CaseSensitive);
		if (!bDone) Problem = TEXT("The file does not hold this text: ") + Path;
		else FFileHelper::SaveStringToFile(Old.Replace(*Str(*Change, TEXT("from")), *Str(*Change, TEXT("to")), ESearchCase::CaseSensitive), *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	}
	// The file that the user chooses in a dialog of the system. A relative path lies beside the step file.
	FString Given = Str(Step, TEXT("file")), StepFile;
	if (!Given.IsEmpty() && FPaths::IsRelative(Given) && FParse::Value(FCommandLine::Get(), TEXT("-ESQLSteps="), StepFile)) Given = FPaths::GetPath(StepFile) / Given;
	Shown->Outside.PickFile = [Given](const FString&, const FString&, const FString&, FString& Path) { Path = Given; return !Given.IsEmpty(); };
	// Everything that is saved in a dialog of the system.
	const FString Exports = Out.IsEmpty() ? FString() : Out / TEXT("exports");
	if (!Exports.IsEmpty()) Shown->Outside.SaveFile = [Exports](const FString&, const FString&, const FString& Name, const FString&, FString& Path) { IFileManager::Get().MakeDirectory(*Exports, true); Path = Exports / Name; return true; };
	if (bDone && Step.TryGetStringField(TEXT("click"), Text)) bDone = Click(Text, Flag(Step, TEXT("double")));
	if (const TArray<TSharedPtr<FJsonValue>>* By; bDone && Step.TryGetStringField(TEXT("drag"), Text) && Step.TryGetArrayField(TEXT("by"), By) && By->Num() == 2)
		bDone = Drag(Text, FVector2f((*By)[0]->AsNumber(), (*By)[1]->AsNumber()));
	if (bDone && Step.TryGetStringField(TEXT("type"), Text)) bDone = Type(Str(Step, TEXT("into")), Text);
	if (bDone && Step.TryGetStringField(TEXT("pick"), Text)) bDone = Pick(Str(Step, TEXT("into")), Text);
	if (bDone && Step.TryGetStringField(TEXT("key"), Text)) bDone = Key(Text);
	if (!bDone) Result->SetStringField(TEXT("error"), Problem);
	Settle();
	Result->SetNumberField(TEXT("ms"), FMath::RoundToInt32((FPlatformTime::Seconds() - Begin) * 1000));
	Result->SetNumberField(TEXT("blocked"), FMath::RoundToInt32(Longest * 1000));
	Result->SetNumberField(TEXT("tool"), FMath::RoundToInt32((Host.Seconds - Asked) * 1000));
	Result->SetNumberField(TEXT("requests"), Host.NumRequests - Requests);
	if (Step.HasField(TEXT("wait"))) // The browser's clock goes on for this long, for example until a message is gone.
	{
		Time += Int(Step, TEXT("wait")) / 1000.;
		Frame();
	}
	if (Flag(Step, TEXT("list")))
	{
		Result->SetArrayField(TEXT("controls"), List());
		Result->SetArrayField(TEXT("grids"), Grids());
		Result->SetObjectField(TEXT("texts"), Texts());
	}
	if (Step.TryGetStringField(TEXT("shot"), Text) && !Shot(Out / Text + TEXT(".png"))) Result->SetStringField(TEXT("error"), Problem);
	Result->SetStringField(TEXT("message"), Shown->Message());
	return Result;
}
}

#endif
