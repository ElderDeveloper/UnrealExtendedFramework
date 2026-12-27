// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "../Dom/ESGDocument.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "ContentBrowserModule.h"
#include "DesktopPlatformModule.h"
#include "EditorDirectories.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformApplicationMisc.h"
#include "IContentBrowserSingleton.h"
#include "IDesktopPlatform.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/App.h"
#include "Misc/EngineVersion.h"
#include "Misc/ObjectThumbnail.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "SourceControlHelpers.h"

namespace ESG::Page
{
	namespace
	{
		FAssetData AssetOf(const FString& Path)
		{
			if (!Path.StartsWith(TEXT("/"))) return FAssetData();
			const FSoftObjectPath Object(Path.Contains(TEXT(".")) ? Path : Path + TEXT(".") + FPaths::GetBaseFilename(Path));
			const IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
			// The list of saved assets answers at once. An asset in memory is asked for everything about it, and a list of records asks for hundreds.
			if (const FAssetData Saved = Registry.GetAssetByObjectPath(Object, true); Saved.IsValid()) return Saved;
			// One that is not saved yet. A deleted one can also be in memory for a while, but it no longer is an asset.
			const UObject* const Fresh = Object.ResolveObject();
			return Fresh && Fresh->IsAsset() ? FAssetData(Fresh) : FAssetData();
		}

		FString Dialog(bool bOpen, const FString& Title, const FString& Kinds, const FString& Name)
		{
			IDesktopPlatform* const Desktop = FDesktopPlatformModule::Get();
			if (!Desktop) return FString();
			TArray<FString> Files;
			const void* const Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
			FString Start = FEditorDirectories::Get().GetLastDirectory(bOpen ? ELastDirectory::GENERIC_OPEN : ELastDirectory::GENERIC_SAVE);
			if (Start.IsEmpty()) Start = FPaths::ProjectDir();
			const bool bDone = bOpen ? Desktop->OpenFileDialog(Parent, Title, Start, Name, Kinds, EFileDialogFlags::None, Files) : Desktop->SaveFileDialog(Parent, Title, Start, Name, Kinds, EFileDialogFlags::None, Files);
			if (!bDone || !Files.Num()) return FString();
			FEditorDirectories::Get().SetLastDirectory(bOpen ? ELastDirectory::GENERIC_OPEN : ELastDirectory::GENERIC_SAVE, FPaths::GetPath(Files[0]));
			return FPaths::ConvertRelativePathToFull(Files[0]);
		}

		/** Fits a picture into a square without changing its shape. */
		void Fit(const FImageView& From, int32 Size, TArray<FColor>& Out)
		{
			const float Share = (float)Size / FMath::Max(From.SizeX, From.SizeY);
			const int32 W = FMath::Clamp(FMath::RoundToInt32(From.SizeX * Share), 1, Size), H = FMath::Clamp(FMath::RoundToInt32(From.SizeY * Share), 1, Size);
			using EFilter = FImageCore::EResizeImageFilter;
			FImage Image;
			FImageCore::ResizeImageAllocDest(From, Image, W, H, ERawImageFormat::BGRA8, EGammaSpace::sRGB, EFilter::Default | EFilter::Flag_AlphaWeighted);
			const TArrayView64<FColor> Pixels = Image.AsBGRA8();
			Out.Init(FColor(255, 255, 255, 0), Size * Size);
			for (int32 Y = 0; Y < H; ++Y) FMemory::Memcpy(&Out[(Y + (Size - H) / 2) * Size + (Size - W) / 2], &Pixels[Y * W], W * sizeof(FColor));
		}

		bool Thumbnail(const FString& Path, int32 Size, TArray<FColor>& Out)
		{
			const FAssetData Asset = AssetOf(Path);
			if (!Asset.IsValid()) return false;
			// A texture shows itself. Its thumbnail has a chequered ground where the texture is see-through.
			if (UTexture2D* const Texture = Asset.IsInstanceOf(UTexture2D::StaticClass()) ? Cast<UTexture2D>(Asset.GetAsset()) : nullptr)
			{
				FImage Image;
				if (FImageUtils::GetTexture2DSourceImage(Texture, Image) && Image.SizeX > 0 && Image.SizeY > 0)
				{
					if (Texture->CompressionNoAlpha) { Image.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB); for (FColor& C : Image.AsBGRA8()) C.A = 255; }
					Fit(Image, Size, Out);
					return true;
				}
			}
			// The picture that the content browser saved with the asset, else a new one.
			FThumbnailMap Known;
			const FName Name(*Asset.GetFullName());
			ThumbnailTools::ConditionallyLoadThumbnailsForObjects({Name}, Known);
			FObjectThumbnail* Found = Known.Find(Name);
			if (!Found || Found->IsEmpty()) { UObject* const Object = Asset.GetAsset(); Found = Object ? ThumbnailTools::GenerateThumbnailForObjectToSaveToDisk(Object) : nullptr; }
			if (!Found || Found->IsEmpty()) return false;
			const TArray<uint8>& Raw = Found->GetUncompressedImageData();
			const int32 W = Found->GetImageWidth(), H = Found->GetImageHeight();
			if (W <= 0 || H <= 0 || Raw.Num() < W * H * 4) return false;
			Fit(FImageView((const FColor*)Raw.GetData(), W, H), Size, Out);
			return true;
		}
	}

	TFunction<FOutside()>& FOutside::Source()
	{
		static TFunction<FOutside()> Make = [] { return Real(); };
		return Make;
	}

	FOutside FOutside::Real()
	{
		FOutside O;
		O.Copy = [](const FString& Text) { FPlatformApplicationMisc::ClipboardCopy(*Text); };
		O.Open = [](const FString& Title, const FString& Kinds) { return Dialog(true, Title, Kinds, FString()); };
		O.Save = [](const FString& Title, const FString& Kinds, const FString& Name) { return Dialog(false, Title, Kinds, Name); };
		O.CheckOut = [](const FString& Path) { return USourceControlHelpers::CheckOutFile(Path, true); };
		O.Engine = FString::Printf(TEXT("Unreal %d.%d.%d"), FEngineVersion::Current().GetMajor(), FEngineVersion::Current().GetMinor(), FEngineVersion::Current().GetPatch());
		O.Project = FApp::GetProjectName();
		O.HasAsset = [](const FString& Path) { return AssetOf(Path).IsValid(); };
		O.ShowAsset = [](const FString& Path) { if (const FAssetData Asset = AssetOf(Path); Asset.IsValid()) FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser")).Get().SyncBrowserToAssets({Asset}); };
		O.PickAsset = [](const FString& Now) -> FString
		{
			FOpenAssetDialogConfig Config;
			Config.DialogTitleOverride = NSLOCTEXT("ExtendedSQLGameplay", "PickIcon", "Pick an icon");
			Config.DefaultPath = AssetOf(Now).IsValid() ? FPaths::GetPath(Now) : TEXT("/Game");
			for (const TCHAR* Class : {TEXT("/Script/Engine.Texture2D"), TEXT("/Script/Engine.Material"), TEXT("/Script/Engine.MaterialInstanceConstant"), TEXT("/Script/Paper2D.PaperSprite")}) Config.AssetClassNames.Add(FTopLevelAssetPath(Class));
			const TArray<FAssetData> Picked = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser")).Get().CreateModalOpenAssetDialog(Config);
			if (!Picked.Num()) return FString();
			return Picked[0].AssetName.ToString() == FPaths::GetBaseFilename(Picked[0].PackageName.ToString()) ? Picked[0].PackageName.ToString() : Picked[0].GetObjectPathString();
		};
		O.Picture = &Thumbnail;
		O.Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ExtendedSQLGameplay"));
		O.Example = FPaths::ConvertRelativePathToFull(FFonts::Folder() / TEXT("../Samples/Saltmere/Saltmere.db"));
		return O;
	}
}
