// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESGLayout.h"
#include "Rendering/SlateRenderTransform.h"

namespace ESG::Page
{
	class IProfileDocument;

	/** What the page needs from the editor around it. The tests bring their own. */
	struct FOutside
	{
		TFunction<void(const FString&)> Copy;
		/** Answers with the path of a file, or nothing. */
		TFunction<FString(const FString& Title, const FString& Kinds)> Open;
		TFunction<FString(const FString& Title, const FString& Kinds, const FString& Name)> Save;
		/** Makes a file writable that source control holds. */
		TFunction<bool(const FString& Path)> CheckOut;
		/** The names of the engine and of the project. Without them the page behaves as in a browser. */
		FString Engine, Project;
		/** The path of a picture asset that the user picks, or nothing. */
		TFunction<FString(const FString& Now)> PickAsset;
		TFunction<bool(const FString& Asset)> HasAsset;
		TFunction<void(const FString& Asset)> ShowAsset;
		/** The picture of an asset, as many pixels wide and high as asked. */
		TFunction<bool(const FString& Asset, int32 Size, TArray<FColor>& Pixels)> Picture;
		/** Holds the drafts and the list of recent files. */
		FString Folder;
		/** A project can supply one Workbench document in place of standalone database files. */
		TSharedPtr<IProfileDocument> Profile;
		static FOutside Real();
		/** What the window in the editor takes. A test puts its own in place. */
		static TFunction<FOutside()>& Source();
	};

	/** A pointer or key press with the keys that are held. */
	struct FHeld { bool bShift = false, bCtrl = false, bAlt = false; };

	/** The document, its styles and its clock. It stands in for the browser. */
	class FPage
	{
	public:
		explicit FPage(FOutside InOutside);
		~FPage();
		FPage(const FPage&) = delete;
		/** The one whose script runs. There is one at a time. */
		static FPage* Get();

		void Start();
		void Resize(float W, float H, float InScale);
		/** Everything that is due: timers, frames, moving styles. Seconds only grow. */
		void Tick(double Seconds);
		/** Styles and places are right after this. */
		void Update();
		bool TakeDirty() { const bool bWas = bDirty; bDirty = false; return bWas; }
		/** The painter has to find out again how far each element reaches. */
		bool bReach = true;
		bool IsMoving() const { return Moving.Num() > 0 || Frames.Num() > 0; }
		/** The script waits for a dialog of the editor, which goes on drawing the windows behind it. Until then the page stands still. */
		bool IsWaiting() const { return Depth > 0; }
		/** A thumbnail that the painter misses. Loading an asset can take long and open a window, so it happens between two frames. */
		struct FWish { FString Asset; int32 Size; uint64 Key; };
		TArray<FWish> Wishes;
		/** Seconds until the next timer. */
		double NextTimer() const;

		// ---- what the user does ----
		void PointerMove(FVector2f At, FHeld Held);
		void PointerLeave();
		void PointerDown(int32 Button, FHeld Held, int32 Count = 1);
		void PointerUp(int32 Button, FHeld Held);
		void PointerCancel();
		bool Wheel(float Delta, FHeld Held);
		/** Answers whether the page used the key. */
		bool KeyDown(const FString& Key, FHeld Held, bool bRepeat = false);
		void KeyUp(const FString& Key, FHeld Held);
		/** Arrows, page and end keys scroll what is around the focus. */
		bool ScrollByKey(const FString& Key);
		void Type(FElement& Field, const FString& Text);
		/** Takes back what was typed into a field, or brings it again. */
		bool Untype(FElement& Field, bool bAgain);
		void Leave();
		void DropFile(const FString& Path, FVector2f At);
		bool AskToClose();

		// ---- places ----
		FElement* ElementAt(FVector2f At);
		FSlateRenderTransform ToScreen(const FElement& E);
		FBox2f RectOf(const FElement& E);
		/** What of an element is to be seen, cut by everything that scrolls around it. */
		FBox2f SeenOf(const FElement& E);
		/** Nearest moves as little as needed. Focus moves what is out of sight to the middle. */
		enum class EShow : uint8 { Nearest, Middle, Focus };
		void ScrollIntoView(FElement& E, EShow How) { Reveal(E, [&] { return RectOf(E); }, How); }
		/** The same for a part of an element. */
		void Reveal(FElement& E, TFunctionRef<FBox2f()> Part, EShow How);
		void ScrollBy(FElement& E, float X, float Y);
		/** How far something can be scrolled, in whole pixels. */
		FVector2f ScrollRoom(const FElement& E);
		/** The element whose scroll bar lies here. */
		FElement* BarAt(FVector2f At, bool& bDown);
		static FVector2f StickyShift(const FElement& E);
		static FSlateRenderTransform MovesOf(const FElement& E);

		// ---- text in a field, ESGCaret.cpp. Letters are counted from 0, and a caret stands in front of its letter ----
		/** Where the letters of a field with one line begin, on their base line. */
		FVector2f TextStart(const FElement& Field, const FShaped& Text);
		/** A place seen from the corner of the field. In a text area it does not know what is scrolled away. */
		FBox2f CaretBox(const FElement& Field, int32 Letter);
		int32 LetterAt(const FElement& Field, FVector2f At);
		/** So many lines further down, or up. */
		int32 LetterBeside(const FElement& Field, int32 Letter, int32 Lines);
		int32 LineEnd(const FElement& Field, int32 Letter, bool bEnd);
		TPair<int32, int32> WordAt(const FElement& Field, int32 Letter) const;
		void SetCaret(int32 From, int32 To, bool bKeepWish = false);

		// ---- script ----
		/** Calls the script. What it throws is reported, and what it left for later runs after it. */
		void Guard(TFunctionRef<void()> Work);
		bool Dispatch(FEvent& Event, FTarget& To);
		bool Fire(FTarget& To, const TCHAR* Type, bool bBubbles = true);
		void Click(FElement& E, FHeld Held = FHeld(), int32 Count = 1);
		void Focus(FElement* E, bool bSeen);
		FVal HostOf(const TCHAR* Name);
		FVal Make(FStr* Name, const FVal* Args, int32 Num);

		void Changed() { bDirty = true; }
		void StylesChanged() { bStyles = true; bDirty = true; }
		void PlacesChanged() { bPlaces = true; bDirty = true; }
		void Forget(FElement& E);
		void Forget(FTextNode& T);
		/** Styles of elements that change over time. */
		void StartMotion(FElement& E, const TSharedPtr<const FStyle>& From, const TSharedRef<const FStyle>& To);

		FOutside Outside;
		FSheet Sheet;
		FView View;
		FFonts& Fonts;
		FLayout Layout;
		float Scale = 1;
		TRef<FElement> Html, Body;
		TRef<FTarget> Window, Document;
		TRef<FElement> Active;
		TRef<FElement> Hovered;
		/** Where the user was last. The Tab key goes on from there when nothing has the focus. bPast means from behind it. */
		TRef<FElement> Went;
		bool bPast = false;
		/** What was pressed last. Without a focus the keys scroll what is around it. */
		TRef<FElement> Struck;
		/** Set when the script asks for the whole text of a field. */
		bool bSelectAll = false;
		/** What is chosen in the field with the focus: from where it was begun to where the caret stands. */
		struct FCaret { int32 From = 0, To = 0; double Since = 0; float Wish = -1; bool bShown = false; } Caret;
		FVector2f Pointer = FVector2f(-1, -1);
		ECursor Cursor = ECursor::Default;
		FString Title;
		FString Hash;
		double Now = 0;
		/** Timers that wait longer than this never ring. A test that stops the clock sets it. */
		double LongestWait = 1e9;
		int32 StyledCount = 0;

		struct FTimer { int32 Id; double Due; FVal Call; };
		TArray<FTimer> Timers;
		TArray<FTimer> Frames;
		TArray<FVal> Later;
		TArray<struct FObserver*> Observers;
		int32 NextId = 1;

	private:
		/** What is scrolled, with the box or text at the top of what it shows. The scroll follows that one when something above it grows or goes. */
		struct FStay { FElement* In = nullptr; FNode* Box = nullptr; float At = 0; bool bWaits = false, bReshaped = false; };
		void StyleTree(FElement& E, const TSharedPtr<const FStyle>& Parent, bool bAll);
		void StyleOne(FElement& E, const TSharedPtr<const FStyle>& Parent);
		void PseudoOf(FElement& E, EPseudo Pseudo, TRef<FElement>& Slot);
		void AdvanceMotions();
		bool Observe();
		void Hover(FElement* E);
		void RunLater();
		void SetActive(FElement* E, bool bOn);
		static ECursor CursorOf(const FElement& E);
		/** What is switched off or hidden cannot keep the focus. */
		void CheckFocus();
		void Write(FElement& Field, const FString& Text);
		void FixScroll(FElement& E, bool& bChanged);
		void Follow(FElement& E);
		void Remember(FStay& Stay);
		void Settle();

		bool bDirty = true, bStyles = true, bPlaces = true, bUpdating = false, bReady = false;
		int32 Depth = 0;
		TRef<FElement> Pressed[3];
		int32 Buttons = 0;
		bool bKeyboard = false;
		TArray<FElement*> Moving;
		TArray<FStay> Stays;
		/** Layouts so far. */
		int32 Laps = 0;
		double Clicked = 0;
	};

	/** Values on their way from one style to another. */
	struct FMotion
	{
		struct FWay { FMotionOf How; double Begin = 0; TSharedPtr<const FStyle> From; };
		TArray<FWay> Ways;
		struct FShow { FPlay Play; double Begin = 0; TArray<TPair<float, TSharedPtr<const FStyle>>> Frames; TArray<TArray<EProp>> Props; bool bOver = false; };
		TArray<FShow> Shows;
	};
}
