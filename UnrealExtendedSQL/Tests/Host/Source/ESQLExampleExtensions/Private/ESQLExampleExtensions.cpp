// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EFFoundationVersion.h"
#include "ESQLExtensions.h"
#include "Modules/ModuleManager.h"

EF_REQUIRE_FOUNDATION_VERSION(1, 3, "ESQLExampleExtensions");

namespace
{
	/** Store exact whole credits. An external design sheet uses CR-prefixed amounts. */
	class FExpeditionCredits final : public IESQLEditorExtension
	{
	public:
		virtual FString Format(const FJsonObject& Cell) const override
		{
			return Cell.GetStringField(TEXT("value")) + TEXT(" cr");
		}

		virtual bool Parse(const FString& Text, FJsonObject& OutCell, FString& OutError) const override
		{
			FString Amount = Text;
			if (!Amount.RemoveFromEnd(TEXT(" cr"), ESearchCase::CaseSensitive))
			{
				OutError = TEXT("Enter whole credits, for example 150 cr.");
				return false;
			}
			SetAmount(Amount, OutCell);
			return true;
		}

		virtual bool Import(const FString& Text, FJsonObject& OutCell, FString& OutError) const override
		{
			FString Amount = Text;
			if (!Amount.RemoveFromStart(TEXT("CR:"), ESearchCase::CaseSensitive))
			{
				OutError = TEXT("Paste a sheet value such as CR:150.");
				return false;
			}
			SetAmount(Amount, OutCell);
			return true;
		}

		virtual FString Inspect(const FJsonObject& Cell) const override
		{
			const int32 Credits = FCString::Atoi(*Cell.GetStringField(TEXT("value")));
			return FString::Printf(TEXT("%d full hundreds and %d spare credits. Import a sheet value such as CR:150."), Credits / 100, Credits % 100);
		}

		virtual bool Validate(const FJsonObject& Cell, FString& OutError) const override
		{
			FString Type, Amount;
			int32 Credits = 0;
			if (!Cell.TryGetStringField(TEXT("type"), Type) || !Type.Equals(TEXT("integer"), ESearchCase::CaseSensitive)
				|| !Cell.TryGetStringField(TEXT("value"), Amount) || Amount.Len() > 7
				|| !LexTryParseString(Credits, *Amount) || Credits < 0 || Credits > 1000000
				|| Amount != LexToString(Credits))
			{
				OutError = TEXT("Credits must be a whole number between 0 and 1000000.");
				return false;
			}
			return true;
		}

	private:
		static void SetAmount(const FString& Amount, FJsonObject& OutCell)
		{
			OutCell.SetStringField(TEXT("type"), TEXT("integer"));
			OutCell.SetStringField(TEXT("value"), Amount);
		}
	};
}

class FESQLExampleExtensionsModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FString Error;
		Token = FESQLExtensions::Register(TEXT("expedition"), TEXT("credits"), 1, MakeShared<FExpeditionCredits>(), Error);
		ensureAlwaysMsgf(Token.IsValid(), TEXT("%s"), *Error);
	}

	virtual void ShutdownModule() override
	{
		if (Token.IsValid()) FESQLExtensions::Unregister(Token);
	}

private:
	FGuid Token;
};

IMPLEMENT_MODULE(FESQLExampleExtensionsModule, ESQLExampleExtensions)
