// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EDiscordTypes.h"

/**
 * The messages between the game and the Discord app, as Discord documents them under "RPC over IPC"
 * (docs.discord.com/developers/topics/rpc).
 *
 * Each travels in a frame: its kind and its length, four bytes each, then JSON.
 */
namespace EDiscordProtocol
{
	enum class EOpcode : uint32
	{
		/** The game's first frame: who it is. */
		Handshake = 0,
		/** Commands, answers and events. */
		Message = 1,
		/** Discord ends the connection and says why. */
		Close = 2,
		Ping = 3,
		Pong = 4
	};

	struct FFrame
	{
		EOpcode Opcode = EOpcode::Message;
		FString Json;
	};

	enum class ERead : uint8
	{
		/** A frame was taken off the bytes. */
		Frame,
		/** The next frame has not arrived in full. */
		Incomplete,
		/** The bytes are not from Discord. */
		Broken
	};

	TArray<uint8> Encode(EOpcode Opcode, const FString& Json);

	/** Takes the first frame off the front of InOutBytes. */
	ERead Decode(TArray<uint8>& InOutBytes, FFrame& OutFrame);

	// What the game sends

	FString MakeHandshake(const FString& ApplicationId);

	/** Event: ACTIVITY_JOIN or ACTIVITY_JOIN_REQUEST. */
	FString MakeSubscription(const TCHAR* Event);

	/** ActivityJson comes from ActivityToJson; empty shows nothing. Discord's answer repeats Version. */
	FString MakeSetActivity(const FString& ActivityJson, int64 Version);

	FString MakeJoinAnswer(const FString& UserId, bool bAccept);

	/**
	 * The activity in Discord's words. Discord refuses an activity as a whole for one bad field, so texts are
	 * cut to its limits and what it would not take is left out. OutProblems says what and why, for the log; a
	 * join secret is never part of it.
	 */
	FString ActivityToJson(const FEDiscordActivity& Activity, TArray<FString>& OutProblems);

	// What Discord sends

	struct FMessage
	{
		/** The command it answers, or DISPATCH for an event. */
		FString Command;
		/** READY, ERROR, ACTIVITY_JOIN, ... or empty for a plain answer. */
		FString Event;
		/** Of a SET_ACTIVITY answer: the version it is about. */
		int64 Version = 0;
		/** READY: the player. ACTIVITY_JOIN_REQUEST: who asks. */
		FEDiscordUser User;
		/** ACTIVITY_JOIN. */
		FString JoinSecret;
		/** ERROR and the Close frame. */
		int32 ErrorCode = 0;
		FString ErrorText;
	};

	/** Reads a Message or Close frame. Returns false when it is not JSON. */
	bool ParseMessage(const FString& Json, FMessage& OutMessage);

	/** Discord's ids are long numbers. Anything else must not get into a message or an address. */
	bool IsId(const FString& Text);
}
