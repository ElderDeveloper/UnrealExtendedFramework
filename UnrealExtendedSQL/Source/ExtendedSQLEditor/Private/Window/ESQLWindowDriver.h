// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "ESQLWindow.h"

class FWidgetRenderer;
class SVirtualWindow;
class UTextureRenderTarget2D;

namespace ESQL::Window
{
	/** A copy of a project folder that a test may change. The folder is removed at the end. */
	class FProjectCopy
	{
	public:
		/** Without a folder: Samples/Expedition, else the test host's Database/Expedition. */
		explicit FProjectCopy(const FString& From = {});
		~FProjectCopy();
		FProjectCopy(const FProjectCopy&) = delete;
		FProjectCopy& operator=(const FProjectCopy&) = delete;

		FString Root, Source, Work;
		FESQLWorkbench Bench() const { return FESQLWorkbench(Source, Work); }
		/** The text of a file below the project folder. Empty when there is none. */
		FString Read(const FString& Relative) const;
		bool Write(const FString& Relative, const FString& Text) const;
	};

	/** Uses the window as a person does: real pointer and key events, real layout, any size. It needs no desktop window.
	 * With a renderer it takes pictures, without one everything else works the same.
	 *
	 * FProjectCopy Project;
	 * FDriver Driver(Project);
	 * TestTrue(TEXT("Search"), Driver.Type(TEXT("#treeFind"), TEXT("mis")) && Driver.Has(TEXT("open:mission")) && !Driver.Has(TEXT("open:perk"))); */
	class FDriver
	{
	public:
		explicit FDriver(const FOptions& Options, FIntPoint Size = FIntPoint(1600, 960));
		explicit FDriver(const FProjectCopy& Project, FIntPoint Size = FIntPoint(1600, 960));
		/** Options for a window that opens no dialogs and no programs of the desktop. */
		static FOptions Quiet(const FESQLWorkbench& Bench);
		~FDriver();

		FWindow& Window() const { return *Shown; }
		/** The root widget, for a check that looks deeper. */
		TSharedRef<SWidget> Root() const { return Content.ToSharedRef(); }

		// One user action each, followed by the frames the window needs. False when the control is missing or disabled. Error() says why.
		bool Click(const FString& Id, bool bDouble = false);
		bool RightClick(const FString& Id);
		/** From is a place in the control, in its own pixels. By default its middle. */
		bool Drag(const FString& Id, FVector2f Way, FVector2f From = FVector2f(-1, -1));
		bool Wheel(const FString& Id, float Steps);
		/** Replaces the text of an input, and reports the change as Enter would. */
		bool Type(const FString& Id, const FString& Text);
		/** Types without the final change, as a user who is still typing. */
		bool Write(const FString& Id, const FString& Text);
		/** Opens a select and clicks the entry with this value or text. */
		bool Pick(const FString& Id, const FString& Choice);
		/** "Enter", "Ctrl+S", "ArrowDown", "Ctrl+Shift+Z". Goes to the control with the keyboard. */
		bool Key(const FString& Keys);

		// What is on the screen
		TSharedPtr<FControl> Find(const FString& Id) const;
		bool Has(const FString& Id) const { return Find(Id).IsValid(); }
		bool IsDisabled(const FString& Id) const;
		FString Value(const FString& Id) const;
		FString Label(const FString& Id) const;
		/** All words in a part of the window: "work", "details", "modal" ... */
		FString Words(const FString& Area) const;
		/** The control with the keyboard. */
		FString Focused() const;
		const FString& Error() const { return Problem; }

		/** Layout, tick and paint. */
		void Frame(int32 Count = 1);
		/** Frames until the window has nothing left to do, or for Patience seconds. */
		void Settle();
		/** How long an action waits for background requests. Make it short to act while one runs. */
		double Patience = 10;
		void Resize(FIntPoint NewSize);
		/** Closes the window and opens it again on the same project, as the next session does. */
		void Reopen();
		bool Shot(const FString& File);

		/** Every visible control with area, kind, id, label, value and state, in the order of the page. */
		TArray<TSharedPtr<FJsonValue>> List() const;
		/** The plain text of each part of the window. Inputs and tables are compared on their own. */
		TSharedRef<FJsonObject> Texts() const;
		/** The words of every visible table, at most 200 rows. */
		TArray<TSharedPtr<FJsonValue>> Grids() const;
		/** The longest time, in seconds, that the editor could not answer without a sign of work. Set it to zero to start again. */
		double Longest = 0;

		/** One step of a step file, {"click": "tab:schema", "list": true, "shot": "02-schema"}. Returns its result, with "ms" for the whole step, "blocked" for Longest, and the time and number of the tool's "requests". */
		TSharedRef<FJsonObject> Step(const FJsonObject& Step, const FString& Out);

	private:
		struct FStall;
		TSharedPtr<SVirtualWindow> Surface;
		TSharedPtr<SWidget> Content;
		TSharedPtr<FWindow> Shown;
		TSharedPtr<FWidgetRenderer> Renderer;
		TStrongObjectPtr<UTextureRenderTarget2D> Target;
		FIntPoint Size;
		FVector2f Pointer = FVector2f(-10, -10);
		double Time = 0;
		FString Problem;

		void Open(const FOptions& Options);
		void MakeTarget();
		TSharedPtr<FControl> Need(const FString& Id, bool bUsable = true);
		/** Scrolls to a widget and returns its middle. A long list can make the widget again on the way, so take the one it leaves. */
		bool Aim(TSharedRef<SWidget>& Widget, FVector2f& Point);
		bool Press(const TSharedRef<SWidget>& Widget, const FKey& Button, bool bDouble);
		void MoveTo(FVector2f Point, const TSet<FKey>& Held);
	};
}

#endif
