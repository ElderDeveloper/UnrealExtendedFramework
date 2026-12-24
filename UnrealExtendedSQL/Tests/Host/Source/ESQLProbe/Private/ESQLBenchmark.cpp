// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLProbeRequest.h"

#include "ESQLStream.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformMemory.h"
#include "Misc/CommandLine.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

namespace ESQLProbe::Templates
{
	constexpr int32 SampleCount = 100;
	constexpr int32 UpdateCount = 10;
	constexpr int32 GuestBytesPerSecond = 8000;

	static FESQLStatement Lookup(int32 Id)
	{
		FESQLStatement Query;
		Query.MaxReadSteps = 1500;
		Query.Sql = TEXT("SELECT i.price FROM stock s JOIN catalog.items i ON i.id=s.zone*1000+s.slot ")
			TEXT("WHERE s.zone=:zone AND s.slot=:slot");
		Query.Parameters.Add(TEXT("zone"), FESQLValue::Integer(Id / 1000));
		Query.Parameters.Add(TEXT("slot"), FESQLValue::Integer(Id % 1000));
		return Query;
	}

	static bool Matches(const FESQLResult& Result, int64 Expected)
	{
		return Result.IsSuccess() && Result.Rows.Num() == 1 && Result.Rows[0].Num() == 1
			&& Result.Rows[0][0] == FESQLValue::Integer(Expected);
	}

	static int64 Price(int32 Id)
	{
		return 1 + Id % 997;
	}

	struct FRun
	{
		const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ESQLBenchmark"));
		FESQLProfile Profile;
		TSharedPtr<FESQLSession> Session;
		TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
		TMap<FString, TArray<TSharedPtr<FJsonValue>>> Samples;
		FString Failure;
		int32 Rows = 0;
		int32 Iteration = 0;
		int32 Frame = -10;
		int32 Completed = 0;
		double LastTick = 0;
		FESQLStreamServer Sender;
		FESQLStreamClient Receiver;
		TArray<TSharedPtr<FJsonValue>> Transfers;
		double LastDelivery = 0;

		bool Check(bool bPass, const FString& Label, const FESQLResult& Result = {})
		{
			if (!bPass && Failure.IsEmpty()) Failure = Label + TEXT(" ") + Result.Message;
			return bPass;
		}

		void Record(const FString& Label, double Value)
		{
			Samples.FindOrAdd(Label).Add(MakeShared<FJsonValueNumber>(Value));
		}

		bool Configure()
		{
			FString Json;
			if (!FFileHelper::LoadFileToString(Json, *(Directory / TEXT("profile.json")))) return false;
			Profile.CatalogPath = Directory / TEXT("catalog.db");
			const FString WorldPath = Directory / TEXT("world.db");
			if (FParse::Param(FCommandLine::Get(), TEXT("ESQLMemory"))) Profile.SnapshotPath = WorldPath;
			else
			{
				Profile.Path = WorldPath;
				Profile.OpenMode = EESQLOpenMode::OpenExisting;
			}
			const FESQLResult Parsed = FESQLProfile::FromJson(Json, TEXT("world"), Profile);
			if (!Check(Parsed.IsSuccess(), TEXT("Load profile"), Parsed)) return false;
			Rows = Profile.Id == TEXT("small") ? 1000 : Profile.Id == TEXT("medium") ? 100000 :
				Profile.Id == TEXT("large") ? 1000000 : 0;
			Report->SetStringField(TEXT("size"), Profile.Id);
			Report->SetStringField(TEXT("engine"), FEngineVersion::Current().ToString());
			Report->SetStringField(TEXT("platform"), FPlatformProperties::PlatformName());
			Report->SetStringField(TEXT("cpu"), FPlatformMisc::GetCPUBrand());
			Report->SetStringField(TEXT("gpu"), FPlatformMisc::GetPrimaryGPUBrand());
			Report->SetBoolField(TEXT("editor_build"), WITH_EDITOR != 0);
			Report->SetBoolField(TEXT("shipping_build"), UE_BUILD_SHIPPING != 0);
			Report->SetBoolField(TEXT("null_rhi"), FParse::Param(FCommandLine::Get(), TEXT("NullRHI")));
			Report->SetBoolField(TEXT("memory_world"), Profile.Storage == EESQLStorage::Memory);
			const FPlatformMemoryStats Memory = FPlatformMemory::GetStats();
			Report->SetNumberField(TEXT("ram_bytes"), Memory.TotalPhysical);
			Report->SetNumberField(TEXT("process_before_bytes"), Memory.UsedPhysical);
			return Rows && (Profile.Storage == EESQLStorage::Memory) == (Rows == 1000);
		}

		bool Read(const FString& Label, FESQLStatement Query, int64 Expected)
		{
			const double Start = FPlatformTime::Seconds();
			const FESQLResult Answer = Await(*Session, [&](FESQLSession::FCallback Done)
			{
				Session->Read(MoveTemp(Query), MoveTemp(Done));
			});
			Record(Label + TEXT("_us"), (FPlatformTime::Seconds() - Start) * 1e6);
			Record(Label + TEXT("_steps"), Answer.Steps);
#if WITH_EDITOR
			if (Label == TEXT("cold") || Label == TEXT("warm"))
			{
				Record(Label + TEXT("_queued_us"), Answer.QueuedUs);
				Record(Label + TEXT("_execution_us"), Answer.ExecutionUs);
				Record(Label + TEXT("_delivery_us"), Answer.DeliveryUs);
			}
#endif
			return Check(Matches(Answer, Expected), Label, Answer);
		}

		bool Write(const FString& Label, int32 Count)
		{
			FESQLCommand Command;
			for (int32 Slot = 0; Slot < Count; ++Slot)
			{
				FESQLStatement& Part = Command.Statements.AddDefaulted_GetRef();
				Part.Sql = TEXT("UPDATE stock SET amount=amount+1 WHERE zone=0 AND slot=:slot");
				Part.Parameters.Add(TEXT("slot"), FESQLValue::Integer(Slot));
				Part.ExpectedChanges = 1;
			}
			const double Start = FPlatformTime::Seconds();
			const FESQLResult Answer = Await(*Session, [&](FESQLSession::FCallback Done)
			{
				Session->Write(MoveTemp(Command), MoveTemp(Done));
			});
			Record(Label + TEXT("_us"), (FPlatformTime::Seconds() - Start) * 1e6);
			Record(Label + TEXT("_steps"), Answer.Steps);
			return Check(Answer.IsSuccess() && Answer.Changes == Count, Label, Answer);
		}

		bool RunPair()
		{
			const double Start = FPlatformTime::Seconds();
			const FESQLResult Opened = FESQLSession::Open(Profile, Session);
			Record(TEXT("open_us"), (FPlatformTime::Seconds() - Start) * 1e6);
			if (!Check(Opened.IsSuccess(), TEXT("Open"), Opened)) return false;
			const int32 Id = (Iteration * 7919 + 101) % Rows;
			FESQLStatement Indexed, Scan;
			Indexed.Sql = TEXT("SELECT count(*) FROM stock INDEXED BY flagged_stock WHERE flagged=1");
			Scan.Sql = TEXT("SELECT count(*) FROM stock NOT INDEXED WHERE flagged=1");
			if (!Read(TEXT("cold"), Lookup(Id), Price(Id)) || !Read(TEXT("warm"), Lookup(Id), Price(Id))
				|| !Read(TEXT("indexed"), MoveTemp(Indexed), Rows / 100)
				|| !Read(TEXT("scan"), MoveTemp(Scan), Rows / 100)
				|| !Write(TEXT("single"), 1) || !Write(TEXT("batch_16"), 16)) return false;
			if (++Iteration == SampleCount) return true;
			const FESQLResult Closed = Session->Close();
			Session.Reset();
			return Check(Closed.IsSuccess(), TEXT("Close"), Closed);
		}

		// One real SQL request per engine tick, with no waiting on this thread.
		bool RunFrame()
		{
			const double Start = FPlatformTime::Seconds();
			Session->Update();
			if (Frame < SampleCount)
			{
				const int32 Id = (Frame + 10) * 13 % Rows;
				Session->Read(Lookup(Id), [this, Id](FESQLResult Answer)
				{
					if (Check(Matches(Answer, Price(Id)), TEXT("Frame read"), Answer)) ++Completed;
				});
			}
			const double End = FPlatformTime::Seconds();
			if (Frame >= 0 && Frame < SampleCount)
			{
				Record(TEXT("game_thread_us"), (End - Start) * 1e6);
				Record(TEXT("frame_interval_us"), (Start - LastTick) * 1e6);
			}
			LastTick = Start;
			++Frame;
			return Check(Frame < SampleCount + 1000, TEXT("Frame read timeout")) && Failure.IsEmpty();
		}

		bool Project(FESQLProjection& Out)
		{
			const FESQLResult Answer = Await(*Session, [&](FESQLSession::FCallback Done)
			{
				FESQLStatement Query;
				Query.Sql = TEXT("SELECT zone,slot,amount FROM stock WHERE zone=0 AND slot<200 ORDER BY slot");
				Session->Read(MoveTemp(Query), MoveTemp(Done));
			});
			if (!Check(Answer.IsSuccess() && Answer.Rows.Num() == 200, TEXT("Project"), Answer)) return false;
			for (int32 Slot = 0; Slot < Answer.Rows.Num(); ++Slot)
			{
				const auto& Row = Answer.Rows[Slot];
				// The preceding single writes touch slot 0 and each batch touches slots 0..15.
				const int32 Initial = (Slot == 0 ? SampleCount : 0) + (Slot < 16 ? SampleCount : 0);
				const int32 Updates = LastDelivery > 0 ? Transfers.Num() + 1 : 0;
				if (!Check(Row.Num() == 3 && Row[0] == FESQLValue::Integer(0) && Row[1] == FESQLValue::Integer(Slot)
					&& Row[2] == FESQLValue::Integer(Initial + Updates), TEXT("Unexpected source row"))) return false;
				FESQLProjectedRow& Item = Out.AddDefaulted_GetRef();
				Item.Table = TEXT("stock");
				Item.Key = FESQLKey({Row[0], Row[1]});
				Item.Values = Row;
				Item.Shown = 7;
			}
			return true;
		}

		bool Deliver(const FESQLProjection& Expected, bool bBaseline)
		{
			if (Sender.IsBaseline() != bBaseline) return false;
			int32 Sent = 0, Received = 0, Fragments = 0;
			TArray<uint8> Chunk, Receipt, Confirmation;
			while (Sender.Pop(Chunk))
			{
				if (!Receiver.Receive(Chunk, [](const FESQLProjection&) { return true; }, Receipt, Confirmation)
					|| !Sender.Acknowledge(Receipt) || (!Confirmation.IsEmpty() && !Sender.Acknowledge(Confirmation))) return false;
				++Fragments;
				Sent += Chunk.Num();
				Received += Receipt.Num() + Confirmation.Num();
			}
			if (!Sender.Idle() || Receiver.Stale() || Sender.Confirmed() != Receiver.Applied()
				|| Receiver.Applied() != (bBaseline ? 1 : Transfers.Num() + 2) || !Fragments || !Received
				|| Receiver.Rows().Num() != Expected.Num()) return false;
			for (int32 I = 0; I < Expected.Num(); ++I)
			{
				const auto& Actual = Receiver.Rows()[I];
				if (!Actual.Table.Equals(Expected[I].Table, ESearchCase::CaseSensitive) || !(Actual.Key == Expected[I].Key)
					|| Actual.Shown != Expected[I].Shown || Actual.Values != Expected[I].Values) return false;
			}
			if (Transfers.IsEmpty())
			{
				const FString Label = bBaseline ? TEXT("baseline") : TEXT("changes_200");
				Report->SetNumberField(Label + TEXT("_guest_bytes"), Sent);
				Report->SetNumberField(Label + TEXT("_ack_bytes"), Received);
				Report->SetNumberField(Label + TEXT("_fragments"), Fragments);
			}
			const double Now = FPlatformTime::Seconds();
			if (!bBaseline)
			{
				const auto Transfer = MakeShared<FJsonObject>();
				Transfer->SetNumberField(TEXT("update"), Transfers.Num() + 1);
				Transfer->SetNumberField(TEXT("interval_seconds"), Now - LastDelivery);
				Transfer->SetNumberField(TEXT("guest_bytes"), Sent);
				Transfer->SetNumberField(TEXT("ack_bytes"), Received);
				Transfer->SetNumberField(TEXT("fragments"), Fragments);
				Transfers.Add(MakeShared<FJsonValueObject>(Transfer));
				if (!Check(Sent + Received < GuestBytesPerSecond, TEXT("200-row guest bandwidth exceeded"))) return false;
			}
			LastDelivery = Now;
			return true;
		}

		bool MeasureStream()
		{
			// Wait a real second after each acknowledgment, without blocking the game thread or catching up in bursts.
			if (LastDelivery > 0 && FPlatformTime::Seconds() - LastDelivery < 1.0) return true;
			FESQLProjection RowsToSend;
			if (LastDelivery == 0)
			{
				Report->SetNumberField(TEXT("guests_measured"), 1);
				return Project(RowsToSend) && Sender.Begin(Profile.Id, RowsToSend) && Deliver(RowsToSend, true);
			}
			const FESQLResult Changed = Await(*Session, [&](FESQLSession::FCallback Done)
			{
				FESQLCommand Command;
				auto& Update = Command.Statements.AddDefaulted_GetRef();
				Update.Sql = TEXT("UPDATE stock SET amount=amount+1 WHERE zone=0 AND slot<200");
				Update.ExpectedChanges = 200;
				Session->Write(MoveTemp(Command), MoveTemp(Done));
			});
			return Check(Changed.IsSuccess() && Changed.Changes == 200, TEXT("Change projection"), Changed)
				&& Project(RowsToSend) && Sender.Publish(RowsToSend) && Deliver(RowsToSend, false);
		}

		bool Finish()
		{
			if (Session)
			{
				const FESQLResult Closed = Session->Close();
				Check(Closed.IsSuccess(), TEXT("Final close"), Closed);
				Session.Reset();
			}
			Report->SetNumberField(TEXT("process_peak_bytes"), FPlatformMemory::GetStats().PeakUsedPhysical);
			Report->SetNumberField(TEXT("completed_frame_reads"), Completed);
			Report->SetStringField(TEXT("failure"), Failure);
			if (!Transfers.IsEmpty()) Report->SetArrayField(TEXT("transfers"), Transfers);
			for (const auto& Pair : Samples) Report->SetArrayField(Pair.Key, Pair.Value);
			FString Json;
			const bool bSaved = FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&Json))
				&& FFileHelper::SaveStringToFile(Json, *(Directory / TEXT("Samples.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			FPlatformMisc::RequestExitWithStatus(false, bSaved && Failure.IsEmpty() ? 0 : 1, TEXT("ESQLBenchmark"));
			return false;
		}

		bool Tick()
		{
			if (Iteration == 0 && !Check(Configure(), TEXT("Invalid fixture"))) return Finish();
			if (Iteration < SampleCount) return RunPair() || Finish();
			if (Frame <= SampleCount || Completed < SampleCount + 10) return RunFrame() || Finish();
			if (Profile.Storage == EESQLStorage::Memory)
			{
				Report->SetNumberField(TEXT("guests_measured"), 0);
				return Finish();
			}
			if (!Check(MeasureStream(), TEXT("Stream round trip"))) return Finish();
			return Transfers.Num() < UpdateCount || Finish();
		}
	};
}

void ESQLProbe::StartBenchmark()
{
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run = MakeShared<Templates::FRun>()](float)
	{
		return Run->Tick();
	}));
}
