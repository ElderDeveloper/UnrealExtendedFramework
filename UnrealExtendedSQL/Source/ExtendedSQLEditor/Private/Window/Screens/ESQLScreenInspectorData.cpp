// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/Screens/ESQLScreenInspectorData.h"

#include "ESQLSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Window/ESQLVisibility.h"

namespace ESQL::Window::Play
{
namespace
{
	FString RoleOf(const UWorld& World, int32& Clients, int32& Games)
	{
		switch (World.GetNetMode())
		{
		case NM_DedicatedServer: return TEXT("Dedicated server");
		case NM_ListenServer: return TEXT("Server");
		case NM_Client: return FString::Printf(TEXT("Client %d"), ++Clients);
		default: return FString::Printf(TEXT("Game %d"), ++Games);
		}
	}
}

TArray<FPlayer> FindPlayers()
{
	TArray<FPlayer> Result;
	int32 Clients = 0, Games = 0;
	for (const auto& Context : GEngine->GetWorldContexts())
	{
		const UWorld* World = Context.WorldType == EWorldType::PIE ? Context.World() : nullptr;
		if (!World || !World->GetGameInstance()) continue;
		const FString Role = RoleOf(*World, Clients, Games);
		const auto* Owner = World->GetGameInstance()->GetSubsystem<UESQLSubsystem>();
		TArray<TSharedPtr<FESQLSession>> Sessions;
		if (Owner) Owner->GetPlaySessions(Sessions);
		for (const auto& Session : Sessions)
		{
			FPlayer Player;
			if (!Session || !FESQLPIE::Describe(*Session, Player.Info)) continue;
			Player.Session = Session;
			Player.Role = Role;
			Result.Add(MoveTemp(Player));
		}
	}
	// One game needs no number.
	if (Games == 1)
		for (auto& Player : Result)
			if (Player.Role == TEXT("Game 1")) Player.Role = TEXT("Standalone");
	return Result;
}

bool IsGameRunning()
{
	for (const auto& Context : GEngine->GetWorldContexts())
		if (Context.WorldType == EWorldType::PIE && Context.World()) return true;
	return false;
}

FString Short(const FESQLValue& Value, int32 MaxLetters)
{
	const FString Text = Plain(Value);
	return Text.Len() > MaxLetters ? Text.Left(MaxLetters) + TEXT("…") : Text;
}

FCell CellOf(const FESQLValue& Value, int32 MaxLetters) { return Value.Type == EESQLType::Null ? FCell::Null() : FCell(Short(Value, MaxLetters)); }

/** A value inside a sentence. An empty text would look like a missing one. */
static FString InLine(const FESQLValue& Value) { return Value.Type == EESQLType::Text && Value.TextValue.IsEmpty() ? FString(TEXT("''")) : Short(Value, 48); }

FString Story(const TArray<FString>& Columns, const TArray<FESQLValue>& Before, const TArray<FESQLValue>& After, const TArray<FString>& Keys)
{
	TArray<FString> Parts;
	for (int32 I = 0; I < Columns.Num(); ++I)
	{
		const bool bOld = Before.IsValidIndex(I), bNew = After.IsValidIndex(I);
		if (bOld && bNew)
		{
			if (!(Before[I] == After[I])) Parts.Add(Columns[I] + TEXT(" ") + InLine(Before[I]) + TEXT(" → ") + InLine(After[I]));
		}
		else if (!Keys.Contains(Columns[I]) && (bOld || bNew)) Parts.Add(Columns[I] + TEXT(" ") + InLine(bOld ? Before[I] : After[I]));
	}
	return FString::Join(Parts, TEXT(" · "));
}

FString KeyText(const TArray<FString>& Columns, const TArray<FESQLValue>& Row, const TArray<FString>& Keys)
{
	TArray<FString> Parts;
	for (const FString& Key : Keys)
		if (const int32 At = Columns.IndexOfByKey(Key); Row.IsValidIndex(At)) Parts.Add(Short(Row[At], 64));
	return FString::Join(Parts, TEXT(" / "));
}
}
