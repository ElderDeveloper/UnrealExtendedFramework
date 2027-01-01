// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSession.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "HAL/MemoryBase.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTLS.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

/** Shared by the stress tests of resident rows, the change feed and watchers. */
namespace ESQL::ResidentStress
{
	using FRow = TArray<FESQLValue>;

	/** Read limit in milliseconds. The default of 50 fails a correct read when the machine is busy. */
	inline constexpr int32 NoClock = 600000;

	inline int32 Option(const TCHAR* Name, int32 Default)
	{
		int32 Value = Default;
		FParse::Value(FCommandLine::Get(), Name, Value);
		return Value;
	}
	inline int32 Seed() { return Option(TEXT("ESQLSeed="), 20261223); }
	inline int32 Scale() { return FMath::Clamp(Option(TEXT("ESQLScale="), 1), 1, 1000); }

	inline FESQLValue Int(int64 Value) { return FESQLValue::Integer(Value); }
	inline FESQLKey IntKey(int64 Value) { return FESQLKey({Int(Value)}); }

	/** Storage class and exact bits. FString maps fold case, so text is spelled as code units. */
	inline FString Exact(const FESQLValue& Value)
	{
		const auto Hex = [](const void* Data, int32 Size) { return BytesToHex(static_cast<const uint8*>(Data), Size); };
		switch (Value.Type)
		{
		case EESQLType::Integer: return FString::Printf(TEXT("i%lld;"), Value.IntegerValue);
		case EESQLType::Real: return TEXT("r") + Hex(&Value.RealValue, sizeof(double)) + TEXT(";");
		case EESQLType::Text: return TEXT("t") + Hex(*Value.TextValue, Value.TextValue.Len() * sizeof(TCHAR)) + TEXT(";");
		case EESQLType::Blob: return TEXT("b") + Hex(Value.BlobValue.GetData(), Value.BlobValue.Num()) + TEXT(";");
		default: return TEXT("n;");
		}
	}

	inline FString Exact(const FRow& Row)
	{
		FString Out;
		for (const auto& Value : Row) Out += Exact(Value);
		return Out;
	}

	/** SQLite treats 1 and 1.0 as one key. Written without the plugin's own comparison. */
	inline FString Identity(const FESQLValue& Value)
	{
		if (Value.Type == EESQLType::Real && Value.RealValue >= -9223372036854775808.0 && Value.RealValue < 9223372036854775808.0 &&
			double(int64(Value.RealValue)) == Value.RealValue) return Exact(Int(int64(Value.RealValue)));
		return Exact(Value);
	}

	inline FESQLCommand Command(std::initializer_list<FString> Statements)
	{
		FESQLCommand Result;
		for (const auto& Sql : Statements) Result.Statements.AddDefaulted_GetRef().Sql = Sql;
		return Result;
	}

	/** Update until every accepted request has its answer. */
	inline bool Pump(FESQLSession& Session, TFunctionRef<void()> Between = []{})
	{
		const double Deadline = FPlatformTime::Seconds() + 30;
		do
		{
			Session.Update();
			Between();
			FPlatformProcess::SleepNoStats(0);
		}
		while (Session.NumPending() && FPlatformTime::Seconds() < Deadline);
		return !Session.NumPending();
	}

	/** Counts what the calling thread asks of the allocator. Every pointer still belongs to the real one, so
	 * memory may outlive the scope and other threads may be inside the forwarding calls when it ends. */
	class FCountingMalloc final : public FMalloc
	{
	public:
		static FCountingMalloc& Get()
		{
			static FCountingMalloc* One = new FCountingMalloc;
			return *One;
		}

		int64 Calls = 0, Bytes = 0;

		void Begin()
		{
			Calls = Bytes = 0;
			Thread = FPlatformTLS::GetCurrentThreadId();
			Inner = UE::Private::GMalloc;
			FPlatformAtomics::InterlockedExchangePtr(reinterpret_cast<void**>(&UE::Private::GMalloc), this);
		}
		void End()
		{
			FPlatformAtomics::InterlockedExchangePtr(reinterpret_cast<void**>(&UE::Private::GMalloc), Inner);
			Thread = 0;
		}

		virtual void* Malloc(SIZE_T Count, uint32 Alignment) override { Note(Count); return Inner->Malloc(Count, Alignment); }
		virtual void* TryMalloc(SIZE_T Count, uint32 Alignment) override { Note(Count); return Inner->TryMalloc(Count, Alignment); }
		virtual void* Realloc(void* Original, SIZE_T Count, uint32 Alignment) override { Note(Count); return Inner->Realloc(Original, Count, Alignment); }
		virtual void* TryRealloc(void* Original, SIZE_T Count, uint32 Alignment) override { Note(Count); return Inner->TryRealloc(Original, Count, Alignment); }
		virtual void* MallocZeroed(SIZE_T Count, uint32 Alignment) override { Note(Count); return Inner->MallocZeroed(Count, Alignment); }
		virtual void* TryMallocZeroed(SIZE_T Count, uint32 Alignment) override { Note(Count); return Inner->TryMallocZeroed(Count, Alignment); }
		virtual void Free(void* Original) override { Inner->Free(Original); }
		virtual SIZE_T QuantizeSize(SIZE_T Count, uint32 Alignment) override { return Inner->QuantizeSize(Count, Alignment); }
		virtual bool GetAllocationSize(void* Original, SIZE_T& Size) override { return Inner->GetAllocationSize(Original, Size); }
		virtual void Trim(bool bThreadCaches) override { Inner->Trim(bThreadCaches); }
		virtual void SetupTLSCachesOnCurrentThread() override { Inner->SetupTLSCachesOnCurrentThread(); }
		virtual void MarkTLSCachesAsUsedOnCurrentThread() override { Inner->MarkTLSCachesAsUsedOnCurrentThread(); }
		virtual void MarkTLSCachesAsUnusedOnCurrentThread() override { Inner->MarkTLSCachesAsUnusedOnCurrentThread(); }
		virtual void ClearAndDisableTLSCachesOnCurrentThread() override { Inner->ClearAndDisableTLSCachesOnCurrentThread(); }
		virtual bool IsInternallyThreadSafe() const override { return Inner->IsInternallyThreadSafe(); }
		virtual bool ValidateHeap() override { return Inner->ValidateHeap(); }
		virtual const TCHAR* GetDescriptiveName() override { return Inner->GetDescriptiveName(); }

	private:
		void Note(SIZE_T Count)
		{
			if (FPlatformTLS::GetCurrentThreadId() != Thread) return;
			++Calls;
			Bytes += Count;
		}
		FMalloc* Inner = nullptr;
		uint32 Thread = 0;
	};

	/** What the game thread allocates to publish work that the worker has already finished. */
	struct FPublishCost { int64 Calls = 0, Bytes = 0; };

	inline bool MeasurePublish(FESQLSession& Session, FESQLCommand Edit, FPublishCost& Cost)
	{
		bool bCommitted = false;
		Session.Write(MoveTemp(Edit), [&](FESQLResult Result){ bCommitted = Result.IsSuccess(); });
		const double Deadline = FPlatformTime::Seconds() + 30;
		while (Session.NumPending() && FPlatformTime::Seconds() < Deadline)
		{
			// Only the update that finds the finished group publishes. The earlier ones allocate nothing.
			auto& Counter = FCountingMalloc::Get();
			Counter.Begin();
			Session.Update();
			Counter.End();
			Cost = {Counter.Calls, Counter.Bytes};
			FPlatformProcess::SleepNoStats(0);
		}
		return bCommitted;
	}
}

#endif
