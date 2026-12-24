// Copyright Moon Punch Games. All Rights Reserved.

#pragma once

#include "Studio/EAnimStudioContext.h"
#include "EditorUndoClient.h"
#include "Widgets/SCompoundWidget.h"

class SBox;
class SScrollBox;
class SDockTab;
class FSpawnTabArgs;

class SEAnimStudio final : public SCompoundWidget, public FEditorUndoClient
{
public:
	inline static const FName TabId{TEXT("ExtendedAnimation.Studio")};
	static TSharedRef<SDockTab> Spawn(const FSpawnTabArgs& Args);
	SLATE_BEGIN_ARGS(SEAnimStudio) : _Testing(false) {}
		SLATE_ARGUMENT(bool, Testing)
	SLATE_END_ARGS()
	void Construct(const FArguments& Args);
	virtual ~SEAnimStudio() override;
	virtual void Tick(const FGeometry& Geometry, double Now, float Delta) override;
	virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Key) override;
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual bool MatchesContext(const FTransactionContext& Context,const TArray<TPair<UObject*,FTransactionObjectEvent>>& Objects) const override;
	virtual void PostUndo(bool bSuccess) override;
	virtual void PostRedo(bool bSuccess) override { PostUndo(bSuccess); }

#if WITH_DEV_AUTOMATION_TESTS
	friend class FEAnimStudioNativeTest;
	TSharedRef<EAnimStudio::FStudioContext> Document() const { return C; }
	void FlushForTest() { Refresh(); RenderScreen(); }
#endif
private:
	struct FSnapshot
	{
		TStrongObjectPtr<UObject> Source, Baseline;
		FDateTime Revision;
	};
	TSharedRef<EAnimStudio::FStudioContext> C = MakeShared<EAnimStudio::FStudioContext>();
	TMap<UObject*, FSnapshot> Documents;
	TMap<FName, TPair<FName,FName>> Selections;
	TSharedPtr<SWidget> Viewport;
	TSharedPtr<SScrollBox> Rail;
	TSharedPtr<SBox> Canvas;
	TSharedPtr<SBox> OverlayPanel;
	TSharedPtr<SWidget> LastFocus;
	bool bTesting = false, bRedraw = true, bRecompile = false, bSolo = false;
	// Bring the selected row into view, and start on its name, after the next rebuild.
	bool bReveal = false, bNameNext = false;
	bool bHadFocus = false, bWasPlaying = false, bEntered = false;
	TWeakPtr<SWidget> EditedField;
	FString EditedText;
	TWeakPtr<SScrollBox> RevealedRows;
	int32 RevealFrames = 0;
	// Row order last shown for each list, to keep the place of a record whose ID is gone.
	TMap<TPair<FName,FName>,TArray<FName>> SeenRows;
	float Width = 1440, Height = 900;
	void Open(UObject* Object);
	void Navigate(FName Screen);
	void Select(FName List,FName Id);
	void ApplySelection();
	void Snapshot(UObject* Object);
	void Resolve();
	void Refresh();
	void CompileDocument();
	static bool ApplyDefaultProfile(UEAnimMotionProgram& Program,const UEAnimSettings& Settings);
	void OnChanged(UObject* Object,FPropertyChangedEvent& Change);
	void Play();
	void Record();
	void Reimport();
	void Edit(EAnimEditor::EChange Operation,FName NewId = NAME_None);
	void Save(bool bAs = false);
	void Restore();
	void Diff();
	enum class EStarter : uint8 { Blank, Character, Atlas };
	void Create(UClass* FactoryClass,EStarter Starter = EStarter::Blank);
	void Popup(const FString& Caption,TSharedRef<SWidget> Widget,float PopupWidth = 520);
	void ClosePopup();
	void Pick();
	void ScreensMenu();
	int32 GuidePhase() const;
	void Guide();
	void Checklist();
	void RenderScreen();
	bool HoldsInput();
	void KeepFocus();
	void RevealSelection();
	TSharedRef<SWidget> Header();
	TSharedRef<SWidget> Toolbar();
	TSharedRef<SWidget> Navigation();
	TSharedRef<SWidget> Footer();
	TSharedRef<SWidget> Body();
	TSharedRef<SWidget> PreviewPanel();
	TSharedRef<SWidget> Inspector();
	TSharedRef<SWidget> Profile();
};
