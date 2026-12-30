// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGPageDriver.h"

#include "../Script/ESGScript.h"
#include "Dom/JsonObject.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Input/HittestGrid.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "Rendering/DrawElements.h"
#include "Slate/WidgetRenderer.h"
#include "TextureResource.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/SVirtualWindow.h"

namespace ESG::Page
{
	namespace
	{
		const uint32 User = FSlateApplication::CursorUserIndex, Hand = FSlateApplication::CursorPointerIndex;
		constexpr float Delta = 1.f / 30;

		/** The data marks that name a control, in the order in which html.mjs looks at them. */
		const TCHAR* const Marks[] = {TEXT("act"), TEXT("kind"), TEXT("entry"), TEXT("show"), TEXT("row"), TEXT("grip")};

		struct FPlace { const TCHAR* Where; const TCHAR* Name; };
		const FPlace Places[] = {{TEXT("#title"), TEXT("title")}, {TEXT("#actions"), TEXT("toolbar")}, {TEXT(".tabs"), TEXT("tabs")}, {TEXT("#explorer"), TEXT("explorer")}, {TEXT("#inspector"), TEXT("details")}, {TEXT("footer"), TEXT("status")},
			{TEXT(".tools"), TEXT("work.tools")}, {TEXT(".foot"), TEXT("work.foot")}};

		FString AttrOf(const FElement& E, const TCHAR* Name) { const FStr* const V = E.Attr(FStr::Intern(Name)); return V ? FString(V->View()) : FString(); }
		bool Is(const FElement& E, const TCHAR* Selector) { return Truthy(ESG::Page::Send(FVal(const_cast<FElement*>(&E)), FStr::Intern(TEXT("matches")), {Text(Selector)})); }
		bool Lies(const FElement& E, const TCHAR* Selector) { return !IsNil(ESG::Page::Send(FVal(const_cast<FElement*>(&E)), FStr::Intern(TEXT("closest")), {Text(Selector)})); }

		FString Tidy(const FString& In)
		{
			FString Out;
			bool bGap = false;
			for (const TCHAR C : In)
			{
				if (FChar::IsWhitespace(C) || C == 0xa0) { bGap = !Out.IsEmpty(); continue; }
				if (bGap) Out.AppendChar(' ');
				bGap = false;
				Out.AppendChar(C);
			}
			return Out;
		}

		void Collect(const FElement& E, FString& Out)
		{
			if (!E.Shows()) return;
			const EDisplay D = E.Style->Display;
			const FElement* const Around = E.Parent;
			const bool bItem = Around && Around->Style && (Around->Style->Display == EDisplay::Flex || Around->Style->Display == EDisplay::InlineFlex || Around->Style->Display == EDisplay::Grid || Around->Style->Display == EDisplay::InlineGrid);
			const bool bLine = !bItem && E.Style->Position != EPosition::Absolute && E.Style->Position != EPosition::Fixed && (D == EDisplay::Inline || D == EDisplay::InlineBlock || D == EDisplay::InlineFlex || D == EDisplay::InlineGrid || D == EDisplay::Contents);
			if (!bLine || E.Tag->View() == TEXT("br")) Out.AppendChar(' ');
			for (const FNode* N = E.First; N; N = N->Next)
			{
				if (const FElement* C = N->Element()) Collect(*C, Out);
				else if (!E.Style->bHidden) Out += static_cast<const FTextNode*>(N)->Data;
			}
			if (!bLine) Out.AppendChar(' ');
		}

		TSharedPtr<FJsonValue> Json(const FString& Text) { return MakeShared<FJsonValueString>(Text); }
		FString Str(const FJsonObject& O, const TCHAR* Name) { FString Out; O.TryGetStringField(Name, Out); return Out; }
		bool Flag(const FJsonObject& O, const TCHAR* Name) { bool bOut = false; O.TryGetBoolField(Name, bOut); return bOut; }
	}

	FOutside FDriver::Quiet(const FString& Folder)
	{
		FOutside O;
		O.Folder = Folder;
		O.Copy = [](const FString&) {};
		O.Open = [](const FString&, const FString&) { return FString(); };
		O.Save = [](const FString&, const FString&, const FString&) { return FString(); };
		return O;
	}

	FDriver::FDriver(const FOutside& InOutside, FIntPoint InSize, float InScale) : Outside(InOutside), Size(InSize), Scale(InScale)
	{
		Time = Began = FPlatformTime::Seconds();
		Surface = SNew(SVirtualWindow).Size(FVector2D(Size));
		Surface->SetIsFocusable(true);
		FSlateApplication::Get().RegisterVirtualWindow(Surface.ToSharedRef());
		if (FApp::CanEverRender())
		{
			Renderer = MakeShared<FWidgetRenderer>(true, true);
			// Slate writes screen colours. A target that turned them once more would be too bright.
			UTextureRenderTarget2D* const Made = NewObject<UTextureRenderTarget2D>();
			Made->SRGB = false;
			Made->TargetGamma = 1;
			Made->InitCustomFormat(Size.X, Size.Y, PF_B8G8R8A8, true);
			Made->UpdateResourceImmediate(true);
			Target.Reset(Made);
		}
		Open();
	}

	FDriver::~FDriver()
	{
		Close();
		FSlateApplication::Get().UnregisterVirtualWindow(Surface.ToSharedRef());
		OwnDate().Reset();
	}

	void FDriver::Open()
	{
		if (!OwnDate().IsSet()) OwnDate() = DateNow();
		Shown = MakeShared<FPage>(Outside);
		Shown->View.bReduced = true;
		Shown->Resize(FMath::RoundToFloat(Size.X / Scale), FMath::RoundToFloat(Size.Y / Scale), Scale);
		Shown->Now = Time;
		Shown->Start();
		Content = SNew(SESGPage, Shown.ToSharedRef());
		// The scale of a display belongs to a real window. A virtual one has none, so it stands between the window and the page.
		Surface->SetContent(SNew(SDPIScaler).DPIScale(Scale)[Content.ToSharedRef()]);
		Frame();
		FSlateApplication::Get().SetKeyboardFocus(Content, EFocusCause::SetDirectly);
		Settle(200);
	}

	void FDriver::Close()
	{
		FSlateApplication& App = FSlateApplication::Get();
		App.ClearKeyboardFocus(EFocusCause::SetDirectly);
		App.ReleaseAllPointerCapture();
		Surface->SetContent(SNullWidget::NullWidget);
		Content.Reset();
		Shown.Reset();
	}

	void FDriver::Reopen()
	{
		Close();
		Open();
	}

	void FDriver::Frame(int32 Count)
	{
		const FGeometry Geometry = FGeometry::MakeRoot(FVector2f(Size), FSlateLayoutTransform());
		const FSlateRect Clip(0, 0, Size.X, Size.Y);
		for (int32 I = 0; I < Count; ++I)
		{
			const double Begin = FPlatformTime::Seconds();
			Time += Delta;
			if (!DateStep) OwnDate() = *OwnDate() + Delta * 1000;
			Content->Clock = Time;
			FHittestGrid& Grid = Surface->GetHittestGrid();
			const FPaintArgs Args(nullptr, Grid, FVector2f::ZeroVector, Time, Delta);
			if (Renderer) Renderer->DrawWindow(Args, Target.Get(), Surface.ToSharedRef(), Geometry, Clip, Delta, false);
			else
			{
				Surface->SlatePrepass(1);
				Grid.SetHittestArea(FVector2f::ZeroVector, FVector2f(Size));
				Grid.Clear();
				FSlateWindowElementList Elements(Surface);
				Surface->Paint(Args, Geometry, Clip, Elements, 0, FWidgetStyle(), true);
			}
			Longest = FMath::Max(Longest, FPlatformTime::Seconds() - Begin);
		}
	}

	bool FDriver::Ask(const TCHAR* Question) const
	{
		bool bYes = false;
		Shown->Guard([&]
		{
			// Only hosted Workbench pages implement the asynchronous project methods.
			const FVal Project = Shown->Window->Get(FStr::Intern(TEXT("esqlProject")));
			FStr* const Method = FStr::Intern(Question);
			bYes = CanSend(Project, Method) && Truthy(ESG::Page::Send(Project, Method, {}));
		});
		return bYes;
	}

	void FDriver::Settle(double Milliseconds, bool bBusy)
	{
		Frame(FMath::Max(2, FMath::CeilToInt32(Milliseconds / (Delta * 1000))));
		if (bBusy) return;
		for (int32 I = 0; I < 450 && Ask(TEXT("busy")); ++I) Frame();
	}

	// ---- what is to be seen ----
	FString FDriver::NameOf(const FElement& E)
	{
		for (const TCHAR* Mark : Marks)
			if (const FStr* V = E.Attr(FStr::Intern(FString(TEXT("data-")) + Mark)))
				return FCString::Strcmp(Mark, TEXT("act")) == 0 ? FString(V->View()) : V->View().IsEmpty() ? FString(Mark) : FString(Mark) + TEXT(":") + FString(V->View());
		return E.Id && E.Id->View().Len() ? TEXT("#") + FString(E.Id->View()) : FString();
	}

	TArray<FElement*> FDriver::All(const FPage& Page, const FString& Selector)
	{
		TArray<FElement*> Out;
		const FVal List = QueryIn(*Page.Html, Text(Selector), true);
		for (FIter It(List); It.Next();) Out.Add(static_cast<FElement*>(It.Value.As<FHost>()));
		return Out;
	}

	bool FDriver::Seen(const FElement& E) const
	{
		if (!E.Style || E.Style->bHidden) return false;
		const FBox2f R = Shown->RectOf(E);
		return R.Max.X > R.Min.X && R.Max.Y > R.Min.Y;
	}

	FElement* FDriver::Find(const FString& Name) const
	{
		Shown->Update();
		TFunction<FElement*(FElement&)> Look = [&](FElement& E) -> FElement*
		{
			if (NameOf(E).Equals(Name, ESearchCase::CaseSensitive) && Seen(E)) return &E;
			for (FNode* N = E.First; N; N = N->Next) if (FElement* C = N->Element()) if (FElement* Found = Look(*C)) return Found;
			return nullptr;
		};
		if (FElement* Found = Look(*Shown->Html)) return Found;
		const TArray<FElement*> Hidden = Name.StartsWith(TEXT("#")) ? All(Name) : TArray<FElement*>();
		return Hidden.Num() ? Hidden[0] : nullptr;
	}

	FString FDriver::Words(const FElement& E)
	{
		FString Out;
		Collect(E, Out);
		return Tidy(Out);
	}

	FString FDriver::Message() const
	{
		const TArray<FElement*> Found = All(TEXT("#toast"));
		return Found.Num() && !Found[0]->Attr(FStr::Intern(TEXT("hidden"))) ? Tidy(Found[0]->TextInside()) : FString();
	}

	TArray<TSharedPtr<FJsonValue>> FDriver::List() const
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		Shown->Update();
		for (const FElement* E : All(TEXT("button,a[href],input,select,textarea,[data-act],th[data-sort],summary")))
		{
			if (!Seen(*E)) continue;
			const FStringView Tag = E->Tag->View();
			const FString Kind = Tag == TEXT("input") ? AttrOf(*E, TEXT("type")) == TEXT("checkbox") ? TEXT("check") : TEXT("input") : Tag == TEXT("textarea") ? TEXT("text") : Tag == TEXT("a") ? TEXT("link") : Tag == TEXT("summary") ? TEXT("section") : Tag == TEXT("button") ? TEXT("button") : TEXT("item");
			const bool bTyped = E->IsField();
			FString Area = TEXT("work");
			for (const FPlace& P : Places) if (Lies(*E, P.Where)) { Area = P.Name; break; }
			const FString Said = AttrOf(*E, TEXT("aria-label")), Title = AttrOf(*E, TEXT("title"));
			FString Label;
			if (bTyped)
			{
				Label = Said.IsEmpty() ? AttrOf(*E, TEXT("placeholder")) : Said;
				if (Label.IsEmpty()) for (const FElement* U = E; U; U = U->Parent) if (U->Tag->View() == TEXT("label")) { Label = Words(*U); break; }
			}
			else
			{
				Label = Words(*E);
				if (Label.IsEmpty()) Label = Said.IsEmpty() ? Title : Said;
			}
			const TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
			Item->SetStringField(TEXT("area"), Area);
			Item->SetStringField(TEXT("kind"), Kind);
			Item->SetStringField(TEXT("id"), NameOf(*E));
			Item->SetStringField(TEXT("label"), Label);
			if (E->bDisabled) Item->SetBoolField(TEXT("disabled"), true);
			if (Kind == TEXT("check")) Item->SetBoolField(TEXT("value"), E->bChecked); else if (bTyped) Item->SetStringField(TEXT("value"), E->Value);
			if (!Title.IsEmpty() && Title != Label) Item->SetStringField(TEXT("tip"), Title);
			Out.Add(MakeShared<FJsonValueObject>(Item));
		}
		return Out;
	}

	TArray<TSharedPtr<FJsonValue>> FDriver::Grids() const
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		const auto Line = [&](const FElement& Row)
		{
			TArray<TSharedPtr<FJsonValue>> Cells;
			for (const FNode* N = Row.First; N; N = N->Next) if (const FElement* C = N->Element(); C && Seen(*C)) Cells.Add(Json(IsNil(QueryIn(const_cast<FElement&>(*C), Text(TEXT("input,select,textarea")), false)) ? Words(*C) : FString()));
			return Cells;
		};
		for (const FElement* T : All(TEXT("#work table.data")))
		{
			if (!Seen(*T)) continue;
			TArray<TSharedPtr<FJsonValue>> Columns, Rows;
			for (FElement* Row : All(TEXT("#work table.data tr")))
			{
				if (!T->Contains(Row)) continue;
				if (Lies(*Row, TEXT("thead"))) { if (!Columns.Num()) Columns = Line(*Row); }
				else if (Rows.Num() < 200) Rows.Add(MakeShared<FJsonValueArray>(Line(*Row)));
			}
			const TSharedRef<FJsonObject> Grid = MakeShared<FJsonObject>();
			Grid->SetArrayField(TEXT("columns"), Columns);
			Grid->SetArrayField(TEXT("rows"), Rows);
			Out.Add(MakeShared<FJsonValueObject>(Grid));
		}
		return Out;
	}

	TSharedRef<FJsonObject> FDriver::Texts() const
	{
		const TSharedRef<FJsonObject> Out = MakeShared<FJsonObject>();
		TArray<FPlace> Roots;
		for (const FPlace& P : Places) if (!FString(P.Name).StartsWith(TEXT("work."))) Roots.Add(P);
		Roots.Add({TEXT("#work"), TEXT("work")});
		for (const FPlace& Root : Roots)
		{
			FString Said;
			TFunction<void(const FElement&)> Visit = [&](const FElement& E)
			{
				if (!E.Shows() || Is(E, TEXT("script,style,svg,select,textarea,input,table.data,[aria-hidden=true]"))) return;
				for (const FNode* N = E.First; N; N = N->Next) if (const FElement* C = N->Element()) Visit(*C); else Said += static_cast<const FTextNode*>(N)->Data + TEXT(" ");
			};
			const TArray<FElement*> Found = All(Root.Where);
			if (Found.Num() && Seen(*Found[0])) Visit(*Found[0]);
			Said = Tidy(Said);
			if (!Said.IsEmpty()) Out->SetStringField(Root.Name, Said);
		}
		return Out;
	}

	// ---- what a person does ----
	FElement* FDriver::Need(const FString& Name)
	{
		Problem.Reset();
		FElement* const E = Find(Name);
		if (!E) { Problem = TEXT("No control ") + Name; return nullptr; }
		if (E->bDisabled) { Problem = Name + TEXT(" is disabled"); return nullptr; }
		return E;
	}

	bool FDriver::Aim(FElement& E, FVector2f& At)
	{
		FElement* Top = nullptr;
		for (const FPage::EShow How : {FPage::EShow::Nearest, FPage::EShow::Middle}) // A fixed head or foot can lie over the nearest place.
		{
			Shown->ScrollIntoView(E, How);
			Shown->Update();
			At = Shown->SeenOf(E).GetCenter();
			Top = Shown->ElementAt(At);
			if (!Top || E.Contains(Top) || Top->Contains(&E)) return true;
		}
		Problem = NameOf(E) + TEXT(" is covered by ") + (NameOf(*Top).IsEmpty() ? AttrOf(*Top, TEXT("class")) + TEXT(" ") + FString(Top->Tag->View()) : NameOf(*Top));
		return false;
	}

	void FDriver::MoveTo(FVector2f Point, const TSet<FKey>& Held)
	{
		const FPointerEvent Event(User, Hand, Point, Pointer, Held, EKeys::Invalid, 0, FModifierKeysState());
		TArray<FWidgetAndPointer> Under = Surface->GetHittestGrid().GetBubblePath(Point, 0, false, User);
		FSlateApplication::Get().RoutePointerMoveEvent(FWidgetPath(Under), Event, false);
		Pointer = Point;
		Frame();
	}

	void FDriver::Send(FVector2f Point, const FKey& Button, bool bDown, bool bTwice)
	{
		FSlateApplication& App = FSlateApplication::Get();
		const FPointerEvent Event(User, Hand, Point, Point, bDown ? TSet<FKey>{Button} : TSet<FKey>(), Button, 0, FModifierKeysState());
		TArray<FWidgetAndPointer> Under = Surface->GetHittestGrid().GetBubblePath(Point, 0, false, User);
		const double Begin = FPlatformTime::Seconds();
		if (!bDown) App.RoutePointerUpEvent(FWidgetPath(Under), Event);
		else if (bTwice) App.RoutePointerDoubleClickEvent(FWidgetPath(Under), Event);
		else App.RoutePointerDownEvent(FWidgetPath(Under), Event);
		Longest = FMath::Max(Longest, FPlatformTime::Seconds() - Begin);
		Frame();
	}

	void FDriver::ClickAt(FVector2f At, int32 Count, const FKey& Button)
	{
		const FVector2f Point = At * Scale;
		MoveTo(Point);
		for (int32 I = 0; I < Count; ++I) { Send(Point, Button, true, I > 0); Send(Point, Button, false, false); }
	}

	void FDriver::DragAt(FVector2f At, FVector2f By)
	{
		const FVector2f Point = At * Scale;
		MoveTo(Point);
		Send(Point, EKeys::LeftMouseButton, true, false);
		for (int32 I = 1; I <= 4; ++I) MoveTo(Point + By * Scale * (I / 4.f), {EKeys::LeftMouseButton});
		Send(Pointer, EKeys::LeftMouseButton, false, false);
		MoveTo(Pointer);
	}

	void FDriver::WheelAt(FVector2f At, float Steps)
	{
		const FVector2f Point = At * Scale;
		MoveTo(Point);
		const FPointerEvent Event(User, Hand, Point, Point, TSet<FKey>(), EKeys::MouseWheelAxis, Steps, FModifierKeysState());
		TArray<FWidgetAndPointer> Under = Surface->GetHittestGrid().GetBubblePath(Point, 0, false, User);
		FSlateApplication::Get().RouteMouseWheelOrGestureEvent(FWidgetPath(Under), Event);
		Frame();
	}

	bool FDriver::Click(const FString& Name, int32 Count, const FKey& Button)
	{
		FElement* const E = Need(Name);
		FVector2f At;
		if (!E || !Aim(*E, At)) return false;
		Frame();
		ClickAt(At, Count, Button);
		return true;
	}

	bool FDriver::Drag(const FString& Name, FVector2f By)
	{
		FElement* const E = Need(Name);
		FVector2f At;
		if (!E || !Aim(*E, At)) return false;
		Frame();
		DragAt(At, By);
		return true;
	}

	bool FDriver::Wheel(const FString& Name, float Steps)
	{
		FElement* const E = Need(Name);
		FVector2f At;
		if (!E || !Aim(*E, At)) return false;
		Frame();
		WheelAt(At, Steps);
		return true;
	}

	bool FDriver::Key(const FString& Keys)
	{
		Problem.Reset();
		TArray<FString> Parts;
		Keys.ParseIntoArray(Parts, TEXT("+"));
		if (Parts.IsEmpty()) { Problem = TEXT("Unknown key ") + Keys; return false; }
		static const TMap<FString, FKey> Names = {{TEXT("ArrowDown"), EKeys::Down}, {TEXT("ArrowUp"), EKeys::Up}, {TEXT("ArrowLeft"), EKeys::Left}, {TEXT("ArrowRight"), EKeys::Right}, {TEXT("Space"), EKeys::SpaceBar}, {TEXT("Backspace"), EKeys::BackSpace},
			{TEXT("["), EKeys::LeftBracket}, {TEXT("]"), EKeys::RightBracket}, {TEXT("`"), EKeys::Tilde}, {TEXT("/"), EKeys::Slash}, {TEXT("?"), EKeys::Slash}};
		const FString Last = Parts.Pop();
		const FKey Name = Names.Contains(Last) ? Names[Last] : FKey(*(Last.Len() == 1 ? Last.ToUpper() : Last));
		if (!Name.IsValid()) { Problem = TEXT("Unknown key ") + Last; return false; }
		const bool bShift = Parts.Contains(TEXT("Shift")), bCtrl = Parts.Contains(TEXT("Ctrl")), bAlt = Parts.Contains(TEXT("Alt"));
		FSlateApplication& App = FSlateApplication::Get();
		const TSharedPtr<SWidget> Focus = App.GetKeyboardFocusedWidget();
		if (Focus && Focus != Content && (bCtrl && (Name == EKeys::C || Name == EKeys::X || Name == EKeys::V)))
		{
			Problem = Keys + TEXT(" would use the real clipboard"); // It belongs to whoever sits at this computer.
			return false;
		}
		const FModifierKeysState Mods(bShift, false, bCtrl, false, bAlt, false, false, false, false);
		// Windows names a letter with some keys that write none.
		const uint32 Letter = Last.Len() == 1 ? (uint32)FChar::ToUpper(Last[0]) : Name == EKeys::BackSpace ? 8 : Name == EKeys::Tab ? 9 : Name == EKeys::Enter ? 13 : Name == EKeys::Escape ? 27 : Name == EKeys::SpaceBar ? ' ' : 0;
		App.ProcessKeyDownEvent(FKeyEvent(Name, Mods, 0, false, Letter, 0));
		if (Last.Len() == 1 && !bCtrl && !bAlt) App.ProcessKeyCharEvent(FCharacterEvent(Last[0], Mods, 0, false));
		else if (Name == EKeys::BackSpace) App.ProcessKeyCharEvent(FCharacterEvent(8, Mods, 0, false)); // Slate takes it as a letter
		App.ProcessKeyUpEvent(FKeyEvent(Name, Mods, 0, false, Letter, 0));
		Frame();
		return true;
	}

	void FDriver::Letters(const FString& Text)
	{
		for (const TCHAR Letter : Text)
		{
			if (Letter == '\n') Key(TEXT("Shift+Enter"));
			else if (Letter != '\r') { FSlateApplication::Get().ProcessKeyCharEvent(FCharacterEvent(Letter, FModifierKeysState(), 0, false)); Frame(); }
		}
	}

	bool FDriver::Type(const FString& Name, const FString& Text)
	{
		FElement* const E = Need(Name);
		if (!E) return false;
		if (!E->IsField() || E->Attr(FStr::Intern(TEXT("type")))) { Problem = Name + TEXT(" takes no text"); return false; }
		const TRef<FElement> Hold(E);
		Shown->Guard([&] { Shown->Focus(E, true); });
		Shown->bSelectAll = true;
		Frame();
		if (Text.IsEmpty()) Key(TEXT("Delete")); else Letters(Text);
		Frame();
		if (Shown->Active) { Shown->Active->bTyped = false; Shown->Fire(*Shown->Active, TEXT("change")); }
		return true;
	}

	bool FDriver::Shot(const FString& File)
	{
		if (!Renderer) { Problem = TEXT("Pictures need a renderer (-RenderOffScreen)"); return false; }
		Frame(2);
		TArray<FColor> Pixels;
		FReadSurfaceDataFlags Flags(RCM_UNorm, CubeFace_MAX);
		Flags.SetLinearToGamma(false);
		if (!Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels, Flags)) { Problem = TEXT("The picture cannot be read"); return false; }
		for (FColor& C : Pixels) C.A = 255;
		return FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), Size.X, Size.Y));
	}

	TSharedRef<FJsonObject> FDriver::Idea(FRandomStream& Dice) const
	{
		static const TCHAR* const Keys[] = {TEXT("Escape"), TEXT("Enter"), TEXT("ArrowDown"), TEXT("ArrowUp"), TEXT("ArrowLeft"), TEXT("ArrowRight"), TEXT("Tab"), TEXT("Shift+Tab"), TEXT("Ctrl+Z"), TEXT("Ctrl+Y"), TEXT("Ctrl+K"), TEXT("Delete"), TEXT("Ctrl+D"), TEXT("Escape"), TEXT("Enter")};
		static const TCHAR* const Says[] = {TEXT("7"), TEXT("0"), TEXT("-3"), TEXT("12.5"), TEXT("Dock boots"), TEXT(""), TEXT("\u0131 \u0130 \u00df"), TEXT("{who} takes {n}"), TEXT("dock_boots"), TEXT("SELECT * FROM item_def"), TEXT("a \"b\" 'c'"), TEXT("x"), TEXT("The old lighthouse keeper waits at the end of the pier until the last boat is home."), TEXT("50%"), TEXT("1,500")};
		static const FStr* const Type_ = FStr::Intern(TEXT("type"));
		static const FStr* const Heard[] = {FStr::Intern(TEXT("click")), FStr::Intern(TEXT("pointerdown")), FStr::Intern(TEXT("dblclick")), FStr::Intern(TEXT("contextmenu")), FStr::Intern(TEXT("input"))};
		const TSharedRef<FJsonObject> Step = MakeShared<FJsonObject>();
		const auto Pair = [](FVector2f V) { return TArray<TSharedPtr<FJsonValue>>{MakeShared<FJsonValueNumber>(FMath::RoundToInt(V.X)), MakeShared<FJsonValueNumber>(FMath::RoundToInt(V.Y))}; };
		const bool bTyping = Shown->Active && Shown->Active->IsField() && !Shown->Active->Attr(Type_), bOver = All(TEXT(".pop,.veil")).Num() > 0 || Shown->View.Width < 960 && All(TEXT(".lib")).Num() > 0;
		static const TCHAR* const Typing[] = {TEXT("ArrowLeft"), TEXT("ArrowRight"), TEXT("Home"), TEXT("End"), TEXT("Shift+ArrowLeft"), TEXT("Shift+ArrowRight"), TEXT("Shift+Home"), TEXT("Shift+End"), TEXT("ArrowUp"), TEXT("ArrowDown"), TEXT("Shift+ArrowUp"), TEXT("Shift+ArrowDown"), TEXT("Backspace"), TEXT("Delete"), TEXT("Ctrl+A"), TEXT("Enter")};
		if (bTyping && Dice.FRand() < .45f)
		{
			// A press somewhere in the text, or a key for it.
			const FBox2f In = Shown->SeenOf(*Shown->Active);
			const FVector2f At(FMath::Lerp(In.Min.X + 2, In.Max.X - 2, Dice.FRand()), FMath::Lerp(In.Min.Y + 2, In.Max.Y - 2, Dice.FRand()));
			if (Dice.FRand() < .3f && Shown->ElementAt(At) == Shown->Active) Step->SetArrayField(TEXT("at"), Pair(At)); else Step->SetStringField(TEXT("key"), Typing[Dice.RandHelper(UE_ARRAY_COUNT(Typing))]);
			return Step;
		}
		if (const float Roll = Dice.FRand(); Roll < .12f && !bTyping) { Step->SetStringField(TEXT("key"), Keys[Dice.RandHelper(UE_ARRAY_COUNT(Keys))]); return Step; }
		// One of each kind of control has the same chance, however many there are of it.
		TMap<FString, TArray<const FElement*>> Kinds;
		Shown->Update();
		for (const FElement* E : All(TEXT("*")))
		{
			if (E->bDisabled || E->HasClass(FStr::Intern(TEXT("veil")))) continue;
			bool bHears = false;
			for (const FStr* H : Heard) bHears |= E->Hears(H);
			if (bHears && Seen(*E)) Kinds.FindOrAdd(FString(E->Tag->View()) + TEXT(".") + AttrOf(*E, TEXT("class"))).Add(E);
		}
		TArray<FString> Names;
		Kinds.GetKeys(Names);
		const FElement* E = nullptr;
		FVector2f At = FVector2f::ZeroVector;
		for (int32 Try = 0; Try < 40 && Names.Num() && !E; ++Try)
		{
			const TArray<const FElement*>& Same = Kinds[Names[Dice.RandHelper(Names.Num())]];
			const FElement* const One = Same[Dice.RandHelper(Same.Num())];
			At = Shown->SeenOf(*One).GetCenter();
			if (const FElement* Top = Shown->ElementAt(At); Top && One->Contains(Top)) E = One;
		}
		if (!E) { Step->SetStringField(TEXT("key"), TEXT("Escape")); return Step; }
		const float Way = Dice.FRand();
		if (E->IsField() && !E->Attr(Type_)) { Step->SetArrayField(TEXT("at"), Pair(At)); Step->SetStringField(TEXT("text"), Says[Dice.RandHelper(UE_ARRAY_COUNT(Says))]); return Step; }
		if (Way < .06f && !bOver) { Step->SetArrayField(TEXT("wheel"), Pair(At)); Step->SetNumberField(TEXT("steps"), Dice.RandHelper(2) ? -1 : 1); return Step; }
		if (E->Hears(Heard[1]) && Way < .45f) { Step->SetArrayField(TEXT("grab"), Pair(At)); Step->SetArrayField(TEXT("by"), Pair(FVector2f(Dice.FRandRange(-160, 160), Dice.FRandRange(-120, 120)))); return Step; }
		Step->SetArrayField(TEXT("at"), Pair(At));
		if (E->Hears(Heard[3]) && Way > .7f) Step->SetBoolField(TEXT("right"), true);
		else if (E->Hears(Heard[2]) && Way > .6f) Step->SetBoolField(TEXT("double"), true);
		return Step;
	}

	TSharedRef<FJsonObject> FDriver::Step(const FJsonObject& Step, const FString& Folder, const FString& Out)
	{
		const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetObjectField(TEXT("step"), MakeShared<FJsonObject>(Step));
		if (const FString Only = Str(Step, TEXT("only")); !Only.IsEmpty() && Only != TEXT("unreal") || Step.HasField(TEXT("eval"))) return Result;
		const double Begin = FPlatformTime::Seconds();
		double Wait = DateStep ? 700 : 150; // With a date of its own nothing may depend on how fast the steps follow each other, tooltips included.
		Step.TryGetNumberField(TEXT("wait"), Wait);
		Problem.Reset();
		Longest = 0;
		if (const TArray<FElement*> Note = All(TEXT("#toast")); Note.Num()) Note[0]->SetAttr(FStr::Intern(TEXT("hidden")), FStr::Make(TEXT(""))); // Report only what this step says.
		const int32 Known = PageErrors().Num();
		// The file that a person chooses in a dialog. A relative path lies beside the step file.
		FString Given = Str(Step, TEXT("file"));
		if (!Given.IsEmpty() && FPaths::IsRelative(Given)) Given = Folder / Given;
		Shown->Outside.Open = [Given](const FString&, const FString&) { return Given; };
		if (!Out.IsEmpty()) Shown->Outside.Save = [Out](const FString&, const FString&, const FString& Name) { return Out / TEXT("exports") / Name; };

		bool bDone = true;
		FString Value;
		if (DateStep) { OwnDate() = *OwnDate() + DateStep; Shown->LongestWait = .7; }
		const auto Pair = [&Step](const TCHAR* Name, FVector2f& To) { const TArray<TSharedPtr<FJsonValue>>* List; if (!Step.TryGetArrayField(Name, List) || List->Num() != 2) return false; To = FVector2f((float)(*List)[0]->AsNumber(), (float)(*List)[1]->AsNumber()); return true; };
		const FKey Button = Flag(Step, TEXT("right")) ? EKeys::RightMouseButton : EKeys::LeftMouseButton;
		FVector2f At, By;
		if (Pair(TEXT("at"), At)) ClickAt(At, Flag(Step, TEXT("double")) ? 2 : 1, Button);
		if (Pair(TEXT("grab"), At) && Pair(TEXT("by"), By)) DragAt(At, By);
		if (Pair(TEXT("wheel"), At)) { double Steps = 1; Step.TryGetNumberField(TEXT("steps"), Steps); WheelAt(At, (float)Steps); }
		if (Step.TryGetStringField(TEXT("text"), Value) && Shown->Active && Shown->Active->IsField()) { Shown->bSelectAll = true; Frame(); if (Value.IsEmpty()) Key(TEXT("Delete")); else Letters(Value); }
		if (Flag(Step, TEXT("reload"))) Reopen();
		else if (Step.TryGetStringField(TEXT("click"), Value)) bDone = Click(Value, Flag(Step, TEXT("double")) ? 2 : 1, Button);
		else if (!Given.IsEmpty()) Shown->DropFile(Given, FVector2f(Shown->View.Width, Shown->View.Height) / 2);
		if (bDone && Step.TryGetStringField(TEXT("drag"), Value) && Pair(TEXT("by"), By)) bDone = Drag(Value, By);
		if (bDone && Step.TryGetStringField(TEXT("type"), Value)) bDone = Type(Str(Step, TEXT("into")), Value);
		if (bDone && Step.TryGetStringField(TEXT("key"), Value)) bDone = Key(Value);
		if (!bDone) Result->SetStringField(TEXT("error"), Problem);
		Settle(Wait, Flag(Step, TEXT("busy")));
		Result->SetNumberField(TEXT("ms"), FMath::RoundToInt32((FPlatformTime::Seconds() - Begin) * 1000));
		Result->SetNumberField(TEXT("blocked"), FMath::RoundToInt32(Longest * 1000));
		if (Flag(Step, TEXT("list")))
		{
			Result->SetArrayField(TEXT("controls"), List());
			Result->SetArrayField(TEXT("grids"), Grids());
			Result->SetObjectField(TEXT("texts"), Texts());
		}
		if (Step.TryGetStringField(TEXT("shot"), Value) && Renderer && !Shot(Out / Value + TEXT(".png"))) Result->SetStringField(TEXT("error"), Problem);
		if (PageErrors().Num() > Known)
		{
			TArray<TSharedPtr<FJsonValue>> Errors;
			for (int32 I = Known; I < PageErrors().Num(); ++I) Errors.Add(Json(PageErrors()[I]));
			Result->SetArrayField(TEXT("exceptions"), Errors);
		}
		Result->SetStringField(TEXT("message"), Message());
		return Result;
	}
}
