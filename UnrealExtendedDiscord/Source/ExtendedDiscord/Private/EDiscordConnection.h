// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Queue.h"
#include "EDiscordPipe.h"
#include "EDiscordProtocol.h"
#include "EDiscordTypes.h"
#include "HAL/CriticalSection.h"
#include "HAL/Runnable.h"
#include "Misc/Optional.h"
#include <atomic>

class FEvent;
class FRunnableThread;

/** News from the connection. */
struct FEDiscordNews
{
	enum class EKind : uint8
	{
		/** Discord is there. User: the player. */
		Connected,
		/** The connection has ended, or something was there that did not greet back. Text: why. It is tried again. */
		Disconnected,
		/** Discord does not want this game. Text: why. The connection does nothing any more. */
		Refused,
		/** Discord took the activity of Version, or with bRefused did not. Text: why. */
		ActivityAnswered,
		/** The player accepted an invite. Text: the join secret. */
		Join,
		/** User asks to join the player. */
		JoinRequest
	};

	EKind Kind = EKind::Disconnected;
	FEDiscordUser User;
	FString Text;
	int64 Version = 0;
	bool bRefused = false;
};

/**
 * One connection to the Discord app, from looking for it to showing the activity on it.
 *
 * Has no thread and no clock of its own: its owner calls Update with the time, which does what is due.
 * FEDiscordWorker does that on a thread; tests do it with a time they make up.
 */
class FEDiscordSession
{
public:
	using FOnNews = TFunction<void(FEDiscordNews&&)>;

	/** Discord takes this many activities within ActivityLimitSeconds. */
	static constexpr int32 ActivityLimit = 5;
	static constexpr double ActivityLimitSeconds = 20.0;

	/** The pause between two looks for Discord. It gets longer, so that a player without Discord pays nothing for it. */
	static constexpr double MinRetrySeconds = 1.0;
	static constexpr double MaxRetrySeconds = 15.0;

	/** Discord answers the greeting at once. What does not is not Discord. */
	static constexpr double GreetingSeconds = 10.0;

	/** How often to look for news while connected. */
	static constexpr double PollSeconds = 0.1;

	FEDiscordSession(const FString& InApplicationId, TUniquePtr<IEDiscordPipe> InPipe, FOnNews InOnNews);

	/** Shows this from now on, again whenever Discord comes back. An empty Json shows nothing. */
	void SetActivity(const FString& Json, int64 Version);

	void AnswerJoinRequest(const FString& UserId, bool bAccept);

	/** Does what is due at NowSeconds. Returns for how many seconds there is nothing to do, unless something is asked for. */
	double Update(double NowSeconds);

	/** Discord takes the activity off the player's profile then. */
	void Close();

private:
	enum class EStep : uint8
	{
		/** Not connected. Tried at NextTrySeconds. */
		Closed,
		/** The game has said who it is; Discord has not answered yet. */
		Greeting,
		Connected,
		Refused
	};

	bool IsOpen() const { return Step == EStep::Greeting || Step == EStep::Connected; }

	void Open(double NowSeconds);
	void TryLater(double NowSeconds);

	/** Ends the connection, to be tried again. */
	void Drop(double NowSeconds, const FString& Reason);

	void Receive(double NowSeconds);
	void HandleFrame(double NowSeconds, const EDiscordProtocol::FFrame& Frame);
	void HandleMessage(double NowSeconds, const EDiscordProtocol::FMessage& Message);
	void SendActivityWhenAllowed(double NowSeconds);

	/** A pipe that fails is closed. The next Receive notices. */
	bool Send(EDiscordProtocol::EOpcode Opcode, const FString& Json);

	const FString ApplicationId;
	const TUniquePtr<IEDiscordPipe> Pipe;
	const FOnNews OnNews;

	EStep Step = EStep::Closed;
	TArray<uint8> Received;
	double NextTrySeconds = 0.0;
	double RetrySeconds = 0.0;
	double GreetingDeadline = 0.0;
	double ConnectedSeconds = 0.0;

	FString Activity;
	int64 ActivityVersion = 0;
	/** Discord does not have the latest activity yet. */
	bool bActivityDue = false;
	/** When the latest activities were sent, oldest first. */
	TArray<double> ActivityTimes;
};

/** Runs a session on a thread of its own, because a pipe can make its user wait. */
class FEDiscordWorker final : public FRunnable
{
public:
	FEDiscordWorker(const FString& ApplicationId, TUniquePtr<IEDiscordPipe> Pipe);

	/** Ends the connection and waits for the thread. */
	virtual ~FEDiscordWorker() override;

	// Game thread

	void SetActivity(const FString& Json, int64 Version);
	void AnswerJoinRequest(const FString& UserId, bool bAccept);

	/** The next news, oldest first. Returns false when there is none. */
	bool GetNews(FEDiscordNews& OutNews);

	//~ Begin FRunnable
	virtual uint32 Run() override;
	virtual void Stop() override;
	//~ End FRunnable

private:
	struct FActivity
	{
		FString Json;
		int64 Version = 0;
	};

	struct FJoinAnswer
	{
		FString UserId;
		bool bAccept = false;
	};

	/** The thread's own. */
	FEDiscordSession Session;

	/** What the game has asked for since the thread last looked. Guarded by Lock. */
	FCriticalSection Lock;
	TOptional<FActivity> NewActivity;
	TArray<FJoinAnswer> NewJoinAnswers;

	/** From the thread to the game. */
	TQueue<FEDiscordNews, EQueueMode::Spsc> News;

	FEvent* Wake = nullptr;
	FRunnableThread* Thread = nullptr;
	std::atomic<bool> bStop{ false };
};
