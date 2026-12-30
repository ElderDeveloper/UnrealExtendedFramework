// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EDiscordConnection.h"

#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/RunnableThread.h"
#include "Misc/ScopeLock.h"

namespace EDiscordConnectionPrivate
{
	// Why Discord ends a connection. After any other reason it is worth trying again.
	constexpr int32 InvalidClientId = 4000;
	constexpr int32 InvalidVersion = 4004;
}

// FEDiscordSession

FEDiscordSession::FEDiscordSession(const FString& InApplicationId, TUniquePtr<IEDiscordPipe> InPipe, FOnNews InOnNews)
	: ApplicationId(InApplicationId)
	, Pipe(MoveTemp(InPipe))
	, OnNews(MoveTemp(InOnNews))
{
	check(Pipe.IsValid());
}

void FEDiscordSession::SetActivity(const FString& Json, int64 Version)
{
	Activity = Json;
	ActivityVersion = Version;
	bActivityDue = true;
}

void FEDiscordSession::AnswerJoinRequest(const FString& UserId, bool bAccept)
{
	if (Step == EStep::Connected)
	{
		Send(EDiscordProtocol::EOpcode::Message, EDiscordProtocol::MakeJoinAnswer(UserId, bAccept));
	}
}

double FEDiscordSession::Update(double NowSeconds)
{
	if (Step == EStep::Closed && NowSeconds >= NextTrySeconds)
	{
		Open(NowSeconds);
	}
	if (IsOpen())
	{
		Receive(NowSeconds);
	}
	if (Step == EStep::Connected)
	{
		SendActivityWhenAllowed(NowSeconds);
	}

	if (IsOpen())
	{
		return PollSeconds;
	}
	return Step == EStep::Closed ? FMath::Max(NextTrySeconds - NowSeconds, 0.0) : MaxRetrySeconds;
}

void FEDiscordSession::Close()
{
	Pipe->Close();
	Step = EStep::Closed;
}

void FEDiscordSession::Open(double NowSeconds)
{
	Received.Reset();
	if (!Pipe->Open())
	{
		// Discord is not running. Nothing to report: for many players it never is.
		TryLater(NowSeconds);
		return;
	}
	Step = EStep::Greeting;
	GreetingDeadline = NowSeconds + GreetingSeconds;
	Send(EDiscordProtocol::EOpcode::Handshake, EDiscordProtocol::MakeHandshake(ApplicationId));
}

void FEDiscordSession::TryLater(double NowSeconds)
{
	RetrySeconds = FMath::Clamp(RetrySeconds * 2.0, MinRetrySeconds, MaxRetrySeconds);
	NextTrySeconds = NowSeconds + RetrySeconds;
}

void FEDiscordSession::Drop(double NowSeconds, const FString& Reason)
{
	if (Step == EStep::Connected && NowSeconds - ConnectedSeconds > MaxRetrySeconds)
	{
		RetrySeconds = 0.0;  // it worked for a while, so it may be back soon: Discord restarts to update itself
	}
	Pipe->Close();
	Step = EStep::Closed;
	bActivityDue = ActivityVersion > 0;
	TryLater(NowSeconds);

	FEDiscordNews Item;
	Item.Kind = FEDiscordNews::EKind::Disconnected;
	Item.Text = Reason;
	OnNews(MoveTemp(Item));
}

void FEDiscordSession::Receive(double NowSeconds)
{
	// What arrived before the pipe was closed still counts: Discord says why it closes it.
	const bool bPipeOpen = Pipe->Read(Received);
	EDiscordProtocol::FFrame Frame;
	EDiscordProtocol::ERead Read = EDiscordProtocol::ERead::Incomplete;
	while (IsOpen() && (Read = EDiscordProtocol::Decode(Received, Frame)) == EDiscordProtocol::ERead::Frame)
	{
		HandleFrame(NowSeconds, Frame);
	}

	if (!IsOpen())
	{
		return;
	}
	if (Read == EDiscordProtocol::ERead::Broken)
	{
		Drop(NowSeconds, TEXT("what came through it was not from Discord"));
	}
	else if (!bPipeOpen)
	{
		Drop(NowSeconds, TEXT("the Discord app closed it or hangs"));
	}
	else if (Step == EStep::Greeting && NowSeconds >= GreetingDeadline)
	{
		Drop(NowSeconds, TEXT("the Discord app did not answer"));
	}
}

void FEDiscordSession::HandleFrame(double NowSeconds, const EDiscordProtocol::FFrame& Frame)
{
	EDiscordProtocol::FMessage Message;
	const bool bParsed = EDiscordProtocol::ParseMessage(Frame.Json, Message);
	switch (Frame.Opcode)
	{
	case EDiscordProtocol::EOpcode::Message:
		if (bParsed)
		{
			HandleMessage(NowSeconds, Message);
		}
		break;

	case EDiscordProtocol::EOpcode::Ping:
		Send(EDiscordProtocol::EOpcode::Pong, Frame.Json);
		break;

	case EDiscordProtocol::EOpcode::Close:
	{
		const FString Reason = FString::Printf(TEXT("%s (%d)"), Message.ErrorText.IsEmpty() ? TEXT("no reason given") : *Message.ErrorText, Message.ErrorCode);
		if (Message.ErrorCode != EDiscordConnectionPrivate::InvalidClientId && Message.ErrorCode != EDiscordConnectionPrivate::InvalidVersion)
		{
			Drop(NowSeconds, TEXT("the Discord app ended it: ") + Reason);
			break;
		}
		// Asking again would get the same answer.
		Pipe->Close();
		Step = EStep::Refused;
		FEDiscordNews Item;
		Item.Kind = FEDiscordNews::EKind::Refused;
		Item.Text = Reason;
		OnNews(MoveTemp(Item));
		break;
	}

	default:
		break;
	}
}

void FEDiscordSession::HandleMessage(double NowSeconds, const EDiscordProtocol::FMessage& Message)
{
	const bool bIsEvent = Message.Command == TEXT("DISPATCH");
	FEDiscordNews Item;
	if (Message.Command == TEXT("SET_ACTIVITY"))
	{
		Item.Kind = FEDiscordNews::EKind::ActivityAnswered;
		Item.Version = Message.Version;
		Item.bRefused = Message.Event == TEXT("ERROR");
		Item.Text = FString::Printf(TEXT("%s (%d)"), *Message.ErrorText, Message.ErrorCode);
	}
	else if (bIsEvent && Message.Event == TEXT("READY") && Step == EStep::Greeting)
	{
		Step = EStep::Connected;
		ConnectedSeconds = NowSeconds;
		Send(EDiscordProtocol::EOpcode::Message, EDiscordProtocol::MakeSubscription(TEXT("ACTIVITY_JOIN")));
		Send(EDiscordProtocol::EOpcode::Message, EDiscordProtocol::MakeSubscription(TEXT("ACTIVITY_JOIN_REQUEST")));
		Item.Kind = FEDiscordNews::EKind::Connected;
		Item.User = Message.User;
	}
	else if (bIsEvent && Message.Event == TEXT("ACTIVITY_JOIN") && !Message.JoinSecret.IsEmpty())
	{
		Item.Kind = FEDiscordNews::EKind::Join;
		Item.Text = Message.JoinSecret;
	}
	else if (bIsEvent && Message.Event == TEXT("ACTIVITY_JOIN_REQUEST") && Message.User.IsValid())
	{
		Item.Kind = FEDiscordNews::EKind::JoinRequest;
		Item.User = Message.User;
	}
	else
	{
		return;
	}
	OnNews(MoveTemp(Item));
}

void FEDiscordSession::SendActivityWhenAllowed(double NowSeconds)
{
	if (!bActivityDue)
	{
		return;
	}
	if (ActivityTimes.Num() == ActivityLimit)
	{
		if (NowSeconds - ActivityTimes[0] < ActivityLimitSeconds)
		{
			return;  // the latest one goes out once Discord takes it; nobody misses those in between
		}
		ActivityTimes.RemoveAt(0);
	}
	if (Send(EDiscordProtocol::EOpcode::Message, EDiscordProtocol::MakeSetActivity(Activity, ActivityVersion)))
	{
		ActivityTimes.Add(NowSeconds);
		bActivityDue = false;
	}
}

bool FEDiscordSession::Send(EDiscordProtocol::EOpcode Opcode, const FString& Json)
{
	return Pipe->Write(EDiscordProtocol::Encode(Opcode, Json));
}

// FEDiscordWorker

FEDiscordWorker::FEDiscordWorker(const FString& ApplicationId, TUniquePtr<IEDiscordPipe> Pipe)
	: Session(ApplicationId, MoveTemp(Pipe), [this](FEDiscordNews&& Item) { News.Enqueue(MoveTemp(Item)); })
{
	Wake = FPlatformProcess::GetSynchEventFromPool(/*bIsManualReset*/ false);
	Thread = FRunnableThread::Create(this, TEXT("ExtendedDiscord"), 0, TPri_BelowNormal);
}

FEDiscordWorker::~FEDiscordWorker()
{
	if (Thread)
	{
		Stop();
		Thread->WaitForCompletion();
		delete Thread;
	}
	FPlatformProcess::ReturnSynchEventToPool(Wake);
}

void FEDiscordWorker::SetActivity(const FString& Json, int64 Version)
{
	{
		FScopeLock ScopeLock(&Lock);
		NewActivity = FActivity{ Json, Version };
	}
	Wake->Trigger();
}

void FEDiscordWorker::AnswerJoinRequest(const FString& UserId, bool bAccept)
{
	{
		FScopeLock ScopeLock(&Lock);
		NewJoinAnswers.Add(FJoinAnswer{ UserId, bAccept });
	}
	Wake->Trigger();
}

bool FEDiscordWorker::GetNews(FEDiscordNews& OutNews)
{
	return News.Dequeue(OutNews);
}

uint32 FEDiscordWorker::Run()
{
	while (!bStop.load())
	{
		TOptional<FActivity> Activity;
		TArray<FJoinAnswer> JoinAnswers;
		{
			FScopeLock ScopeLock(&Lock);
			Swap(Activity, NewActivity);
			Swap(JoinAnswers, NewJoinAnswers);
		}
		if (Activity.IsSet())
		{
			Session.SetActivity(Activity->Json, Activity->Version);
		}
		for (const FJoinAnswer& Answer : JoinAnswers)
		{
			Session.AnswerJoinRequest(Answer.UserId, Answer.bAccept);
		}

		const double IdleSeconds = Session.Update(FPlatformTime::Seconds());
		Wake->Wait(FTimespan::FromSeconds(FMath::Max(IdleSeconds, 0.01)));
	}
	Session.Close();
	return 0;
}

void FEDiscordWorker::Stop()
{
	bStop.store(true);
	Wake->Trigger();
}
