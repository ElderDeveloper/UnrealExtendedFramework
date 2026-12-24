// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLHostStream.h"

#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

/** Shared by the host stream stress tests. An authority in memory and the frame loop of one channel. */
namespace ESQL::HostStress
{
	inline int32 Option(const TCHAR* Match, int32 Default)
	{
		FParse::Value(FCommandLine::Get(), Match, Default);
		return Default;
	}

	/** Finish every queued job. A projection never completes halfway through a frame of these tests. */
	inline bool Await(FESQLHostStream& Host)
	{
		const double Deadline = FPlatformTime::Seconds() + 30;
		while (Host.Pending())
		{
			if (!Host.Pump() || FPlatformTime::Seconds() > Deadline) return false;
			if (Host.Pending()) FPlatformProcess::SleepNoStats(0);
		}
		return Host.Pump();
	}

	struct FWorld
	{
		TSharedPtr<FESQLSession> Session;
		TArray<FString> Tables;

		~FWorld() { if (Session) Session->Close(); }

		FString Open(const FString& Schema, TArray<FString> Names)
		{
			Tables = MoveTemp(Names);
			FESQLProfile Profile;
			Profile.Id = TEXT("host_stress");
			Profile.InitialSchema = Schema;
			Profile.Limits.MaxCommandSteps = 5000000;
			Profile.Limits.MaxStatements = 256;
			for (const auto& Name : Tables) Profile.Resident.Add({Name, {}, false});
			return FESQLSession::Open(Profile, Session).Message;
		}

		/** Commit and publish before returning. Empty means success. */
		FString Commit(FESQLCommand Command)
		{
			TOptional<FESQLResult> Done;
			Session->Write(MoveTemp(Command), [&Done](FESQLResult Result) { Done = MoveTemp(Result); });
			const double Deadline = FPlatformTime::Seconds() + 30;
			while (!Done)
			{
				if (FPlatformTime::Seconds() > Deadline) Session->Close();
				Session->Update();
				if (!Done) FPlatformProcess::SleepNoStats(0);
			}
			return Done->IsSuccess() ? FString() : TEXT("Commit failed. ") + Done->Message;
		}

		FString Run(const TArray<FString>& Sql)
		{
			FESQLCommand Command;
			for (const auto& Text : Sql) Command.Statements.AddDefaulted_GetRef().Sql = Text;
			return Commit(MoveTemp(Command));
		}

		TSharedRef<const FESQLResidentCut> Pin() const { return Session->PinResidents(Tables).ToSharedRef(); }
	};

	inline uint64 PacketStream(const TArray<uint8>& Packet)
	{
		int64 Stream = 0;
		FMemory::Memcpy(&Stream, Packet.GetData() + 1, sizeof(Stream));
		return uint64(Stream);
	}

	/** One viewer behind an ordered and reliable transport. A message takes Latency frames in each direction. */
	struct FLink
	{
		struct FMail
		{
			int32 Due;
			TArray<uint8> Bytes;
		};
		FESQLHostStream Host;
		FESQLStreamClient Guest;
		FESQLViewer Viewer;
		TSharedPtr<const FESQLPolicy> Policy;
		TArray<FMail> Down, Up;
		/** Streams whose baseline left the host. The authority admits two in a minute and then closes the channel. */
		TSet<uint64> Baselines;
		int32 Latency = 3, Packets = 0, Applied = 0;
		int64 Bytes = 0;

		/** Network input arrives before the game commits and publishes. */
		bool Receive(int32 Frame)
		{
			while (!Down.IsEmpty() && Down[0].Due <= Frame)
			{
				TArray<uint8> Receipt, Confirmation;
				const auto Packet = MoveTemp(Down[0].Bytes);
				Down.RemoveAt(0);
				if (!Guest.Receive(Packet, [this](const FESQLProjection&) { ++Applied; return true; }, Receipt, Confirmation)) return false;
				if (!Receipt.IsEmpty()) Up.Add({Frame + Latency, MoveTemp(Receipt)});
				if (!Confirmation.IsEmpty()) Up.Add({Frame + Latency, MoveTemp(Confirmation)});
			}
			while (!Up.IsEmpty() && Up[0].Due <= Frame)
			{
				const auto Reply = MoveTemp(Up[0].Bytes);
				Up.RemoveAt(0);
				if (!Host.Acknowledge(Reply)) return false;
			}
			return true;
		}

		bool Send(int32 Frame)
		{
			if (!Await(Host)) return false;
			TArray<uint8> Packet;
			while (Host.Pop(Packet))
			{
				if (Packet[0] == 0x71) Baselines.Add(PacketStream(Packet));
				Bytes += Packet.Num();
				++Packets;
				Down.Add({Frame + Latency, Packet});
			}
			return true;
		}

		bool Settled() const { return Down.IsEmpty() && Up.IsEmpty() && Host.Idle(); }

		/** The guest's rows against a fresh projection of the same cut, in any order. */
		bool Matches(const TSharedRef<const FESQLResidentCut>& Cut) const
		{
			FESQLProjection Expected;
			if (!Policy->ProjectPinned(*Cut, Viewer, Expected).IsSuccess() || Guest.Stale() ||
				Guest.Rows().Num() != Expected.Num()) return false;
			TMap<FString, TMap<FESQLKey, const FESQLProjectedRow*>> Index;
			for (const auto& Row : Guest.Rows()) Index.FindOrAdd(Row.Table).Add(Row.Key, &Row);
			for (const auto& Row : Expected)
			{
				const auto* Table = Index.Find(Row.Table);
				const auto* Found = Table ? Table->FindRef(Row.Key) : nullptr;
				if (!Found || Found->Shown != Row.Shown || Found->Values != Row.Values) return false;
			}
			return true;
		}
	};
}
