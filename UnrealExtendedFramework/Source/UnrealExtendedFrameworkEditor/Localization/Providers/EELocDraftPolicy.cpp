// Copyright Moon Punch Games. All Rights Reserved.
#include "EELocDraftPolicy.h"
#if WITH_EDITOR
#include "Localization/Glossary/EEGlossaryValidation.h"
#include "Localization/Model/EELocalizationSession.h"
#include "Localization/Validation/EELocLayout.h"
#include "Misc/ConfigCacheIni.h"

namespace EELocDraftPolicy
{
static const TCHAR* Section = TEXT("ExtendedLocalizationWorkbench");

bool Permitted(const FString& Target)
{
	bool bAllowed = false;
	TArray<FString> Excluded;
	GConfig->GetBool(Section, TEXT("AllowTranslationProviders"), bAllowed, GEditorIni);
	GConfig->GetArray(Section, TEXT("PrivateTargets"), Excluded, GEditorIni);
	return bAllowed && !Excluded.Contains(Target);
}

int32 CharacterBudget()
{
	int32 Limit = 50000;
	GConfig->GetInt(Section, TEXT("MaxProviderSourceCharacters"), Limit, GEditorIni);
	return FMath::Max(0, Limit);
}

FEELocTranslationRequest Build(const FEELocEntry& Entry, const FString& Native, const FString& Culture)
{
	FEELocTranslationRequest Request;
	Request.Namespace = TEXT("Draft");
	Request.Key = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	Request.SourceText = Entry.SourceText;
	Request.NativeCulture = Native;
	Request.TargetCulture = Culture;
	Request.ProtectedTokens = FEELocValidator::ProtectedTokens(Entry.SourceText);
	Request.ContextText = EELocLayout::ProviderContext(Entry, Culture);
	Request.MaxPreferredLength = EELocLayout::PreferredLength(Entry, Culture);
	for (const auto& Item : FEEGlossaryValidationRule::GetTerms(Entry, Culture, false))
		if (!Item.Preferred.IsEmpty())
			Request.GlossaryNotes.AddUnique(Item.Source + TEXT(" → ") + Item.Preferred);
	return Request;
}

FString Describe(const FEELocTranslationRequest& Request)
{
	FString Preview = TEXT("\n") + Request.SourceText;
	if (!Request.ProtectedTokens.IsEmpty())
		Preview += TEXT("\nTokens: ") + FString::Join(Request.ProtectedTokens, TEXT("  "));
	if (!Request.ContextText.IsEmpty())
		Preview += TEXT("\nContext: ") + Request.ContextText;
	if (Request.MaxPreferredLength > 0)
		Preview += FString::Printf(TEXT("\nPreferred length: %d"), Request.MaxPreferredLength);
	if (!Request.GlossaryNotes.IsEmpty())
		Preview += TEXT("\nTerms: ") + FString::Join(Request.GlossaryNotes, TEXT(", "));
	return Preview + TEXT("\n");
}
} // namespace EELocDraftPolicy
#endif
