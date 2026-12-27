// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "../Window/SESGPage.h"
#include "UObject/StrongObjectPtr.h"

class FJsonObject;
class FJsonValue;
class FWidgetRenderer;
class SVirtualWindow;
class UTextureRenderTarget2D;

namespace ESG::Page
{
	/**
	 * Uses the editor as a person does: through Slate's events, without a window on the screen, in a time of its own.
	 * It runs the step files of UnrealExtendedSQL/Tests/EditorParity and writes the same results as html.mjs does for the page.
	 */
	class FDriver
	{
	public:
		/** Puts the parts that ask a person in place of the real ones. */
		static FOutside Quiet(const FString& Folder, const FString& Example);

		FDriver(const FOutside& InOutside, FIntPoint InSize, float InScale = 1);
		~FDriver();

		FPage& Page() const { return *Shown; }
		SESGPage& Widget() const { return *Content; }
		/** The next session: the page starts again with what it has kept. */
		void Reopen();
		void Frame(int32 Count = 1);
		/** Lets some time go by, and more until all work has ended. */
		void Settle(double Milliseconds = 0, bool bBusy = false);

		// ---- what a person does. False leaves a reason in Problem ----
		bool Click(const FString& Name, int32 Count = 1, const FKey& Button = EKeys::LeftMouseButton);
		bool Drag(const FString& Name, FVector2f By);
		bool Wheel(const FString& Name, float Steps);
		/** Takes the whole text of a field away and types another one, letter by letter. */
		bool Type(const FString& Name, const FString& Text);
		/** For example Ctrl+Z or Enter. */
		bool Key(const FString& Keys);
		/** Letters for whatever has the keyboard. */
		void Letters(const FString& Text);
		bool Shot(const FString& File);
		/** The same at a place of the page instead of a control. */
		void ClickAt(FVector2f At, int32 Count = 1, const FKey& Button = EKeys::LeftMouseButton);
		void DragAt(FVector2f At, FVector2f By);
		void WheelAt(FVector2f At, float Steps);
		/** Something that a person could do now, as a step. */
		TSharedRef<FJsonObject> Idea(FRandomStream& Dice) const;

		/** A step of a step file with its result. Folder is where the paths in the step begin. */
		TSharedRef<FJsonObject> Step(const FJsonObject& Step, const FString& Folder, const FString& Out);

		// ---- what is to be seen ----
		/** The control with this name: its data mark or #id. */
		FElement* Find(const FString& Name) const;
		/** All elements that a selector finds. */
		TArray<FElement*> All(const FString& Selector) const { return All(*Shown, Selector); }
		static TArray<FElement*> All(const FPage& Page, const FString& Selector);
		static FString NameOf(const FElement& E);
		/** The words of an element as they are to be seen. */
		static FString Words(const FElement& E);
		FString Message() const;
		TArray<TSharedPtr<FJsonValue>> List() const;
		TArray<TSharedPtr<FJsonValue>> Grids() const;
		TSharedRef<FJsonObject> Texts() const;

		FString Problem;
		FOutside Outside;
		/** The date stands still during a step and goes on so many milliseconds with the next one. */
		double DateStep = 0;

	private:
		void Open();
		void Close();
		FElement* Need(const FString& Name);
		/** Brings a control into view. The point is the middle of what is to be seen of it. */
		bool Aim(FElement& E, FVector2f& At);
		void MoveTo(FVector2f Point, const TSet<FKey>& Held = {});
		void Send(FVector2f Point, const FKey& Button, bool bDown, bool bTwice);
		bool Seen(const FElement& E) const;
		bool Ask(const TCHAR* Question) const;

		TSharedPtr<FPage> Shown;
		TSharedPtr<SESGPage> Content;
		TSharedPtr<SVirtualWindow> Surface;
		TSharedPtr<FWidgetRenderer> Renderer;
		TStrongObjectPtr<UTextureRenderTarget2D> Target;
		FIntPoint Size;
		float Scale;
		double Time = 0, Began = 0, Longest = 0;
		FVector2f Pointer = FVector2f::ZeroVector;
	};
}
