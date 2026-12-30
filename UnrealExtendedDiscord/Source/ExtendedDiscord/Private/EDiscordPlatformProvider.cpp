// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EDiscordPlatformProvider.h"

#include "EDiscordSettings.h"
#include "EDiscordSubsystem.h"

bool UEDiscordPlatformProvider::SupportsFeature(EEFPlatformFeature Feature) const
{
	const UEDiscordSubsystem* Discord = UEDiscordSubsystem::Get(this);
	return Feature == EEFPlatformFeature::Presence && UEDiscordSettings::Get()->bShowPlatformPresence && Discord && Discord->CanConnect();
}

FEFPlatformUser UEDiscordPlatformProvider::GetLocalUser() const
{
	FEFPlatformUser User = Super::GetLocalUser();
	if (const UEDiscordSubsystem* Discord = UEDiscordSubsystem::Get(this))
	{
		User.UserId = Discord->GetUser().Id;
		User.DisplayName = Discord->GetUser().DisplayName;
		User.bSignedIn = Discord->IsConnected();
	}
	return User;
}

void UEDiscordPlatformProvider::SetPresence(const FString& Status, const TMap<FString, FString>& Properties, FOnResult OnDone)
{
	UEDiscordSubsystem* Discord = UEDiscordSubsystem::Get(this);
	if (!Discord)
	{
		OnDone(FEFResult::NotAvailable(GetProviderName(), TEXT("UEDiscordSubsystem")));
		return;
	}

	FEDiscordActivity Activity = Discord->GetActivity();
	Activity.Details = Status;
	Activity.State = Properties.FindRef(TEXT("state"));
	auto SetIfGiven = [&Properties](const TCHAR* Key, FString& Field)
	{
		if (const FString* Value = Properties.Find(Key))
		{
			Field = *Value;
		}
	};
	SetIfGiven(TEXT("large_image"), Activity.LargeImage.Image);
	SetIfGiven(TEXT("large_text"), Activity.LargeImage.Text);
	SetIfGiven(TEXT("small_image"), Activity.SmallImage.Image);
	SetIfGiven(TEXT("small_text"), Activity.SmallImage.Text);
	Discord->SetActivity(Activity, MoveTemp(OnDone));
}
