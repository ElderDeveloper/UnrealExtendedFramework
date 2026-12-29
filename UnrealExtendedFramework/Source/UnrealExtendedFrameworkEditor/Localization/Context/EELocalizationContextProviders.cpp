// Copyright Moon Punch Games. All Rights Reserved.

#include "EELocalizationContextProvider.h"

#if WITH_EDITOR

#include "Assets/EFAssetLoading.h"
#include "Editor.h"
#include "Engine/DataTable.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/TextNamespaceUtil.h"
#include "Localization/Model/EELocalizationSession.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "SourceCodeNavigation.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Systems/Subtitle/Data/EFSubtitleData.h"
#include "Systems/Subtitle/Data/EFSubtitleDataAsset.h"
#include "Systems/Subtitle/Data/EFSubtitleProjectSettings.h"
#include "UObject/SoftObjectPath.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace
{
	/** Gather may append a subobject/property path to the owning object. */
	FString ExtractAssetPath(const FString& SourceLocation)
	{
		if (!SourceLocation.StartsWith(TEXT("/")) || SourceLocation.Contains(TEXT(" - line ")))
		{
			return FString();
		}
		FString Path = SourceLocation;
		int32 Separator = INDEX_NONE;
		for (const TCHAR Delimiter : { TEXT(':'), TEXT(' ') })
		{
			if (Path.FindChar(Delimiter, Separator)) Path.LeftInline(Separator);
		}
		// A DataTable row may be written as Package.Table.Row.Text.
		const int32 Object = Path.Find(TEXT("."));
		if (Object != INDEX_NONE)
		{
			const int32 Property = Path.Find(TEXT("."), ESearchCase::CaseSensitive, ESearchDir::FromStart, Object + 1);
			if (Property != INDEX_NONE) Path.LeftInline(Property);
		}
		else
		{
			Path += TEXT(".") + FPackageName::GetLongPackageAssetName(Path);
		}
		const FString Package = FPackageName::ObjectPathToPackageName(Path);
		return FPackageName::IsValidLongPackageName(Package, true) && FPackageName::IsValidObjectPath(Path)
			? Path : FString();
	}

	UObject* ResolveOwner(const FEELocEntry& Entry)
	{
		const FString Path = ExtractAssetPath(Entry.SourceLocation);
		return Path.IsEmpty() ? nullptr : FSoftObjectPath(Path).ResolveObject();
	}

	/** C++ source usages: "<path> - line <N>" (classic gather format) or "<path>(<N>)". */
	class FEESourceCodeContextProvider final : public IEELocalizationContextProvider
	{
	public:
		virtual FName GetProviderName() const override { return TEXT("SourceCode"); }

		static bool ParseLocation(const FString& SourceLocation, FString& OutFile, int32& OutLine)
		{
			// Use the final marker, since a folder may contain spaces or parentheses.
			const int32 Marker = SourceLocation.Find(TEXT(" - line "), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
			FString Number;
			if (Marker != INDEX_NONE)
			{
				OutFile = SourceLocation.Left(Marker);
				Number = SourceLocation.Mid(Marker + 8);
			}
			else if (SourceLocation.EndsWith(TEXT(")")))
			{
				const int32 Open = SourceLocation.Find(TEXT("("), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
				if (Open == INDEX_NONE) return false;
				OutFile = SourceLocation.Left(Open);
				Number = SourceLocation.Mid(Open + 1, SourceLocation.Len() - Open - 2);
			}
			else return false;

			OutFile.TrimStartAndEndInline();
			Number.TrimStartAndEndInline();
			if (OutFile.IsEmpty() || Number.IsEmpty() || Number.Len() > 9) return false;
			for (TCHAR C : Number)
			{
				if (!FChar::IsDigit(C)) return false;
			}
			OutLine = FCString::Atoi(*Number);
			return OutLine > 0;
		}

		virtual bool CanDescribe(const FEELocEntry& Entry) const override
		{
			FString File;
			int32 Line;
			return ParseLocation(Entry.SourceLocation, File, Line);
		}

		virtual void BuildContext(const FEELocEntry& Entry, FEELocContext& OutContext) const override
		{
			FString File;
			int32 Line = 0;
			if (ParseLocation(Entry.SourceLocation, File, Line))
			{
				OutContext.Add(TEXT("Source type"), TEXT("C++ (LOCTEXT/NSLOCTEXT)"));
				OutContext.Add(TEXT("File"), File);
				OutContext.Add(TEXT("Line"), FString::FromInt(Line));
			}
		}

		virtual bool OpenUsage(const FEELocEntry& Entry) const override
		{
			FString File;
			int32 Line = 0;
			if (!ParseLocation(Entry.SourceLocation, File, Line))
			{
				return false;
			}
			const FString ProjectPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), File);
			const FString Path = FPaths::FileExists(ProjectPath) ? ProjectPath : FPaths::ConvertRelativePathToFull(File);
			return FPaths::FileExists(Path) && FSourceCodeNavigation::OpenSourceFile(Path, Line);
		}
	};

	/** Asset-owned text: Widget Blueprints, DataTables, StringTables, generic assets. */
	class FEEAssetContextProvider final : public IEELocalizationContextProvider
	{
	public:
		virtual FName GetProviderName() const override { return TEXT("Asset"); }

		virtual bool CanDescribe(const FEELocEntry& Entry) const override
		{
			return !ExtractAssetPath(Entry.SourceLocation).IsEmpty();
		}

		virtual void BuildContext(const FEELocEntry& Entry, FEELocContext& OutContext) const override
		{
			const FString AssetPath = ExtractAssetPath(Entry.SourceLocation);
			OutContext.Add(TEXT("Owner asset"), AssetPath);

			if (const UObject* Asset = FSoftObjectPath(AssetPath).ResolveObject())
			{
				OutContext.Add(TEXT("Asset class"), Asset->GetClass()->GetName());
			}
		}

		virtual bool OpenUsage(const FEELocEntry& Entry) const override
		{
			// The explicit Open Usage command is the only synchronous load path.
			const FString Path = ExtractAssetPath(Entry.SourceLocation);
			UObject* Asset = Path.IsEmpty() ? nullptr : FSoftObjectPath(Path).TryLoad();
			if (!Asset || !GEditor)
			{
				return false;
			}
			UAssetEditorSubsystem* AssetEditor = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
			return AssetEditor && AssetEditor->OpenEditorForAsset(Asset);
		}
	};

	// Text.ToString() is the editor's current display string and may be shared by several
	// speakers. Only match text identities in the source asset, including speaker-label fields.
	bool MatchesIdentity(const FText& Text, const FEELocEntry& Entry)
	{
		const TOptional<FString> Key = FTextInspector::GetKey(Text);
		if (!Key.IsSet() || Key->IsEmpty() || !Key->Equals(Entry.Key, ESearchCase::CaseSensitive)) return false;
		const TOptional<FString> Namespace = FTextInspector::GetNamespace(Text);
		return Namespace.IsSet() && (Namespace->Equals(Entry.Namespace, ESearchCase::CaseSensitive) ||
			TextNamespaceUtil::StripPackageNamespace(Namespace.GetValue()).Equals(Entry.Namespace, ESearchCase::CaseSensitive));
	}

	void AddVoiceContext(const FEFSubtitleEntry& Subtitle, FEELocContext& Out)
	{
		TArray<FString> Codes;
		for (const FEFCultureSound& Sound : Subtitle.CultureSounds)
		{
			if (!Sound.Sound.IsNull() && !Sound.CultureCode.IsEmpty()) Codes.AddUnique(Sound.CultureCode);
		}
		Out.Add(TEXT("Voice cultures"), FString::Join(Codes, TEXT(", ")));
		if (Out.Culture.IsEmpty()) return;

		// Follow the runtime lookup order, but never load sound assets to render the inspector.
		const FCulturePtr Culture = FInternationalization::Get().GetCulture(Out.Culture);
		const FString Full = Culture ? Culture->GetName() : Out.Culture;
		const FString Language = Culture ? Culture->GetTwoLetterISOLanguageName() : FString();
		for (const FString& Code : { Full, Language })
		{
			if (Code.IsEmpty()) continue;
			for (const FEFCultureSound& Sound : Subtitle.CultureSounds)
			{
				if (Sound.CultureCode == Code && !Sound.Sound.IsNull())
				{
					Out.Add(TEXT("Voice reference"), Code + TEXT("   /   ") + Sound.Sound.ToSoftObjectPath().GetAssetName());
					return;
				}
			}
		}
		Out.Add(TEXT("Voice reference"), Subtitle.VoiceSound.IsNull() ? FString(TEXT("None"))
			: TEXT("Default   /   ") + Subtitle.VoiceSound.ToSoftObjectPath().GetAssetName());
	}

	void AddTimingContext(const FEFSubtitleEntry& Subtitle, FEELocContext& Out)
	{
		float Seconds = Subtitle.Duration;
		const bool bAuto = Seconds <= 0.f;
		if (bAuto && !Out.TranslationText.IsEmpty())
		{
			const auto& Timing = GetDefault<UEFSubtitleProjectSettings>()->DurationSettings;
			Seconds = FMath::Max(1.f, Timing.TimePerLetter * Out.TranslationText.Len() + Timing.TimeAfterComplete);
		}
		if (Seconds <= 0.f)
		{
			Out.Add(TEXT("Duration"), TEXT("Auto"));
			return;
		}
		Out.Add(TEXT("Duration"), FString::Printf(TEXT("%.2f s%s"), Seconds, bAuto ? TEXT(" (auto)") : TEXT("")));
		if (Out.TranslationText.IsEmpty()) return;

		const float Speed = Out.TranslationText.Len() / Seconds;
		Out.Add(TEXT("Reading rate (estimate)"), FString::Printf(TEXT("%.1f characters/s"), Speed));
		float Limit = 0.f;
		if (GConfig && GConfig->GetFloat(TEXT("ExtendedLocalizationWorkbench"), TEXT("SubtitleCharactersPerSecond"),
			Limit, GEditorIni) && Limit > 0.f && Speed > Limit)
		{
			Out.Add(TEXT("Timing warning"), FString::Printf(TEXT("Above the project limit of %.1f characters/s"), Limit));
		}
	}

	class FEESubtitleContextProvider final : public IEELocalizationContextProvider
	{
	public:
		virtual FName GetProviderName() const override { return TEXT("Subtitle"); }

		virtual bool CanDescribe(const FEELocEntry& Entry) const override
		{
			const UObject* Owner = ResolveOwner(Entry);
			if (Cast<UEFSubtitleDataAsset>(Owner)) return true;
			const UDataTable* Table = Cast<UDataTable>(Owner);
			return Table && Table->GetRowStruct() && Table->GetRowStruct()->IsChildOf(StaticStruct<FEFSubtitleEntry>());
		}

		virtual void BuildContext(const FEELocEntry& Entry, FEELocContext& Out) const override
		{
			const FEFSubtitleEntry* Matched = nullptr;
			TArray<FString> Matches;
			bool bSpeaker = false;
			const auto Visit = [&](FName Row, const FEFSubtitleEntry& Subtitle)
			{
				const bool bText = MatchesIdentity(Subtitle.Text, Entry);
				const bool bLabel = MatchesIdentity(Subtitle.SpeakerName, Entry);
				if (!bText && !bLabel) return;
				Matched = &Subtitle;
				bSpeaker = bLabel && !bText;
				Matches.Add(Row.ToString());
			};
			const UObject* Owner = ResolveOwner(Entry);
			if (const UEFSubtitleDataAsset* Data = Cast<UEFSubtitleDataAsset>(Owner))
			{
				for (const auto& Pair : Data->Entries) Visit(Pair.Key, Pair.Value);
			}
			else if (const UDataTable* Table = Cast<UDataTable>(Owner))
			{
				for (const auto& Row : Table->GetRowMap())
				{
					if (Row.Value) Visit(Row.Key, *reinterpret_cast<const FEFSubtitleEntry*>(Row.Value));
				}
			}

			if (!Matched) return;
			if (Matches.Num() > 1)
			{
				Matches.Sort();
				Out.Add(TEXT("Shared subtitle identity"), FString::Join(Matches, TEXT(", ")));
				return; // Never attach one row's speaker, timing or audio to an ambiguous identity.
			}
			Out.Add(TEXT("Content type"), bSpeaker ? TEXT("Subtitle speaker") : TEXT("Subtitle"));
			Out.Add(TEXT("Row"), Matches[0]);
			const FString* Speaker = FTextInspector::GetSourceString(Matched->SpeakerName);
			Out.Add(TEXT("Speaker"), Speaker ? *Speaker : Matched->SpeakerName.ToString());
			Out.Add(TEXT("Priority"), FString::FromInt(Matched->Priority));
			if (!bSpeaker) AddTimingContext(*Matched, Out);
			AddVoiceContext(*Matched, Out);
		}
	};
}

FEELocContextProviderRegistry::FEELocContextProviderRegistry()
{
	// Built-in providers. Order matters for OpenUsage: most specific first.
	Providers.Add(MakeShared<FEESubtitleContextProvider>());
	Providers.Add(MakeShared<FEESourceCodeContextProvider>());
	Providers.Add(MakeShared<FEEAssetContextProvider>());
}

FEELocContextProviderRegistry& FEELocContextProviderRegistry::Get()
{
	static FEELocContextProviderRegistry Instance;
	return Instance;
}

void FEELocContextProviderRegistry::Register(const TSharedRef<IEELocalizationContextProvider>& Provider)
{
	// Project providers get priority over the generic built-ins.
	Providers.Insert(Provider, 0);
}

void FEELocContextProviderRegistry::Unregister(const TSharedRef<IEELocalizationContextProvider>& Provider)
{
	Providers.Remove(Provider);
}

TSharedPtr<FStreamableHandle> FEELocContextProviderRegistry::RequestAsset(
	const FEELocEntry& Entry, FSimpleDelegate OnReady) const
{
	if (!IsInGameThread()) return nullptr;
	const FString Path = ExtractAssetPath(Entry.SourceLocation);
	if (Path.IsEmpty()) return nullptr;
	const FSoftObjectPath Owner(Path);
	if (Owner.IsNull() || Owner.ResolveObject()) return nullptr;
	return EFAssets::Preload({Owner}, [Callback = MoveTemp(OnReady)]() { Callback.ExecuteIfBound(); });
}

void FEELocContextProviderRegistry::BuildContext(const FEELocEntry& Entry, FEELocContext& OutContext) const
{
	for (const TSharedRef<IEELocalizationContextProvider>& Provider : Providers)
	{
		if (Provider->CanDescribe(Entry))
		{
			Provider->BuildContext(Entry, OutContext);
		}
	}
}

bool FEELocContextProviderRegistry::OpenUsage(const FEELocEntry& Entry) const
{
	for (const TSharedRef<IEELocalizationContextProvider>& Provider : Providers)
	{
		if (Provider->CanDescribe(Entry) && Provider->OpenUsage(Entry))
		{
			return true;
		}
	}
	return false;
}

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEELocSubtitleIdentityTest, "ExtendedFramework.Localization.SubtitleIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FEELocSubtitleIdentityTest::RunTest(const FString& Parameters)
{
	UEFSubtitleDataAsset* Asset = NewObject<UEFSubtitleDataAsset>();
	FEFSubtitleEntry First;
	First.Text = FText::ChangeKey(TEXT("Dialogue"), TEXT("FirstLine"), FText::FromString(TEXT("Wait!")));
	First.SpeakerName = FText::FromString(TEXT("Guard"));
	Asset->Entries.Add(TEXT("Guard01"), First);
	FEFSubtitleEntry Second = First;
	Second.Text = FText::ChangeKey(TEXT("Dialogue"), TEXT("SecondLine"), FText::FromString(TEXT("Wait!")));
	Second.SpeakerName = FText::FromString(TEXT("Scout"));
	Asset->Entries.Add(TEXT("Scout08"), Second);

	FEELocEntry Entry;
	Entry.Namespace = TEXT("Dialogue");
	Entry.SourceText = TEXT("Wait!");
	Entry.SourceLocation = Asset->GetPathName() + TEXT(":Entries");
	Entry.Key = TEXT("SecondLine");
	const FEESubtitleContextProvider Provider;
	if (!TestTrue(TEXT("Resolve resident subtitle owner"), Provider.CanDescribe(Entry))) return false;
	FEELocContext Context;
	Provider.BuildContext(Entry, Context);
	TestTrue(TEXT("Identity selects the right speaker even for identical source text"),
		Context.Fields.ContainsByPredicate([](const FEELocContextField& Field)
		{
			return Field.Label == TEXT("Speaker") && Field.Value == TEXT("Scout");
		}));
	Asset->Entries.Add(TEXT("Scout09"), Second);
	Context.Fields.Reset();
	Provider.BuildContext(Entry, Context);
	TestFalse(TEXT("A shared key cannot give a unique row"), Context.Fields.ContainsByPredicate(
		[](const FEELocContextField& Field) { return Field.Label == TEXT("Row"); }));
	Entry.Key = TEXT("Unknown");
	Context.Fields.Reset();
	Provider.BuildContext(Entry, Context);
	TestTrue(TEXT("No display-string fallback"), Context.Fields.IsEmpty());
	return true;
}

#endif

#endif // WITH_EDITOR
