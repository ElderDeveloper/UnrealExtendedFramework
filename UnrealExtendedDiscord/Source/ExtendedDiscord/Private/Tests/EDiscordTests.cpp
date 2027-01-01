// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "EDiscordConnection.h"
#include "EDiscordPipe.h"
#include "EDiscordProtocol.h"
#include "EDiscordSettings.h"
#include "EDiscordSubsystem.h"
#include "EDiscordTestListener.h"
#include "EFFoundationVersion.h"
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
#include "Messages/EFMessageSubsystem.h"
#include "Platform/EFPlatformMessages.h"
#endif
#include "HAL/CriticalSection.h"
#include "Json/EFJsonTypes.h"
#include "Misc/ScopeLock.h"
#include "Platform/EFPlatformProvider.h"
#include "Platform/EFPlatformSubsystem.h"
#include "Status/EFServiceStatus.h"
#include "Testing/EFTestHelpers.h"

// The tests play the Discord app themselves, so they need neither Discord nor an Application ID.

namespace EDiscordTestPrivate
{
	using EDiscordProtocol::EOpcode;

	const TCHAR* const ApplicationId = TEXT("1234567890123456789");
	const TCHAR* const Ready = TEXT("{\"cmd\":\"DISPATCH\",\"evt\":\"READY\",\"data\":{\"v\":1,\"config\":{},\"user\":")
		TEXT("{\"id\":\"80351110224678912\",\"username\":\"ada.l\",\"global_name\":\"Ada\",\"discriminator\":\"0\",\"avatar\":\"a_8342729096ea3675442027381ff50dfe\"}},\"nonce\":null}");

	/** The value at Path as JSON, or an empty string when there is none. */
	FString At(const FString& Json, const TCHAR* Path)
	{
		TSharedPtr<FJsonObject> Object;
		TSharedPtr<FJsonValue> Value;
		return EFJson::ParseObject(Json, Object) && EFJson::ResolvePath(Object, Path, Value) ? EFJson::ValueToString(Value) : FString();
	}

	/** Discord's end of the pipe. The connection may use it from its own thread. */
	class FFakeDiscord
	{
	public:
		/** Whether the app is running. */
		void SetRunning(bool bInRunning)
		{
			FScopeLock ScopeLock(&Lock);
			bRunning = bInRunning;
			bOpen &= bRunning;
		}

		void Send(const FString& Json, EOpcode Opcode = EOpcode::Message)
		{
			FScopeLock ScopeLock(&Lock);
			ToGame.Append(EDiscordProtocol::Encode(Opcode, Json));
		}

		void HangUp()
		{
			FScopeLock ScopeLock(&Lock);
			bOpen = false;
		}

		/** What the game has sent since this was asked last. */
		TArray<EDiscordProtocol::FFrame> TakeFrames()
		{
			FScopeLock ScopeLock(&Lock);
			TArray<EDiscordProtocol::FFrame> Frames;
			EDiscordProtocol::FFrame Frame;
			while (EDiscordProtocol::Decode(FromGame, Frame) == EDiscordProtocol::ERead::Frame)
			{
				Frames.Add(Frame);
			}
			return Frames;
		}

		int32 GetTries()
		{
			FScopeLock ScopeLock(&Lock);
			return Tries;
		}

		// The game's end

		bool Open()
		{
			FScopeLock ScopeLock(&Lock);
			++Tries;
			bOpen = bRunning;
			ToGame.Reset();
			return bOpen;
		}

		bool Write(const TArray<uint8>& Bytes)
		{
			FScopeLock ScopeLock(&Lock);
			if (bOpen)
			{
				FromGame.Append(Bytes);
			}
			return bOpen;
		}

		bool Read(TArray<uint8>& InOutBytes)
		{
			FScopeLock ScopeLock(&Lock);
			InOutBytes.Append(ToGame);
			ToGame.Reset();
			return bOpen;
		}

	private:
		FCriticalSection Lock;
		TArray<uint8> ToGame;
		TArray<uint8> FromGame;
		int32 Tries = 0;
		bool bRunning = true;
		bool bOpen = false;
	};

	class FFakePipe final : public IEDiscordPipe
	{
	public:
		explicit FFakePipe(const TSharedRef<FFakeDiscord>& InDiscord) : Discord(InDiscord) {}
		virtual bool Open() override { return Discord->Open(); }
		virtual void Close() override { Discord->HangUp(); }
		virtual bool Write(const TArray<uint8>& Bytes) override { return Discord->Write(Bytes); }
		virtual bool Read(TArray<uint8>& InOutBytes) override { return Discord->Read(InOutBytes); }

	private:
		TSharedRef<FFakeDiscord> Discord;
	};

	/** A session with a clock of its own. */
	struct FTestSession
	{
		FTestSession()
			: Session(ApplicationId, MakeUnique<FFakePipe>(Discord), [this](FEDiscordNews&& Item) { News.Add(MoveTemp(Item)); })
		{
		}

		/** Lets Seconds pass, in steps as the worker would. */
		void Pass(double Seconds)
		{
			for (const double End = Now + Seconds; Now < End;)
			{
				Now += FMath::Clamp(Session.Update(Now), 0.01, 0.1);
			}
			Session.Update(Now);
		}

		/** Lets time pass until the game has just greeted Discord. */
		bool PassUntilGreeting()
		{
			for (int32 Step = 0; Step < 1000; ++Step)
			{
				Pass(0.1);
				if (TakeSent() == TEXT("hello"))
				{
					return true;
				}
			}
			return false;
		}

		/** What the game has sent, one word each: hello, the subscription, the version of an activity, ... */
		FString TakeSent()
		{
			TArray<FString> Words;
			for (const EDiscordProtocol::FFrame& Frame : Discord->TakeFrames())
			{
				const FString Command = At(Frame.Json, TEXT("cmd"));
				Words.Add(Frame.Opcode == EOpcode::Handshake ? FString(TEXT("hello"))
					: Frame.Opcode != EOpcode::Message ? FString::Printf(TEXT("%u:%s"), static_cast<uint32>(Frame.Opcode), *Frame.Json)
					: Command.Contains(TEXT("SET_ACTIVITY")) ? TEXT("activity ") + At(Frame.Json, TEXT("nonce")).Replace(TEXT("\""), TEXT(""))
					: Command.Contains(TEXT("SUBSCRIBE")) ? At(Frame.Json, TEXT("evt")).Replace(TEXT("\""), TEXT(""))
					: Command.Replace(TEXT("\""), TEXT("")));
			}
			return FString::Join(Words, TEXT(", "));
		}

		/** The news since this was asked last. */
		FString TakeNews()
		{
			TArray<FString> Words;
			for (const FEDiscordNews& Item : News)
			{
				switch (Item.Kind)
				{
				case FEDiscordNews::EKind::Connected:        Words.Add(TEXT("connected ") + Item.User.DisplayName); break;
				case FEDiscordNews::EKind::Disconnected:     Words.Add(TEXT("disconnected")); break;
				case FEDiscordNews::EKind::Refused:          Words.Add(TEXT("refused ") + Item.Text); break;
				case FEDiscordNews::EKind::ActivityAnswered: Words.Add(FString::Printf(TEXT("%s %lld"), Item.bRefused ? TEXT("no to") : TEXT("yes to"), Item.Version)); break;
				case FEDiscordNews::EKind::Join:             Words.Add(TEXT("join ") + Item.Text); break;
				case FEDiscordNews::EKind::JoinRequest:      Words.Add(Item.User.DisplayName + TEXT(" asks")); break;
				}
			}
			News.Reset();
			return FString::Join(Words, TEXT(", "));
		}

		TSharedRef<FFakeDiscord> Discord = MakeShared<FFakeDiscord>();
		TArray<FEDiscordNews> News;
		FEDiscordSession Session;
		double Now = 1000.0;
	};

	/** A running game whose Discord app the test plays. Puts the project's settings back at the end. */
	struct FTestGame
	{
		explicit FTestGame(bool bDiscordRunning)
		{
			UEDiscordSettings* Settings = GetMutableDefault<UEDiscordSettings>();
			SavedApplicationId = Settings->ApplicationId;
			SavedDefaultImage = Settings->DefaultImage;
			bSavedConnectOnStart = Settings->bConnectOnStart;
			bSavedShowPlatformPresence = Settings->bShowPlatformPresence;
			bSavedShowPlayTime = Settings->bShowPlayTime;
			bSavedRegisterLaunchCommand = Settings->bRegisterLaunchCommand;
			Settings->ApplicationId = ApplicationId;
			Settings->DefaultImage = TEXT("logo");
			Settings->bConnectOnStart = true;
			Settings->bShowPlatformPresence = true;
			Settings->bShowPlayTime = true;
			Settings->bRegisterLaunchCommand = false;

			Discord->SetRunning(bDiscordRunning);
			const TSharedRef<FFakeDiscord> App = Discord;
			EDiscordPipe::SetFactoryForTests([App] { return TUniquePtr<IEDiscordPipe>(MakeUnique<FFakePipe>(App)); });
			Game = MakeUnique<EFTest::FScopedGameInstance>();
			Listener = TStrongObjectPtr<UEDiscordTestListener>(NewObject<UEDiscordTestListener>());
			Get()->OnConnected.AddDynamic(Listener.Get(), &UEDiscordTestListener::HandleConnected);
			Get()->OnDisconnected.AddDynamic(Listener.Get(), &UEDiscordTestListener::HandleDisconnected);
			Get()->OnJoinRequest.AddDynamic(Listener.Get(), &UEDiscordTestListener::HandleJoinRequest);
		}

		~FTestGame()
		{
			Game.Reset();
			EDiscordPipe::SetFactoryForTests(nullptr);
			UEDiscordSettings* Settings = GetMutableDefault<UEDiscordSettings>();
			Settings->ApplicationId = SavedApplicationId;
			Settings->DefaultImage = SavedDefaultImage;
			Settings->bConnectOnStart = bSavedConnectOnStart;
			Settings->bShowPlatformPresence = bSavedShowPlatformPresence;
			Settings->bShowPlayTime = bSavedShowPlayTime;
			Settings->bRegisterLaunchCommand = bSavedRegisterLaunchCommand;
		}

		UEDiscordSubsystem* Get() const { return Game->GetSubsystem<UEDiscordSubsystem>(); }

		/** Plays Discord: greets, and answers every activity. Returns whether one like Wanted has been shown. */
		bool Shows(const TCHAR* Wanted)
		{
			for (const EDiscordProtocol::FFrame& Frame : Discord->TakeFrames())
			{
				if (Frame.Opcode == EOpcode::Handshake)
				{
					Discord->Send(Ready);
				}
				else if (At(Frame.Json, TEXT("cmd")).Contains(TEXT("SET_ACTIVITY")))
				{
					Shown = At(Frame.Json, TEXT("args.activity"));
					++ShownCount;
					if (bIsSilent)
					{
						continue;
					}
					Discord->Send(FString::Printf(TEXT("{\"cmd\":\"SET_ACTIVITY\",\"evt\":%s,\"data\":%s,\"nonce\":%s}"), bRefuses ? TEXT("\"ERROR\"") : TEXT("null"),
						bRefuses ? TEXT("{\"code\":4000,\"message\":\"child is invalid\"}") : TEXT("{}"), *At(Frame.Json, TEXT("nonce"))));
				}
				else
				{
					Other.Add(Frame.Json);
				}
			}
			return Shown.Contains(Wanted, ESearchCase::CaseSensitive);
		}

		TSharedRef<FFakeDiscord> Discord = MakeShared<FFakeDiscord>();
		TUniquePtr<EFTest::FScopedGameInstance> Game;
		TStrongObjectPtr<UEDiscordTestListener> Listener;

		/** The activity Discord shows, how often it got one, and what else it was sent. */
		FString Shown;
		int32 ShownCount = 0;
		TArray<FString> Other;
		bool bRefuses = false;
		bool bIsSilent = false;

		TArray<FString> Results;
		UEDiscordSubsystem::FOnResult Record()
		{
			return [this](const FEFResult& Result) { Results.Add(Result.IsSuccess() ? FString(TEXT("Success")) : Result.Code); };
		}

		FString SavedApplicationId;
		FString SavedDefaultImage;
		bool bSavedConnectOnStart = true;
		bool bSavedShowPlatformPresence = true;
		bool bSavedShowPlayTime = true;
		bool bSavedRegisterLaunchCommand = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDiscordFramesTest, "UnrealExtendedDiscord.Protocol.Frames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDiscordFramesTest::RunTest(const FString& Parameters)
{
	using namespace EDiscordProtocol;

	const TArray<uint8> Bytes = Encode(EOpcode::Message, TEXT("{}"));
	TestTrue(TEXT("kind and length are little-endian"), Bytes == TArray<uint8>({ 1, 0, 0, 0, 2, 0, 0, 0, '{', '}' }));

	// Two frames, the first with more than one byte per character, that arrive a byte at a time.
	const FString Text = FString(TEXT("caf\u00e9 \u6771\u4eac ")) + FString::Chr(static_cast<TCHAR>(0xD83C)) + FString::Chr(static_cast<TCHAR>(0xDFAE));
	TArray<uint8> Stream = Encode(EOpcode::Ping, Text);
	Stream.Append(Encode(EOpcode::Close, TEXT("bye")));
	TArray<uint8> Arrived;
	TArray<EDiscordProtocol::FFrame> Frames;
	for (const uint8 Byte : Stream)
	{
		Arrived.Add(Byte);
		EDiscordProtocol::FFrame Frame;
		if (Decode(Arrived, Frame) == ERead::Frame)
		{
			Frames.Add(Frame);
		}
	}
	if (TestEqual(TEXT("both frames arrive"), Frames.Num(), 2))
	{
		TestTrue(TEXT("the first is whole"), Frames[0].Opcode == EOpcode::Ping && Frames[0].Json.Equals(Text));
		TestTrue(TEXT("so is the second"), Frames[1].Opcode == EOpcode::Close && Frames[1].Json.Equals(TEXT("bye")));
	}
	TestEqual(TEXT("nothing is left"), Arrived.Num(), 0);

	EDiscordProtocol::FFrame Frame;
	TArray<uint8> Unknown = { 'H', 'T', 'T', 'P', 0, 0, 0, 0 };
	TestTrue(TEXT("another program's answer is recognized"), Decode(Unknown, Frame) == ERead::Broken);
	TArray<uint8> TooLong = { 1, 0, 0, 0, 0, 0, 0, 0x80 };
	TestTrue(TEXT("a length nobody sends is refused"), Decode(TooLong, Frame) == ERead::Broken);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDiscordActivityTest, "UnrealExtendedDiscord.Protocol.Activity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDiscordActivityTest::RunTest(const FString& Parameters)
{
	using EDiscordProtocol::ActivityToJson;
	using EDiscordTestPrivate::At;

	FEDiscordActivity Activity;
	Activity.Details = TEXT(" Exploring the \"docks\" ");
	Activity.State = TEXT("3");
	Activity.StartTimeUtc = FDateTime::FromUnixTimestamp(1700000000);
	Activity.LargeImage.Image = TEXT("Map_Docks");
	Activity.LargeImage.Text = TEXT("The docks");
	Activity.LargeImage.Url = TEXT("https://example.com/docks");
	Activity.SmallImage.Image = TEXT("https://example.com/Rogue.png");
	Activity.Party.Id = TEXT("lobby-7");
	Activity.Party.Size = 2;
	Activity.Party.MaxSize = 4;
	Activity.StatusText = EEDiscordStatusText::Details;
	Activity.Buttons = { { TEXT("Website"), TEXT("https://example.com") } };

	TArray<FString> Problems;
	FString Json = ActivityToJson(Activity, Problems);
	TestEqual(TEXT("details"), At(Json, TEXT("details")), TEXT("\"Exploring the \\\"docks\\\"\""));
	TestEqual(TEXT("one character is too short for Discord"), At(Json, TEXT("state")), TEXT("\"3\u200b\""));
	TestEqual(TEXT("seconds since 1970"), At(Json, TEXT("timestamps")), TEXT("{\"start\":1700000000}"));
	TestEqual(TEXT("names of art assets are lower case"), At(Json, TEXT("assets.large_image")), TEXT("\"map_docks\""));
	TestEqual(TEXT("addresses are not"), At(Json, TEXT("assets.small_image")), TEXT("\"https://example.com/Rogue.png\""));
	TestEqual(TEXT("the image's link"), At(Json, TEXT("assets.large_url")), TEXT("\"https://example.com/docks\""));
	TestEqual(TEXT("party"), At(Json, TEXT("party.size")), TEXT("[2,4]"));
	TestEqual(TEXT("type"), At(Json, TEXT("type")), TEXT("0"));
	TestEqual(TEXT("status text"), At(Json, TEXT("status_display_type")), TEXT("2"));
	TestEqual(TEXT("button"), At(Json, TEXT("buttons[0].url")), TEXT("\"https://example.com\""));
	TestEqual(TEXT("nobody can join without a secret"), At(Json, TEXT("secrets")), TEXT(""));
	TestEqual(TEXT("nothing is wrong with it"), Problems.Num(), 0);

	// A join secret and buttons exclude each other.
	Activity.Party.JoinSecret = TEXT("secret-7");
	Activity.Party.bPublic = true;
	Json = ActivityToJson(Activity, Problems);
	TestEqual(TEXT("the secret"), At(Json, TEXT("secrets.join")), TEXT("\"secret-7\""));
	TestEqual(TEXT("the party is open"), At(Json, TEXT("party.privacy")), TEXT("1"));
	TestEqual(TEXT("the buttons give way"), At(Json, TEXT("buttons")), TEXT(""));
	TestEqual(TEXT("and the log says so"), Problems.Num(), 1);

	// What Discord would not take is left out and named, never with the secret.
	Problems.Reset();
	Activity.Party.Id = Activity.Party.JoinSecret;
	Activity.Buttons = { { TEXT(""), TEXT("https://example.com") }, { TEXT("Files"), TEXT("file:///etc") }, { TEXT("A label with more than 32 characters"), TEXT("http://example.com") },
		{ TEXT("B"), TEXT("https://example.com/b") }, { TEXT("C"), TEXT("https://example.com/c") } };
	Activity.SmallImage.Url = TEXT("javascript:alert(1)");
	Activity.Details = FString::ChrN(127, TEXT('x')) + FString::Chr(static_cast<TCHAR>(0xD83C)) + FString::Chr(static_cast<TCHAR>(0xDFAE)) + TEXT("tail");
	Activity.Party.Size = 5;
	Json = ActivityToJson(Activity, Problems);
	TestEqual(TEXT("a secret everyone can see lets nobody in"), At(Json, TEXT("secrets")), TEXT(""));
	TestEqual(TEXT("no more than two buttons"), At(Json, TEXT("buttons[1].label")), TEXT("\"B\""));
	TestEqual(TEXT("no third one"), At(Json, TEXT("buttons[2]")), TEXT(""));
	TestEqual(TEXT("a long label is cut"), At(Json, TEXT("buttons[0].label")).Len(), 32 + 2);
	TestEqual(TEXT("only web addresses"), At(Json, TEXT("assets.small_url")), TEXT(""));
	TestEqual(TEXT("a long text is cut to 128 characters"), At(Json, TEXT("details")), TEXT("\"") + FString::ChrN(127, TEXT('x')) + TEXT("\u2026\""));
	TestEqual(TEXT("a group is never larger than its room"), At(Json, TEXT("party.size")), TEXT("[5,5]"));
	TestEqual(TEXT("each problem is named"), Problems.Num(), 5);
	TestFalse(TEXT("without the secret"), FString::Join(Problems, TEXT(" ")).Contains(TEXT("secret-7")));

	// Cutting never leaves half an emoji.
	Activity.Details = FString::ChrN(126, TEXT('x')) + FString::Chr(static_cast<TCHAR>(0xD83C)) + FString::Chr(static_cast<TCHAR>(0xDFAE)) + TEXT("tail");
	Json = ActivityToJson(Activity, Problems);
	TestEqual(TEXT("an emoji goes as a whole"), At(Json, TEXT("details")), TEXT("\"") + FString::ChrN(126, TEXT('x')) + TEXT("\u2026\""));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDiscordMessagesTest, "UnrealExtendedDiscord.Protocol.Messages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDiscordMessagesTest::RunTest(const FString& Parameters)
{
	using EDiscordProtocol::ParseMessage;

	EDiscordProtocol::FMessage Message;
	TestTrue(TEXT("the greeting is read"), ParseMessage(EDiscordTestPrivate::Ready, Message));
	TestEqual(TEXT("event"), Message.Event, TEXT("READY"));
	TestEqual(TEXT("name to show"), Message.User.DisplayName, TEXT("Ada"));
	TestEqual(TEXT("unique name"), Message.User.UserName, TEXT("ada.l"));
	TestEqual(TEXT("picture"), Message.User.AvatarUrl, TEXT("https://cdn.discordapp.com/avatars/80351110224678912/a_8342729096ea3675442027381ff50dfe.png?size=128"));

	TestTrue(TEXT("a user without a name to show"), ParseMessage(TEXT("{\"cmd\":\"DISPATCH\",\"evt\":\"ACTIVITY_JOIN_REQUEST\",\"data\":{\"user\":{\"id\":\"42\",\"username\":\"bob\",\"global_name\":null,\"avatar\":\"../../x\"}}}"), Message));
	TestEqual(TEXT("goes by the unique one"), Message.User.DisplayName, TEXT("bob"));
	TestEqual(TEXT("a picture that is no file name is left out"), Message.User.AvatarUrl, TEXT(""));
	ParseMessage(TEXT("{\"data\":{\"user\":{\"id\":\"42\\\",\\\"x\",\"username\":\"eve\"}}}"), Message);
	TestFalse(TEXT("an id that is no number is no user"), Message.User.IsValid());

	ParseMessage(TEXT("{\"cmd\":\"SET_ACTIVITY\",\"evt\":\"ERROR\",\"data\":{\"code\":4000,\"message\":\"child is invalid\"},\"nonce\":\"17\"}"), Message);
	TestTrue(TEXT("an error"), Message.Version == 17 && Message.ErrorCode == 4000 && Message.ErrorText == TEXT("child is invalid"));
	ParseMessage(TEXT("{\"code\":4000,\"message\":\"Invalid Client ID\"}"), Message);
	TestTrue(TEXT("why Discord hangs up"), Message.ErrorCode == 4000 && Message.ErrorText == TEXT("Invalid Client ID"));
	TestFalse(TEXT("not JSON"), ParseMessage(TEXT("<html>"), Message));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDiscordConnectionTest, "UnrealExtendedDiscord.Connection.Life",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDiscordConnectionTest::RunTest(const FString& Parameters)
{
	using EDiscordTestPrivate::EOpcode;
	EDiscordTestPrivate::FTestSession Test;
	EDiscordTestPrivate::FFakeDiscord& Discord = *Test.Discord;

	// Discord is not running: the connection looks for it less and less often.
	Discord.SetRunning(false);
	Test.Session.SetActivity(TEXT("{\"details\":\"Menu\"}"), 1);
	Test.Pass(1.0 + 2.0 + 4.0 + 8.0 + 0.5);
	TestEqual(TEXT("five looks in the first 15 seconds"), Discord.GetTries(), 5);
	Test.Pass(60.0);
	TestEqual(TEXT("then one every 15 seconds"), Discord.GetTries(), 9);
	TestEqual(TEXT("that is not news"), Test.TakeNews(), TEXT(""));

	// It starts.
	Discord.SetRunning(true);
	Test.Pass(15.0);
	TestEqual(TEXT("the game says who it is"), Test.TakeSent(), TEXT("hello"));
	Discord.Send(EDiscordTestPrivate::Ready);
	Test.Pass(0.1);
	TestEqual(TEXT("then asks for invites and shows the activity"), Test.TakeSent(), TEXT("ACTIVITY_JOIN, ACTIVITY_JOIN_REQUEST, activity 1"));
	Discord.Send(TEXT("{\"cmd\":\"SET_ACTIVITY\",\"evt\":null,\"data\":{},\"nonce\":\"1\"}"));
	Discord.Send(TEXT("{\"cmd\":\"SUBSCRIBE\",\"evt\":null,\"data\":{\"evt\":\"ACTIVITY_JOIN\"},\"nonce\":\"ACTIVITY_JOIN\"}"));
	Discord.Send(TEXT("{\"n\":1}"), EOpcode::Ping);
	Test.Pass(0.1);
	TestEqual(TEXT("news"), Test.TakeNews(), TEXT("connected Ada, yes to 1"));
	TestEqual(TEXT("a ping gets its pong"), Test.TakeSent(), TEXT("4:{\"n\":1}"));

	// Invites, both ways.
	Discord.Send(TEXT("{\"cmd\":\"DISPATCH\",\"evt\":\"ACTIVITY_JOIN\",\"data\":{\"secret\":\"lobby 7\"}}"));
	Discord.Send(TEXT("{\"cmd\":\"DISPATCH\",\"evt\":\"ACTIVITY_JOIN_REQUEST\",\"data\":{\"user\":{\"id\":\"42\",\"username\":\"Bob\"}}}"));
	Test.Pass(0.1);
	TestEqual(TEXT("invites"), Test.TakeNews(), TEXT("join lobby 7, Bob asks"));
	Test.Session.AnswerJoinRequest(TEXT("42"), true);
	Test.Session.AnswerJoinRequest(TEXT("43"), false);
	TestEqual(TEXT("answers"), Test.TakeSent(), TEXT("SEND_ACTIVITY_JOIN_INVITE, CLOSE_ACTIVITY_JOIN_REQUEST"));

	// Discord restarts after a while. The activity comes back by itself.
	Test.Pass(60.0);
	Discord.SetRunning(false);
	Test.Pass(0.1);
	TestEqual(TEXT("it is gone"), Test.TakeNews(), TEXT("disconnected"));
	Discord.SetRunning(true);
	Test.Pass(1.1);
	Discord.Send(EDiscordTestPrivate::Ready);
	Test.Pass(0.1);
	TestEqual(TEXT("and back at once"), Test.TakeSent(), TEXT("hello, ACTIVITY_JOIN, ACTIVITY_JOIN_REQUEST, activity 1"));
	Test.TakeNews();

	// It says why it hangs up. What came before still counts.
	Discord.Send(TEXT("{\"cmd\":\"DISPATCH\",\"evt\":\"ACTIVITY_JOIN\",\"data\":{\"secret\":\"last\"}}"));
	Discord.Send(TEXT("{\"code\":1000,\"message\":\"bye\"}"), EOpcode::Close);
	Discord.HangUp();
	Test.Pass(0.1);
	TestEqual(TEXT("it hangs up"), Test.TakeNews(), TEXT("join last, disconnected"));

	// Something else is at the other end, or nothing that answers.
	TestTrue(TEXT("another greeting"), Test.PassUntilGreeting());
	Discord.Send(TEXT(""), static_cast<EOpcode>(80));
	Test.Pass(0.1);
	TestEqual(TEXT("not Discord"), Test.TakeNews(), TEXT("disconnected"));
	TestTrue(TEXT("another greeting"), Test.PassUntilGreeting());
	Test.Pass(9.0);
	TestEqual(TEXT("it may take its time"), Test.TakeNews(), TEXT(""));
	Test.Pass(1.1);
	TestEqual(TEXT("but not more than ten seconds"), Test.TakeNews(), TEXT("disconnected"));

	// Discord does not know the application.
	TestTrue(TEXT("another greeting"), Test.PassUntilGreeting());
	Discord.Send(TEXT("{\"code\":4000,\"message\":\"Invalid Client ID\"}"), EOpcode::Close);
	Test.Pass(0.1);
	TestEqual(TEXT("turned down"), Test.TakeNews(), TEXT("refused Invalid Client ID (4000)"));
	const int32 Tries = Discord.GetTries();
	Test.Pass(100.0);
	TestEqual(TEXT("asking again would not help"), Discord.GetTries(), Tries);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDiscordLimitTest, "UnrealExtendedDiscord.Connection.Limit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDiscordLimitTest::RunTest(const FString& Parameters)
{
	EDiscordTestPrivate::FTestSession Test;
	Test.Pass(0.1);
	Test.Discord->Send(EDiscordTestPrivate::Ready);
	Test.Pass(0.1);
	Test.TakeSent();

	// A new activity every tenth of a second, for 19 seconds.
	int64 Version = 0;
	for (int32 Index = 0; Index < 190; ++Index)
	{
		Test.Session.SetActivity(FString::Printf(TEXT("{\"details\":\"%d\"}"), Index), ++Version);
		Test.Pass(0.1);
	}
	TestEqual(TEXT("five within 20 seconds"), Test.TakeSent(), TEXT("activity 1, activity 2, activity 3, activity 4, activity 5"));
	Test.Pass(1.5);
	TestEqual(TEXT("then the latest one, and no other"), Test.TakeSent(), TEXT("activity 190"));
	Test.Pass(30.0);
	TestEqual(TEXT("once"), Test.TakeSent(), TEXT(""));
	return true;
}

// Discord takes five activities in 20 seconds, so none of the tests below sends more on one connection.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDiscordSetActivityTest, "UnrealExtendedDiscord.Subsystem.Activity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDiscordSetActivityTest::RunTest(const FString& Parameters)
{
	using EDiscordTestPrivate::At;
	using EDiscordTestPrivate::FTestGame;
	const TSharedRef<FTestGame> Test = MakeShared<FTestGame>(/*bDiscordRunning*/ true);
	UEDiscordSubsystem* Discord = Test->Get();
	TestTrue(TEXT("it looks for Discord by itself"), Discord->GetState() == EEDiscordState::Searching);

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the first activity"), [Test, Discord]() { return Test->Shows(TEXT("logo")) && Discord->IsConnected(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test, Discord]()
	{
		TestEqual(TEXT("the player"), Discord->GetUser().Id, TEXT("80351110224678912"));
		TestFalse(TEXT("a game that sets nothing shows its play time"), At(Test->Shown, TEXT("timestamps.start")).IsEmpty());

		Discord->SetActivityText(TEXT("Exploring the docks"), TEXT("Chapter 3"));
		FEDiscordActivity Activity = Discord->GetActivity();
		Activity.LargeImage.Image = TEXT("docks");
		Discord->SetActivity(Activity, Test->Record());
		TestEqual(TEXT("a callback never runs inside its call"), Test->Results.Num(), 0);
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the activity"), [Test]() { return Test->Shows(TEXT("docks\"}")) && Test->Results.Num() == 1; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test, Discord]()
	{
		TestEqual(TEXT("Discord took it"), Test->Results[0], TEXT("Success"));
		TestEqual(TEXT("the text stayed"), At(Test->Shown, TEXT("details")), TEXT("\"Exploring the docks\""));
		const TArray<FEFServiceStatus> Statuses = FEFServiceStatusRegistry::Collect();
		const FEFServiceStatus* Status = Statuses.FindByPredicate([](const FEFServiceStatus& Item)
		{
			return Item.Service == TEXT("Discord") && Item.State == EEFServiceState::Ready;
		});
		if (TestNotNull(TEXT("Discord reports a ready connection"), Status))
		{
			TestEqual(TEXT("the report omits the player's name"), Status->Summary, TEXT("connected"));
			TestEqual(TEXT("only the presence of an activity is reported"), Status->Details.Num(), 1);
			TestEqual(TEXT("the report omits both activity fields"), Status->Details.FindRef(TEXT("Activity")), TEXT("set"));
		}

		// The same again is not sent; another case is. Discord refuses that one.
		Test->ShownCount = 0;
		Discord->SetActivityText(TEXT("Exploring the docks"), TEXT("Chapter 3"));
		Discord->SetActivity(Discord->GetActivity(), Test->Record());
		Test->bRefuses = true;
		AddExpectedMessage(TEXT("Discord did not take the activity: child is invalid"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
		FEDiscordActivity Activity = Discord->GetActivity();
		Activity.Details = TEXT("exploring THE docks");
		Discord->SetActivity(Activity, Test->Record());
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the refusal"), [Test]() { return Test->Shows(TEXT("exploring THE docks")) && Test->Results.Num() == 3; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test, Discord]()
	{
		TestEqual(TEXT("results"), FString::Join(Test->Results, TEXT(" ")), TEXT("Success Success Failed"));
		TestEqual(TEXT("one activity was sent"), Test->ShownCount, 1);
		TestFalse(TEXT("the shared report omits Discord's error payload"),
			FEFServiceStatusRegistry::FormatReport().Contains(TEXT("child is invalid")));
		Discord->ClearActivity();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("an empty profile"), [Test]() { return Test->Shows(TEXT("")) && Test->Shown.IsEmpty(); }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDiscordOnAndOffTest, "UnrealExtendedDiscord.Subsystem.OnAndOff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDiscordOnAndOffTest::RunTest(const FString& Parameters)
{
	using EDiscordTestPrivate::FTestGame;
	const TSharedRef<FTestGame> Test = MakeShared<FTestGame>(/*bDiscordRunning*/ true);
	UEDiscordSubsystem* Discord = Test->Get();
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	const auto States = MakeShared<TArray<EEDiscordState>>();
	auto* Bus = Test->Game->GetSubsystem<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("Discord message bus"), Bus)) return false;
	Bus->RegisterListener<FEDiscordConnectionChangedMessage>(FGameplayTag::RequestGameplayTag(TEXT("Extended.Discord.ConnectionChanged")),
		[States](FGameplayTag, const FEDiscordConnectionChangedMessage& Change) { States->Add(Change.State); });
#endif
	Discord->SetActivityText(TEXT("On the roofs"), FString());

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the activity"), [Test, Discord]() { return Test->Shows(TEXT("On the roofs")) && Discord->IsConnected(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test, Discord]()
	{
		// The player turns it off, and on again. The profile then shows what it did before.
		TestEqual(TEXT("it is on"), Test->Listener->TakeEvents(), TEXT("connected Ada"));
		Discord->Disconnect();
		TestEqual(TEXT("it is off at once"), Test->Listener->TakeEvents(), TEXT("disconnected"));
		Discord->SetActivity(Discord->GetActivity(), Test->Record());
		Test->Shown.Reset();
		Discord->Connect();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Discord again"), [Test, Discord]() { return Test->Shows(TEXT("On the roofs")) && Discord->IsConnected(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test, Discord]()
	{
		TestEqual(TEXT("while it is off a call says so"), FString::Join(Test->Results, TEXT(" ")), TEXT("NotAvailable"));

		// Discord ends before it has answered.
		Test->bIsSilent = true;
		Discord->SetActivityText(TEXT("In the harbor"), FString());
		Discord->SetActivity(Discord->GetActivity(), Test->Record());
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("an activity without an answer"), [Test]() { return Test->Shows(TEXT("In the harbor")); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test]()
	{
		TestEqual(TEXT("the call waits for the answer"), Test->Results.Num(), 1);
		Test->Discord->HangUp();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the end of the wait"), [Test]() { return Test->Results.Num() == 2; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test, Discord]()
	{
		TestEqual(TEXT("it does not wait for the next Discord"), Test->Results[1], TEXT("NotAvailable"));

		// The application is unknown to Discord.
		Discord->Disconnect();
		Test->Discord->TakeFrames();
		Discord->Connect();
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("a greeting"), [Test]()
	{
		return Test->Discord->TakeFrames().ContainsByPredicate([](const EDiscordProtocol::FFrame& Frame) { return Frame.Opcode == EDiscordProtocol::EOpcode::Handshake; });
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test]()
	{
		AddExpectedMessage(TEXT("Discord turned the game down: Invalid Client ID (4000)"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1, false);
		Test->Discord->Send(TEXT("{\"code\":4000,\"message\":\"Invalid Client ID\"}"), EDiscordProtocol::EOpcode::Close);
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the refusal of the game"), [Discord]() { return Discord->GetState() == EEDiscordState::Refused; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test, Discord]()
	{
		// Without an Application ID nothing runs, and nothing breaks.
		Discord->Disconnect();
		GetMutableDefault<UEDiscordSettings>()->ApplicationId = TEXT("my game");
		TestFalse(TEXT("an id is a number"), Discord->CanConnect());
		Discord->Connect();
		TestTrue(TEXT("it stays off"), Discord->GetState() == EEDiscordState::Off);
		Discord->SetActivityText(TEXT("A"), TEXT("B"));
	}));
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, States]()
	{
		using EState = EEDiscordState;
		const TArray<EState> Expected = { EState::Connected, EState::Off, EState::Searching,
			EState::Connected, EState::Searching, EState::Off, EState::Searching, EState::Refused, EState::Off };
		TestTrue(TEXT("Reconnect and refusal produce one notice per transition"), *States == Expected);
	}));
#endif
	return true;
}

#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDiscordReentrantConnectTest, "UnrealExtendedDiscord.Subsystem.ReentrantConnect",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDiscordReentrantConnectTest::RunTest(const FString&)
{
	EDiscordTestPrivate::FTestGame Test(false);
	auto* Discord = Test.Get();
	auto* Bus = Test.Game->GetSubsystem<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("Discord message bus"), Bus)) return false;
	Discord->Disconnect();
	TArray<EEDiscordState> States;
	auto Listener = Bus->RegisterListener<FEDiscordConnectionChangedMessage>(
		FGameplayTag::RequestGameplayTag(TEXT("Extended.Discord.ConnectionChanged")),
		[&States, Discord](FGameplayTag, const FEDiscordConnectionChangedMessage& Change)
		{
			States.Add(Change.State);
			if (Change.State == EEDiscordState::Searching) Discord->Disconnect();
		});
	Discord->Connect();
	Listener.Unregister();
	TestTrue(TEXT("Disconnect while starting takes precedence"),
		Discord->GetState() == EEDiscordState::Off && States.Num() == 2 &&
		States[0] == EEDiscordState::Searching && States[1] == EEDiscordState::Off);
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDiscordInvitesTest, "UnrealExtendedDiscord.Subsystem.Invites",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDiscordInvitesTest::RunTest(const FString& Parameters)
{
	using EDiscordTestPrivate::At;
	using EDiscordTestPrivate::FTestGame;
	const TSharedRef<FTestGame> Test = MakeShared<FTestGame>(/*bDiscordRunning*/ true);
	UEDiscordSubsystem* Discord = Test->Get();
	const TSharedRef<FString> JoinSecret = MakeShared<FString>();
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	const auto Notices = MakeShared<TArray<bool>>();
	const auto Entries = MakeShared<int32>(0);
	const auto Requests = MakeShared<int32>(0);
	auto* Bus = Test->Game->GetSubsystem<UEFMessageSubsystem>();
	if (!TestNotNull(TEXT("Discord message bus"), Bus)) return false;
	Bus->RegisterListener(FGameplayTag::RequestGameplayTag(TEXT("Extended.Discord.JoinRequestReceived")),
		[Requests](FGameplayTag, const FInstancedStruct& Payload) { if (!Payload.IsValid()) ++*Requests; });
	Bus->RegisterListener<FEDiscordJoinRequestedMessage>(FGameplayTag::RequestGameplayTag(TEXT("Extended.Discord.JoinRequested")),
		[Notices](FGameplayTag, const FEDiscordJoinRequestedMessage& Notice) { Notices->Add(Notice.bPending); });
	Bus->RegisterListener<FEFLobbyEnteredMessage>(EFPlatformMessages::LobbyEntered,
		[Entries](FGameplayTag, const FEFLobbyEnteredMessage&) { ++*Entries; });
#endif

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("Discord"), [Test, Discord]() { return Test->Shows(TEXT("logo")) && Discord->IsConnected(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([Test]()
	{
		// Nobody listens for the first invite. The separate request is a queue barrier:
		// do not consume the pending secret until both copies have been processed.
		Test->Listener->TakeEvents();
		for (int32 Copy = 0; Copy < 2; ++Copy)
			Test->Discord->Send(TEXT("{\"cmd\":\"DISPATCH\",\"evt\":\"ACTIVITY_JOIN\",\"data\":{\"secret\":\"lobby 7\"}}"));
		Test->Discord->Send(TEXT("{\"cmd\":\"DISPATCH\",\"evt\":\"ACTIVITY_JOIN_REQUEST\",\"data\":{\"user\":{\"id\":\"17\",\"username\":\"Ada\"}}}"));
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("pending invite"), [Test]() { return !Test->Listener->Events.IsEmpty(); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test, Discord, JoinSecret]()
	{
		TestEqual(TEXT("A join request is distinct from invite acceptance"), Test->Listener->TakeEvents(), TEXT("Ada (17) asks to join"));
		TestTrue(TEXT("One invite waits"), Discord->TakePendingJoin(*JoinSecret));
		TestEqual(TEXT("it has waited"), *JoinSecret, TEXT("lobby 7"));
		TestFalse(TEXT("but not twice"), Discord->TakePendingJoin(*JoinSecret));
		Discord->OnJoin.AddDynamic(Test->Listener.Get(), &UEDiscordTestListener::HandleJoin);
		Test->Discord->Send(TEXT("{\"cmd\":\"DISPATCH\",\"evt\":\"ACTIVITY_JOIN\",\"data\":{\"secret\":\"lobby 8\"}}"));
		Test->Discord->Send(TEXT("{\"cmd\":\"DISPATCH\",\"evt\":\"ACTIVITY_JOIN_REQUEST\",\"data\":{\"user\":{\"id\":\"42\",\"username\":\"Bob\"}}}"));
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the second invite and a request"), [Test]() { return Test->Listener->Events.Num() == 2; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test, Discord, JoinSecret]()
	{
		TestEqual(TEXT("both are heard"), Test->Listener->TakeEvents(), TEXT("join lobby 8, Bob (42) asks to join"));
		TestFalse(TEXT("what was heard does not wait"), Discord->TakePendingJoin(*JoinSecret));
		FEDiscordUser Bob;
		Bob.Id = TEXT("42");
		Test->Shows(TEXT(""));
		Test->Other.Reset();
		Discord->AnswerJoinRequest(Bob, true);
	}));
#if EF_FOUNDATION_VERSION_AT_LEAST(1, 16)
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Notices, Entries, Requests]()
	{
		TestTrue(TEXT("Pending and direct delivery each announced once"),
			Notices->Num() == 2 && (*Notices)[0] && !(*Notices)[1]);
		TestEqual(TEXT("No user data in the separate Ada and Bob requests"), *Requests, 2);
		TestEqual(TEXT("Neither invite enters a lobby"), *Entries, 0);
	}));
#endif
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the answer"), [Test]() { return Test->Shows(TEXT("")) && Test->Other.Num() == 1; }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test]()
	{
		TestEqual(TEXT("Bob is let in"), At(Test->Other[0], TEXT("args.user_id")), TEXT("\"42\""));
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEDiscordPresenceTest, "UnrealExtendedDiscord.PlatformPresence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEDiscordPresenceTest::RunTest(const FString& Parameters)
{
	using EDiscordTestPrivate::At;
	using EDiscordTestPrivate::FTestGame;
	const TSharedRef<FTestGame> Test = MakeShared<FTestGame>(/*bDiscordRunning*/ false);
	UEFPlatformSubsystem* Platform = Test->Game->GetSubsystem<UEFPlatformSubsystem>();
	UEFPlatformProviderSubsystem* Provider = Platform ? Platform->FindProvider(TEXT("Discord")) : nullptr;
	if (!TestNotNull(TEXT("Discord is a provider of the platform layer"), Provider))
	{
		return false;
	}
	TestTrue(TEXT("next to the store"), Provider->IsCompanion() && Platform->GetExtraProviders(EEFPlatformFeature::Presence).Contains(Provider));
	TestFalse(TEXT("for presence alone"), Provider->SupportsFeature(EEFPlatformFeature::Achievements));

	// The game sets its presence before the player starts Discord.
	FEDiscordParty Party;
	Party.Size = 1;
	Party.MaxSize = 3;
	Test->Get()->SetActivityParty(Party);
	Platform->SetPresence(TEXT("Exploring the docks"), { { TEXT("Discord:state"), TEXT("Chapter 3") }, { TEXT("Discord:large_image"), TEXT("docks") }, { TEXT("connect"), TEXT("+join 7") } });
	Test->Discord->SetRunning(true);

	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the presence"), [Test]() { return Test->Shows(TEXT("Exploring the docks")); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test, Platform]()
	{
		TestEqual(TEXT("it is the first thing Discord shows"), Test->ShownCount, 1);
		TestEqual(TEXT("the second line"), At(Test->Shown, TEXT("state")), TEXT("\"Chapter 3\""));
		TestEqual(TEXT("the image"), At(Test->Shown, TEXT("assets.large_image")), TEXT("\"docks\""));
		TestEqual(TEXT("the group stayed"), At(Test->Shown, TEXT("party.size")), TEXT("[1,3]"));
		TestFalse(TEXT("the store's property did not come along"), Test->Shown.Contains(TEXT("+join")));
		Platform->SetPresence(TEXT("In the menu"), {});
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FEFWaitUntilCommand(this, TEXT("the next presence"), [Test]() { return Test->Shows(TEXT("In the menu")); }));
	ADD_LATENT_AUTOMATION_COMMAND(FEFRunLatentCommand([this, Test, Platform, Provider]()
	{
		TestEqual(TEXT("both lines are replaced"), At(Test->Shown, TEXT("state")), TEXT(""));
		TestEqual(TEXT("the image stays"), At(Test->Shown, TEXT("assets.large_image")), TEXT("\"docks\""));
		GetMutableDefault<UEDiscordSettings>()->bShowPlatformPresence = false;
		TestFalse(TEXT("the project can turn it off"), Platform->GetExtraProviders(EEFPlatformFeature::Presence).Contains(Provider));
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
