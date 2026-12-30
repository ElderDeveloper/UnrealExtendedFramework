// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EDiscordProtocol.h"

#include "Dom/JsonObject.h"
#include "HAL/PlatformProcess.h"
#include "Json/EFJsonTypes.h"

namespace EDiscordProtocolPrivate
{
	constexpr int32 HeaderSize = 8;

	/** Far more than Discord ever sends. A longer frame means that something else is at the other end. */
	constexpr uint32 MaxFrameLength = 1024 * 1024;

	// Discord's limits, in characters.
	constexpr int32 MinText = 2;
	constexpr int32 MaxText = 128;
	constexpr int32 MaxImage = 256;
	constexpr int32 MaxImageUrl = 256;
	constexpr int32 MaxButtonLabel = 32;
	constexpr int32 MaxButtonUrl = 512;
	constexpr int32 MaxButtons = 2;

	void AppendNumber(TArray<uint8>& Bytes, uint32 Number)
	{
		// Little-endian, whatever the machine.
		for (int32 Shift = 0; Shift < 32; Shift += 8)
		{
			Bytes.Add(static_cast<uint8>(Number >> Shift));
		}
	}

	uint32 ReadNumber(const TArray<uint8>& Bytes, int32 At)
	{
		return static_cast<uint32>(Bytes[At]) | static_cast<uint32>(Bytes[At + 1]) << 8
			| static_cast<uint32>(Bytes[At + 2]) << 16 | static_cast<uint32>(Bytes[At + 3]) << 24;
	}

	/** An emoji is two characters long in an FString. */
	bool IsFirstHalf(TCHAR Character)
	{
		return Character >= 0xD800 && Character <= 0xDBFF;
	}

	/** Ends a text that is too long with an ellipsis, but not in the middle of an emoji. */
	FString Cut(const FString& Text, int32 MaxLength)
	{
		if (Text.Len() <= MaxLength)
		{
			return Text;
		}
		const int32 Kept = MaxLength - 1;
		return Text.Left(IsFirstHalf(Text[Kept - 1]) ? Kept - 1 : Kept) + FString::Chr(static_cast<TCHAR>(0x2026));
	}

	/** Adds the text unless it is empty. */
	void AddText(FJsonObject& Json, const TCHAR* Field, const FString& Text)
	{
		FString Shown = Text.TrimStartAndEnd();
		if (Shown.IsEmpty())
		{
			return;
		}
		if (Shown.Len() == 1 || (Shown.Len() == 2 && IsFirstHalf(Shown[0])))
		{
			// One digit or one emoji is too short for Discord. A space without width makes up for it.
			Shown.AppendChar(static_cast<TCHAR>(0x200B));
		}
		Json.SetStringField(Field, Cut(Shown, MaxText));
	}

	bool IsWebAddress(const FString& Text)
	{
		return Text.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase) || Text.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase);
	}

	void AddImage(FJsonObject& Assets, const FString& Prefix, const FEDiscordImage& Image, TArray<FString>& OutProblems)
	{
		const FString Name = Image.Image.TrimStartAndEnd();
		if (Name.IsEmpty())
		{
			return;
		}
		if (Name.Len() > MaxImage)
		{
			OutProblems.Add(FString::Printf(TEXT("an image was left out, its name or address has more than %d characters"), MaxImage));
			return;
		}
		// The Developer Portal turns the names of uploaded images to lower case. Addresses stay as they are.
		Assets.SetStringField(Prefix + TEXT("_image"), Name.Contains(TEXT(":")) ? Name : Name.ToLower());
		AddText(Assets, *(Prefix + TEXT("_text")), Image.Text);

		const FString Url = Image.Url.TrimStartAndEnd();
		if (Url.IsEmpty())
		{
			return;
		}
		if (!IsWebAddress(Url) || Url.Len() > MaxImageUrl)
		{
			OutProblems.Add(FString::Printf(TEXT("the link of the image %s was left out, it has to be an https address of up to %d characters"), *Name, MaxImageUrl));
			return;
		}
		Assets.SetStringField(Prefix + TEXT("_url"), Url);
	}

	/** Returns whether friends can join. */
	bool AddParty(FJsonObject& Json, const FEDiscordParty& Party, TArray<FString>& OutProblems)
	{
		const FString Id = Party.Id.TrimStartAndEnd().Left(MaxText);
		const bool bHasId = Id.Len() >= MinText;
		if (Party.Size > 0)
		{
			const TSharedRef<FJsonObject> PartyJson = MakeShared<FJsonObject>();
			if (bHasId)
			{
				PartyJson->SetStringField(TEXT("id"), Id);
			}
			TArray<TSharedPtr<FJsonValue>> Size;
			Size.Add(MakeShared<FJsonValueNumber>(Party.Size));
			Size.Add(MakeShared<FJsonValueNumber>(FMath::Max(Party.Size, Party.MaxSize)));
			PartyJson->SetArrayField(TEXT("size"), Size);
			if (Party.bPublic)
			{
				PartyJson->SetNumberField(TEXT("privacy"), 1);
			}
			Json.SetObjectField(TEXT("party"), PartyJson);
		}

		if (Party.JoinSecret.IsEmpty())
		{
			return false;
		}
		const TCHAR* Problem = nullptr;
		if (!bHasId || Party.Size <= 0)
		{
			Problem = TEXT("the party has a join secret but no Id of at least 2 characters or no Size");
		}
		else if (Party.JoinSecret.Equals(Id, ESearchCase::CaseSensitive))
		{
			Problem = TEXT("the join secret is the same as the party's Id, which everyone can see");
		}
		else if (Party.JoinSecret.Len() < MinText || Party.JoinSecret.Len() > MaxText)
		{
			Problem = TEXT("the join secret does not have 2 to 128 characters");
		}
		if (Problem)
		{
			OutProblems.Add(FString::Printf(TEXT("friends cannot join, because %s"), Problem));
			return false;
		}
		const TSharedRef<FJsonObject> Secrets = MakeShared<FJsonObject>();
		Secrets->SetStringField(TEXT("join"), Party.JoinSecret);
		Json.SetObjectField(TEXT("secrets"), Secrets);
		return true;
	}

	void AddButtons(FJsonObject& Json, const TArray<FEDiscordButton>& Buttons, TArray<FString>& OutProblems)
	{
		TArray<TSharedPtr<FJsonValue>> Shown;
		for (const FEDiscordButton& Button : Buttons)
		{
			const FString Label = Button.Label.TrimStartAndEnd();
			const FString Url = Button.Url.TrimStartAndEnd();
			if (Shown.Num() == MaxButtons)
			{
				OutProblems.Add(FString::Printf(TEXT("the button %s was left out, Discord shows no more than %d"), *Label, MaxButtons));
				continue;
			}
			if (Label.IsEmpty() || !IsWebAddress(Url) || Url.Len() > MaxButtonUrl)
			{
				OutProblems.Add(FString::Printf(TEXT("the button '%s' was left out, it needs a label and an https address of up to %d characters"), *Label, MaxButtonUrl));
				continue;
			}
			const TSharedRef<FJsonObject> ButtonJson = MakeShared<FJsonObject>();
			ButtonJson->SetStringField(TEXT("label"), Cut(Label, MaxButtonLabel));
			ButtonJson->SetStringField(TEXT("url"), Url);
			Shown.Add(MakeShared<FJsonValueObject>(ButtonJson));
		}
		if (Shown.Num() > 0)
		{
			Json.SetArrayField(TEXT("buttons"), Shown);
		}
	}

	FEDiscordUser ParseUser(const FJsonObject& Json)
	{
		FEDiscordUser User;
		FString Id;
		Json.TryGetStringField(TEXT("id"), Id);
		if (!EDiscordProtocol::IsId(Id))
		{
			return User;
		}
		User.Id = Id;
		Json.TryGetStringField(TEXT("username"), User.UserName);
		if (!Json.TryGetStringField(TEXT("global_name"), User.DisplayName) || User.DisplayName.IsEmpty())
		{
			User.DisplayName = User.UserName;
		}
		FString Avatar;
		Json.TryGetStringField(TEXT("avatar"), Avatar);
		bool bPlain = !Avatar.IsEmpty();
		for (const TCHAR Character : Avatar)
		{
			bPlain &= FChar::IsAlnum(Character) || Character == TEXT('_');
		}
		if (bPlain)
		{
			User.AvatarUrl = FString::Printf(TEXT("https://cdn.discordapp.com/avatars/%s/%s.png?size=128"), *User.Id, *Avatar);
		}
		return User;
	}
}

// Frames

TArray<uint8> EDiscordProtocol::Encode(EOpcode Opcode, const FString& Json)
{
	const FTCHARToUTF8 Text(*Json);
	TArray<uint8> Bytes;
	Bytes.Reserve(EDiscordProtocolPrivate::HeaderSize + Text.Length());
	EDiscordProtocolPrivate::AppendNumber(Bytes, static_cast<uint32>(Opcode));
	EDiscordProtocolPrivate::AppendNumber(Bytes, static_cast<uint32>(Text.Length()));
	Bytes.Append(reinterpret_cast<const uint8*>(Text.Get()), Text.Length());
	return Bytes;
}

EDiscordProtocol::ERead EDiscordProtocol::Decode(TArray<uint8>& InOutBytes, FFrame& OutFrame)
{
	using namespace EDiscordProtocolPrivate;

	if (InOutBytes.Num() < HeaderSize)
	{
		return ERead::Incomplete;
	}
	const uint32 Opcode = ReadNumber(InOutBytes, 0);
	const uint32 Length = ReadNumber(InOutBytes, 4);
	if (Opcode > static_cast<uint32>(EOpcode::Pong) || Length > MaxFrameLength)
	{
		return ERead::Broken;
	}
	const int32 FrameSize = HeaderSize + static_cast<int32>(Length);
	if (InOutBytes.Num() < FrameSize)
	{
		return ERead::Incomplete;
	}

	const FUTF8ToTCHAR Text(reinterpret_cast<const ANSICHAR*>(InOutBytes.GetData() + HeaderSize), static_cast<int32>(Length));
	OutFrame.Opcode = static_cast<EOpcode>(Opcode);
	OutFrame.Json = FString(Text.Length(), Text.Get());
	InOutBytes.RemoveAt(0, FrameSize, EAllowShrinking::No);
	return ERead::Frame;
}

// What the game sends

FString EDiscordProtocol::MakeHandshake(const FString& ApplicationId)
{
	return FString::Printf(TEXT("{\"v\":1,\"client_id\":\"%s\"}"), *ApplicationId);
}

FString EDiscordProtocol::MakeSubscription(const TCHAR* Event)
{
	return FString::Printf(TEXT("{\"cmd\":\"SUBSCRIBE\",\"args\":{},\"evt\":\"%s\",\"nonce\":\"%s\"}"), Event, Event);
}

FString EDiscordProtocol::MakeSetActivity(const FString& ActivityJson, int64 Version)
{
	// Without an activity Discord shows nothing for this process.
	return FString::Printf(TEXT("{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":%u%s%s},\"nonce\":\"%lld\"}"),
		FPlatformProcess::GetCurrentProcessId(), ActivityJson.IsEmpty() ? TEXT("") : TEXT(",\"activity\":"), *ActivityJson, Version);
}

FString EDiscordProtocol::MakeJoinAnswer(const FString& UserId, bool bAccept)
{
	// Discord's guide calls the second one CLOSE_ACTIVITY_REQUEST; its own library and app use this name.
	const TCHAR* const Command = bAccept ? TEXT("SEND_ACTIVITY_JOIN_INVITE") : TEXT("CLOSE_ACTIVITY_JOIN_REQUEST");
	return FString::Printf(TEXT("{\"cmd\":\"%s\",\"args\":{\"user_id\":\"%s\"},\"nonce\":\"%s\"}"), Command, *UserId, *UserId);
}

FString EDiscordProtocol::ActivityToJson(const FEDiscordActivity& Activity, TArray<FString>& OutProblems)
{
	using namespace EDiscordProtocolPrivate;

	const TSharedRef<FJsonObject> Json = MakeShared<FJsonObject>();
	AddText(*Json, TEXT("name"), Activity.Name);
	AddText(*Json, TEXT("details"), Activity.Details);
	AddText(*Json, TEXT("state"), Activity.State);

	int32 Type = 0;
	switch (Activity.Type)
	{
	case EEDiscordActivityType::Listening: Type = 2; break;
	case EEDiscordActivityType::Watching:  Type = 3; break;
	case EEDiscordActivityType::Competing: Type = 5; break;
	case EEDiscordActivityType::Playing:
	default:                               break;
	}
	Json->SetNumberField(TEXT("type"), Type);
	if (Activity.StatusText != EEDiscordStatusText::GameName)
	{
		Json->SetNumberField(TEXT("status_display_type"), Activity.StatusText == EEDiscordStatusText::State ? 1 : 2);
	}

	const TSharedRef<FJsonObject> Times = MakeShared<FJsonObject>();
	if (Activity.StartTimeUtc.ToUnixTimestamp() > 0)
	{
		Times->SetNumberField(TEXT("start"), static_cast<double>(Activity.StartTimeUtc.ToUnixTimestamp()));
	}
	if (Activity.EndTimeUtc.ToUnixTimestamp() > 0)
	{
		Times->SetNumberField(TEXT("end"), static_cast<double>(Activity.EndTimeUtc.ToUnixTimestamp()));
	}
	if (Times->Values.Num() > 0)
	{
		Json->SetObjectField(TEXT("timestamps"), Times);
	}

	const TSharedRef<FJsonObject> Assets = MakeShared<FJsonObject>();
	AddImage(*Assets, TEXT("large"), Activity.LargeImage, OutProblems);
	AddImage(*Assets, TEXT("small"), Activity.SmallImage, OutProblems);
	if (Assets->Values.Num() > 0)
	{
		Json->SetObjectField(TEXT("assets"), Assets);
	}

	if (!AddParty(*Json, Activity.Party, OutProblems))
	{
		AddButtons(*Json, Activity.Buttons, OutProblems);
	}
	else if (Activity.Buttons.Num() > 0)
	{
		OutProblems.Add(TEXT("the buttons were left out, Discord does not take them together with a join secret"));
	}
	return EFJson::ObjectToString(Json);
}

// What Discord sends

bool EDiscordProtocol::ParseMessage(const FString& Text, FMessage& OutMessage)
{
	OutMessage = FMessage();
	TSharedPtr<FJsonObject> Json;
	if (!EFJson::ParseObject(Text, Json))
	{
		return false;
	}

	Json->TryGetStringField(TEXT("cmd"), OutMessage.Command);
	Json->TryGetStringField(TEXT("evt"), OutMessage.Event);
	FString Nonce;
	if (OutMessage.Command == TEXT("SET_ACTIVITY") && Json->TryGetStringField(TEXT("nonce"), Nonce))
	{
		LexFromString(OutMessage.Version, *Nonce);
	}

	// A Close frame says why at the top, an error inside data.
	const TSharedPtr<FJsonObject>* Data = nullptr;
	const bool bHasData = Json->TryGetObjectField(TEXT("data"), Data) && Data->IsValid();
	const FJsonObject& Reason = bHasData ? **Data : *Json;
	Reason.TryGetNumberField(TEXT("code"), OutMessage.ErrorCode);
	Reason.TryGetStringField(TEXT("message"), OutMessage.ErrorText);
	if (!bHasData)
	{
		return true;
	}

	(*Data)->TryGetStringField(TEXT("secret"), OutMessage.JoinSecret);
	const TSharedPtr<FJsonObject>* User = nullptr;
	if ((*Data)->TryGetObjectField(TEXT("user"), User) && User->IsValid())
	{
		OutMessage.User = EDiscordProtocolPrivate::ParseUser(**User);
	}
	return true;
}

bool EDiscordProtocol::IsId(const FString& Text)
{
	if (Text.IsEmpty() || Text.Len() > 20)
	{
		return false;
	}
	for (const TCHAR Character : Text)
	{
		if (Character < TEXT('0') || Character > TEXT('9'))
		{
			return false;
		}
	}
	return true;
}
