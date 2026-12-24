// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLPIE.h"
#include "Window/ESQLWindowKit.h"

/** The sessions of the running game and the values that the PIE inspector shows. */
namespace ESQL::Window::Play
{
	/** One open SQL session of the game. */
	struct FPlayer
	{
		TWeakPtr<FESQLSession> Session;
		/** Server, Client 1, Standalone ... */
		FString Role;
		FESQLPlayInfo Info;
		/** Unique while the game runs. */
		const FString& Id() const { return Info.Source; }
	};
	TArray<FPlayer> FindPlayers();
	bool IsGameRunning();

	/** A value for a narrow place. */
	FString Short(const FESQLValue& Value, int32 MaxLetters = 160);
	FCell CellOf(const FESQLValue& Value, int32 MaxLetters = 160);
	/** What happened to a row: "reward 120 → 90", or its values when the row is new or gone. */
	FString Story(const TArray<FString>& Columns, const TArray<FESQLValue>& Before, const TArray<FESQLValue>& After, const TArray<FString>& Keys);
	FString KeyText(const TArray<FString>& Columns, const TArray<FESQLValue>& Row, const TArray<FString>& Keys);
}
