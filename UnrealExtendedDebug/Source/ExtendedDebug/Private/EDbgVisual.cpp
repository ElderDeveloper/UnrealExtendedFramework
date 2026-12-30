// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EDbgInspect.h"

#if EXTENDED_DEBUG_ENABLED

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "EDbgSettings.h"
#include "EDbgSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformProperties.h"
#include "HAL/PlatformTime.h"
#include "HighResScreenshot.h"
#include "ImageUtils.h"
#include "Json/EFJsonTypes.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

bool FEDbgVisualScenario::IsValid() const
{
	if (!EDbgScenario::IsIdentifier(Id) || !EDbgScenario::IsIdentifier(Camera) || !EDbgScenario::IsIdentifier(Graphics)
		|| Platform != FPlatformProperties::PlatformName() || Size.X <= 0 || Size.Y <= 0 || Size.X > 8192 || Size.Y > 8192
		|| int64(Size.X) * Size.Y > 8388608 || Masks.Num() > 32
		|| !FMath::IsFinite(AllowedFraction) || AllowedFraction < 0 || AllowedFraction > 1
		|| !FMath::IsFinite(SettleSeconds) || SettleSeconds < 0 || SettleSeconds > 10) return false;
	for (const FIntRect& Mask : Masks)
	{
		if (Mask.Min.X < 0 || Mask.Min.Y < 0 || Mask.Max.X > Size.X || Mask.Max.Y > Size.Y
			|| Mask.Min.X >= Mask.Max.X || Mask.Min.Y >= Mask.Max.Y) return false;
	}
	return true;
}

static TBitArray<> ExcludedPixels(const FEDbgVisualScenario& Scenario)
{
	TBitArray<> Excluded(false, Scenario.Size.X * Scenario.Size.Y);
	for (const FIntRect& Mask : Scenario.Masks)
	{
		for (int32 Y = Mask.Min.Y; Y < Mask.Max.Y; ++Y)
		{
			Excluded.SetRange(Y * Scenario.Size.X + Mask.Min.X, Mask.Width(), true);
		}
	}
	return Excluded;
}

bool FEDbgImageComparison::Compare(const FEDbgVisualScenario& Scenario, TConstArrayView<FColor> Reference,
	TConstArrayView<FColor> Current, FEDbgImageComparison& Out)
{
	Out = FEDbgImageComparison();
	if (!Scenario.IsValid() || Reference.Num() != Scenario.Size.X * Scenario.Size.Y || Current.Num() != Reference.Num())
		return false;

	const TBitArray<> Excluded = ExcludedPixels(Scenario);
	Out.Difference.SetNumUninitialized(Current.Num());
	for (int32 Index = 0; Index < Current.Num(); ++Index)
	{
		if (Excluded[Index])
		{
			Out.Difference[Index] = FColor(39, 66, 90);
			continue;
		}
		const auto& A = Reference[Index];
		const auto& B = Current[Index];
		const int32 Delta = FMath::Max3(FMath::Abs(A.R - B.R), FMath::Abs(A.G - B.G), FMath::Abs(A.B - B.B));
		const bool bDifferent = Delta > Scenario.ChannelTolerance;
		Out.Difference[Index] = bDifferent ? FColor(255, 64, 32) : FColor::Black;
		++Out.Compared;
		if (bDifferent) ++Out.Changed;
	}
	if (!Out.Compared) return false;
	Out.bPassed = double(Out.Changed) / Out.Compared <= Scenario.AllowedFraction;
	return true;
}

bool FEDbgInspect::ConfigureVisual(const FEDbgVisualScenario& Scenario, TArray<FColor> Approved, TFunction<bool()> Check)
{
	if (bShutdown || bPending || !IsInGameThread() || !UEDbgSettings::Get()->bEnabled || !Scenario.IsValid() || !Check
		|| (!Approved.IsEmpty() && Approved.Num() != Scenario.Size.X * Scenario.Size.Y)) return false;
	// Check coverage even when creating the initial baseline. Overlapping masks can hide every pixel.
	if (!Scenario.Masks.IsEmpty() && ExcludedPixels(Scenario).Find(false) == INDEX_NONE) return false;
	// Back-buffer alpha can be zero. The RGB comparison and the exported evidence must agree.
	for (FColor& Pixel : Approved) Pixel.A = 255;
	Visual = Scenario;
	Reference = MoveTemp(Approved);
	Ready = MoveTemp(Check);
	Candidate.Empty();
	Comparison = FEDbgImageComparison();
	bReviewed = false;
	ReviewFile.Reset();
	VisualStatus = Reference.IsEmpty() ? TEXT("No approved reference.") : TEXT("Ready to compare.");
	return true;
}

bool FEDbgInspect::RequestVisual(UEDbgSubsystem* Debug)
{
	if (bShutdown || !IsInGameThread() || !UEDbgSettings::Get()->bEnabled || bPending || !Ready || !Debug
		|| Debug->GetInspector().Get() != this || !GEngine) return false;
	// Screenshot delegates are process-wide. A shared PIE process cannot attribute this request safely.
	auto* Game = Debug->GetGameInstance();
	if (!Game || !Game->GetGameViewportClient() || Game->GetGameViewportClient() != GEngine->GameViewport) return false;
	for (const auto& Context : GEngine->GetWorldContexts())
	{
		if (Context.OwningGameInstance && Context.OwningGameInstance != Game)
		{
			VisualStatus = TEXT("Use a separate process for each visual test.");
			return false;
		}
	}
	Owner = Debug;
	bRestoreWatches = Debug->AreWatchesVisible();
	bRestoreMenu = Debug->IsMenuOpen();
	bPending = true;
	bReviewed = false;
	bReceived = false;
	ReviewFile.Reset();
	Candidate.Empty();
	Comparison = FEDbgImageComparison();
	Deadline = FPlatformTime::Seconds() + 20.0;
	SettledSince = -1;
	VisualStatus = TEXT("Waiting for the scene and screenshot slot.");
	Debug->SetWatchesVisible(false);
	if (bRestoreMenu) Debug->CloseMenu();
	return true;
}

void FEDbgInspect::TickVisual(UEDbgSubsystem* Debug, double Now)
{
	if (Owner.Get() != Debug || Debug->IsMenuOpen() || Debug->AreWatchesVisible() || !UEDbgSettings::Get()->bEnabled)
	{
		VisualStatus = TEXT("Capture cancelled.");
		Candidate.Empty();
		EndCapture();
		return;
	}
	if (bReceived)
	{
		if (Candidate.IsEmpty()) VisualStatus = TEXT("Unexpected screenshot dimensions.");
		else if (Reference.IsEmpty()) VisualStatus = TEXT("No approved reference. Review this image before accepting it.");
		else if (!FEDbgImageComparison::Compare(Visual, Reference, Candidate, Comparison))
		{
			VisualStatus = TEXT("No comparable pixels.");
			Candidate.Empty();
		}
		else
		{
			VisualStatus = FString::Printf(TEXT("%s   %d / %d pixels changed   (%.3f%%)"),
				Comparison.bPassed ? TEXT("PASS") : TEXT("FAIL"), Comparison.Changed, Comparison.Compared,
				100.0 * Comparison.Changed / Comparison.Compared);
		}
		EndCapture();
		return;
	}
	if (Now >= Deadline)
	{
		VisualStatus = TEXT("Scene not ready, screenshot busy, or capture timed out.");
		EndCapture();
		return;
	}
	if (Screenshot.IsValid())
	{
		// Do not leave the global screenshot delegate bound after another capture took the slot.
		if (!FScreenshotRequest::IsScreenshotRequested() || FScreenshotRequest::GetFilename() != RequestPath)
		{
			VisualStatus = TEXT("Screenshot request interrupted.");
			EndCapture();
		}
		return;
	}
	auto* Game = Debug->GetGameInstance();
	auto* Viewport = Game ? Game->GetGameViewportClient() : nullptr;
	auto Check = Ready;
	const auto* CaptureDelegate = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenshotDelegate"));
	if (!Viewport || !GEngine || GEngine->GameViewport != Viewport || !Viewport->Viewport
		|| Viewport->Viewport->GetSizeXY() != Visual.Size || (CaptureDelegate && !CaptureDelegate->GetInt())
		|| GIsHighResScreenshot || FScreenshotRequest::IsScreenshotRequested() || !Check || !Check())
	{
		SettledSince = -1;
		return;
	}
	if (SettledSince < 0)
	{
		SettledSince = Now;
		return;
	}
	if (Now - SettledSince < Visual.SettleSeconds || bShutdown || !bPending || FScreenshotRequest::IsScreenshotRequested()) return;
	RequestPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ExtendedDebug/Visual")
		/ (FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".png")));
	if (!EFJson::IsFileAccessAllowed(RequestPath, true, TEXT("Debug.Capture")))
	{
		VisualStatus = TEXT("Screenshot access denied.");
		EndCapture();
		return;
	}
	Screenshot = UGameViewportClient::OnScreenshotCaptured().AddSP(AsShared(), &FEDbgInspect::Captured);
	FScreenshotRequest::RequestScreenshot(RequestPath, false, false);
}

void FEDbgInspect::Captured(int32 Width, int32 Height, const TArray<FColor>& Pixels)
{
	if (!bPending || bReceived || FScreenshotRequest::GetFilename() != RequestPath) return;
	if (Width == Visual.Size.X && Height == Visual.Size.Y && Pixels.Num() == Width * Height)
	{
		Candidate = Pixels;
		for (FColor& Pixel : Candidate) Pixel.A = 255;
	}
	bReceived = true;
	UGameViewportClient::OnScreenshotCaptured().Remove(Screenshot);
	Screenshot.Reset();
}

void FEDbgInspect::EndCapture()
{
	if (Screenshot.IsValid())
	{
		UGameViewportClient::OnScreenshotCaptured().Remove(Screenshot);
		Screenshot.Reset();
	}
	if (!bReceived && !RequestPath.IsEmpty() && FScreenshotRequest::IsScreenshotRequested()
		&& !GIsHighResScreenshot && FScreenshotRequest::GetFilename() == RequestPath)
	{
		FScreenshotRequest::Reset();
	}
	bPending = false;
	RequestPath.Reset();
	auto* Debug = Owner.Get();
	Owner.Reset();
	if (Debug)
	{
		Debug->SetWatchesVisible(bRestoreWatches);
		if (!bShutdown && bRestoreMenu && !Debug->IsMenuOpen() && UEDbgSettings::Get()->bEnabled) Debug->OpenMenu();
	}
}

bool FEDbgInspect::ExportImages()
{
	const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ExtendedDebug/Visual")
		/ FGuid::NewGuid().ToString(EGuidFormats::Digits));
	const FString Page = Folder / TEXT("review.html");
	auto Allowed = [](const FString& Path) { return EFJson::IsFileAccessAllowed(Path, true, TEXT("Debug.VisualReview")); };
	if (!Allowed(Page) || !IFileManager::Get().MakeDirectory(*Folder, true)) return false;
	const FString Conditions = Folder / TEXT("scenario.json");
	if (!Allowed(Conditions)) return false;
	auto Data = MakeShared<FJsonObject>();
	Data->SetNumberField(TEXT("version"), 1);
	Data->SetStringField(TEXT("scenario"), Visual.Id);
	Data->SetStringField(TEXT("camera"), Visual.Camera);
	Data->SetStringField(TEXT("graphics"), Visual.Graphics);
	Data->SetStringField(TEXT("platform"), Visual.Platform);
	Data->SetNumberField(TEXT("width"), Visual.Size.X);
	Data->SetNumberField(TEXT("height"), Visual.Size.Y);
	Data->SetNumberField(TEXT("channel_tolerance"), Visual.ChannelTolerance);
	Data->SetNumberField(TEXT("allowed_fraction"), Visual.AllowedFraction);
	Data->SetNumberField(TEXT("settle_seconds"), Visual.SettleSeconds);
	Data->SetStringField(TEXT("outcome"), Reference.IsEmpty() ? TEXT("missing_reference") : Comparison.bPassed ? TEXT("passed") : TEXT("failed"));
	TArray<TSharedPtr<FJsonValue>> Masks;
	for (const FIntRect& Mask : Visual.Masks)
	{
		TArray<TSharedPtr<FJsonValue>> Coords;
		for (const auto C : {Mask.Min.X, Mask.Min.Y, Mask.Max.X, Mask.Max.Y}) Coords.Add(MakeShared<FJsonValueNumber>(C));
		Masks.Add(MakeShared<FJsonValueArray>(Coords));
	}
	Data->SetArrayField(TEXT("masks"), Masks);
	if (!FFileHelper::SaveStringToFile(EFJson::ObjectToString(Data, true), *Conditions,
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) return false;
	FString Html = TEXT("<!doctype html><meta charset=utf-8><title>Visual review</title><style>body{background:#141920;color:white;font:16px system-ui}main{display:flex}figure{margin:4px;flex:1}img{width:100%}a{color:white}</style>");
	Html += FString::Printf(TEXT("<h1>%s</h1><p>%s / %s / %s / %dx%d / RGB tolerance %d / allowed %.4f%%</p><p>%s</p><main>"),
		*Visual.Id, *Visual.Platform, *Visual.Camera, *Visual.Graphics, Visual.Size.X, Visual.Size.Y,
		int32(Visual.ChannelTolerance), Visual.AllowedFraction * 100.0, *VisualStatus);
	auto Image = [&](const TCHAR* Label, const TArray<FColor>& Pixels)
	{
		if (Pixels.IsEmpty()) return true;
		const FString Name = FString(Label) + TEXT(".png");
		const FString Path = Folder / Name;
		if (!Allowed(Path)) return false;
		TArray64<uint8> PNG;
		FImageUtils::PNGCompressImageArray(Visual.Size.X, Visual.Size.Y, TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), PNG);
		if (PNG.IsEmpty() || !FFileHelper::SaveArrayToFile(PNG, *Path)) return false;
		Html += FString::Printf(TEXT("<figure><a href='%s'><img src='%s'>%s</a></figure>"), *Name, *Name, Label);
		return true;
	};
	if (!Image(TEXT("Reference"), Reference) || !Image(TEXT("Current"), Candidate) || !Image(TEXT("Difference"), Comparison.Difference)) return false;
	Html += TEXT("</main><p>Orange indicates changes over tolerance. Blue marks excluded regions.</p>");
	if (!FFileHelper::SaveStringToFile(Html, *Page, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) return false;
	ReviewFile = Page;
	return true;
}

bool FEDbgInspect::OpenReview()
{
	if (bShutdown || bPending || !IsInGameThread() || !UEDbgSettings::Get()->bEnabled || Candidate.IsEmpty()) return false;
	if (ReviewFile.IsEmpty() && !ExportImages()) return false;
	if (!EFJson::IsFileAccessAllowed(ReviewFile, false, TEXT("Debug.VisualReview")) || !FPaths::FileExists(ReviewFile)) return false;
	FPlatformProcess::LaunchFileInDefaultExternalApplication(*ReviewFile);
	bReviewed = true;
	return true;
}

bool FEDbgInspect::AcceptReviewedImage()
{
	if (bShutdown || bPending || !bReviewed || Candidate.IsEmpty() || !IsInGameThread() || !UEDbgSettings::Get()->bEnabled) return false;
	Reference = MoveTemp(Candidate);
	Comparison = FEDbgImageComparison();
	bReviewed = false;
	VisualStatus = TEXT("Reviewed reference accepted for this session.");
	return true;
}
#endif
