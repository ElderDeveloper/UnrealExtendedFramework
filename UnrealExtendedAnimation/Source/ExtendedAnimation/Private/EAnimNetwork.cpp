// Copyright Moon Punch Games. All Rights Reserved.

#include "EAnimProviders.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace EAnimWire
{
	// Only authored, already loaded names are admissible. Incoming data never interns arbitrary names.
	static bool Name(FArchive& Ar, FName& Key)
	{
		const bool Loading = Ar.IsLoading();
		const FString Text = Loading ? FString() : Key.ToString();
		const FTCHARToUTF8 Encoded(*Text);
		if (Encoded.Length() > 192) return false;
		uint8 Length = uint8(Encoded.Length());
		Ar << Length;
		if (Ar.IsError() || !Length || Length > 192) return false;
		ANSICHAR Buffer[193] = {};
		if (!Loading) FMemory::Memcpy(Buffer,Encoded.Get(),Length);
		Ar.Serialize(Buffer,Length);
		if (Ar.IsError()) return false;
		if (Loading)
		{
			const FString Decoded(UTF8_TO_TCHAR(Buffer));
			Key = FName(*Decoded,FNAME_Find);
			const FTCHARToUTF8 Roundtrip(*Decoded);
			if ((Key.IsNone() && Decoded != TEXT("None")) || Roundtrip.Length() != Length ||
				FMemory::Memcmp(Buffer,Roundtrip.Get(),Length)) return false;
		}
		return true;
	}

	static bool Transform(FArchive& Ar, FTransform& Value)
	{
		auto T = Value.GetTranslation();
		auto Q = Value.GetRotation();
		auto S = Value.GetScale3D();
		Ar << T.X << T.Y << T.Z << Q.X << Q.Y << Q.Z << Q.W << S.X << S.Y << S.Z;
		if (Ar.IsError() || T.ContainsNaN() || Q.ContainsNaN() || !Q.IsNormalized() || S.ContainsNaN()) return false;
		if (Ar.IsLoading()) Value = FTransform(Q,T,S);
		return true;
	}

	static bool Transfer(FArchive& Ar, FEAnimSnapshot& S)
	{
		Ar << S.Version;
		if (Ar.IsError() || S.Version != FEAnimSnapshot::Schema) return false;
		Ar << S.Entity << S.Life << S.Serial << S.Revision << S.Time << S.Rate << S.Beat << S.AcknowledgedInput;
		uint8 Flags = uint8(S.bTerminal) | (uint8(S.bCommitted)<<1) | (uint8(S.Travel.IsSet())<<2);
		Ar << Flags;
		if (Ar.IsError() || Flags > 7 || !Name(Ar,S.Giver) || !Name(Ar,S.Recipient) || !Name(Ar,S.Branch)) return false;
		S.bTerminal = !!(Flags&1);
		S.bCommitted = !!(Flags&2);
		S.Owner = S.bCommitted ? S.Recipient : S.Giver;
		if (Flags&4)
		{
			if (Ar.IsLoading()) S.Travel = FTransform::Identity;
			if (!Transform(Ar,*S.Travel)) return false;
		}
		auto Group = [&](TArray<FName> Keys, auto&& Visit)
		{
			Keys.Sort(FNameLexicalLess());
			uint8 Count = uint8(Keys.Num());
			Ar << Count;
			if (Ar.IsError() || Count > 64) return false;
			if (Ar.IsLoading()) Keys.SetNum(Count);
			for (int32 I = 0; I < Count; ++I)
			{
				if (!Name(Ar,Keys[I]) || Keys[I].IsNone() ||
					(I && !Keys[I-1].LexicalLess(Keys[I])) || !Visit(Keys[I])) return false;
			}
			return true;
		};
		TArray<FName> Members,Targets;
		S.Members.GetKeys(Members);
		S.Targets.GetKeys(Targets);
		return Group(MoveTemp(Members),[&](FName K){ Ar << S.Members.FindOrAdd(K); return !Ar.IsError(); }) &&
			Group(MoveTemp(Targets),[&](FName K){ return Transform(Ar,S.Targets.FindOrAdd(K,FTransform::Identity)); }) &&
			Group(S.Windows.Array(),[&](FName K){ S.Windows.Add(K); return true; });
	}
}

bool FEAnimSnapshot::Encode(TArray<uint8>& Out) const
{
	Out.Reset();
	if (FEAnimScene().Apply(*this,true) != EEAnimDelivery::Accepted) return false;
	FEAnimSnapshot Copy = *this;
	FMemoryWriter Writer(Out,true);
	if (EAnimWire::Transfer(Writer,Copy) && !Writer.IsError()) return true;
	Out.Reset();
	return false;
}

bool FEAnimSnapshot::Decode(TConstArrayView<uint8> Data, FEAnimSnapshot& Out)
{
	if (Data.IsEmpty() || Data.Num() > 65536) return false;
	TArray<uint8> Bytes(Data.GetData(),Data.Num());
	FMemoryReader Reader(Bytes,true);
	FEAnimSnapshot Candidate;
	if (!EAnimWire::Transfer(Reader,Candidate) || Reader.IsError() || !Reader.AtEnd() ||
		FEAnimScene().Apply(Candidate,true) != EEAnimDelivery::Accepted) return false;
	Out = MoveTemp(Candidate);
	return true;
}

bool FEAnimNetworkTrial::Run(const UEAnimMotionProgram& Program, FName From, FName To, FString& Report)
{
	struct FPacket { int32 Arrival; bool Baseline; TArray<uint8> Data; };
	FEAnimReplica Replicas[3];
	const FGuid Id(1,2,3,4);
	Report.Reset();
	int32 Bytes = 0, Lost = 0, Repaired = 0, Duplicates = 0, MaxLag = 0, Corrections = 0;
	int32 Generation = 0;
	for (int32 Cut : {449,450,451})
	{
		++Generation;
		TMap<FName,FGuid> Members;
		for (const auto& Role : Program.Roles) Members.Add(Role.Id,FGuid(9,Generation,3,Members.Num()+1));
		FEAnimScene Host;
		if (!Host.Begin(Program,Members,Id,Generation,1,From,To,.45).bSuccess) return false;
		TArray<FPacket> Queue;
		int32 Transfers = 0;
		for (int32 Frame = 0; Frame <= 9; ++Frame)
		{
			const int32 Now = Frame == 9 ? Cut : Frame*50;
			if (Frame == 2) Host.Snapshot.Windows.Add(From);
			if (Frame == 6) Host.Snapshot.Windows.Reset();
			if (Frame && Host.AdvanceTo(Now/1000.,Frame == 9)) ++Transfers;
			Host.Snapshot.Travel = FTransform(FVector(FMath::Min(5,Frame),0,0));
			Host.Snapshot.AcknowledgedInput = Frame;
			TArray<uint8> Data;
			if (!Host.Snapshot.Encode(Data)) return false;
			Bytes += Data.Num()*3;
			if (Frame == 3 || Frame == 7) { Lost += 3; continue; }
			Queue.Add({Now + (Frame == 4 ? 140 : 35),Frame == 0 || Frame == 5 || Frame == 9,Data});
			if (Frame == 1 || Frame == 9) Queue.Add({Now+60,Frame == 9,Data});
		}
		Queue.Sort([](const auto& A, const auto& B){return A.Arrival < B.Arrival;});
		if (Transfers != int32(Cut > 450)) return false;
		for (int32 Viewer = 0; Viewer < 3; ++Viewer)
		{
			auto& Client = Replicas[Viewer];
			FTransform Actual = FTransform::Identity;
			int32 Terminal = 0, ObservedTransfers = 0;
			for (const auto& Packet : Queue)
			{
				if (Viewer == 2 && Packet.Arrival < 240) continue;
				FEAnimSnapshot S;
				if (!FEAnimSnapshot::Decode(Packet.Data,S)) return false;
				const int32 Before = Corrections;
				const auto Result = Client.Receive(S,Packet.Baseline,Actual,[&](const FTransform& Value)
				{
					Actual = Value;
					++Corrections;
				});
				if (Result != EEAnimDelivery::Accepted)
				{
					if (Before != Corrections || Result == EEAnimDelivery::Invalid) return false;
					if (Result == EEAnimDelivery::NeedBaseline) ++Repaired; else ++Duplicates;
					continue;
				}
				if (Viewer == 0 && S.Revision == 3)
				{
					Actual = FTransform(FVector(12,0,0));
					if (!Client.Predict(4,Actual)) return false;
				}
				if (S.bTerminal)
				{
					++Terminal;
					if (S.bCommitted) ++ObservedTransfers;
					MaxLag = FMath::Max(MaxLag,Packet.Arrival-Cut);
				}
			}
			const auto& Last = Client.Get();
			if (Terminal != 1 || ObservedTransfers != Transfers || Last.Owner != Host.Snapshot.Owner ||
				Last.Life != Generation || !Last.Windows.IsEmpty() || !Actual.Equals(*Host.Snapshot.Travel) || Client.Pending()) return false;
		}
		Report += FString::Printf(TEXT("cut=%d owner=%s transfers=%d viewers=3 "),Cut,*Host.Snapshot.Owner.ToString(),Transfers);
	}
	Report += FString::Printf(TEXT("source_bytes=%d lost=%d gaps=%d stale=%d corrections=%d convergence_ms=%d"),
		Bytes,Lost,Repaired,Duplicates,Corrections,MaxLag);
	return Repaired > 0 && Duplicates > 0 && MaxLag < 100;
}
