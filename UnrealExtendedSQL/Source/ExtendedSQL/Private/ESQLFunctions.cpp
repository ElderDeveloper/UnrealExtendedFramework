// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLFunctions.h"
#include "ESQLFunctionsInternal.h"
#include "ESQLFormat.h"
#include "IncludeSQLite.h"
#include "Misc/ScopeRWLock.h"
#include <cstring>

namespace ESQL::Functions
{
	using FCalculation = TSharedPtr<const ESQLFunctions::FCall, ESPMode::ThreadSafe>;
	static TMap<FString, FCalculation>& Registry()
	{
		static TMap<FString, FCalculation> Entries;
		return Entries;
	}

	static FRWLock RegistryLock;

	struct FConnectionState
	{
		int64 ClockUs = 0;
		const TSet<FString>* Allowed = nullptr;
	};

	static FConnectionState* FindState(sqlite3* Db)
	{
		return static_cast<FConnectionState*>(sqlite3_get_clientdata(Db, "esql_gameplay"));
	}

	void SetClock(sqlite3* Db, int64 Microseconds)
	{
		if (FConnectionState* State = FindState(Db)) State->ClockUs = Microseconds;
	}

	void SetCalculations(sqlite3* Db, const TSet<FString>* Allowed)
	{
		if (FConnectionState* State = FindState(Db)) State->Allowed = Allowed;
	}

	static void ClockUs(sqlite3_context* Context, int, sqlite3_value**)
	{
		sqlite3_result_int64(Context, static_cast<FConnectionState*>(sqlite3_user_data(Context))->ClockUs);
	}

	static void Seconds(sqlite3_context* Context, int, sqlite3_value**)
	{
		// Keep division here. Fast-math's rounded reciprocal can lose the last digit.
		const volatile double Million = 1000000.0;
		sqlite3_result_double(Context, static_cast<FConnectionState*>(sqlite3_user_data(Context))->ClockUs / Million);
	}

	static bool Argument(sqlite3_value* Arg, FString& Out)
	{
		if (sqlite3_value_type(Arg) != SQLITE_TEXT) return false;
		const char* Data = reinterpret_cast<const char*>(sqlite3_value_text(Arg));
		const int Size = sqlite3_value_bytes(Arg);
		if (!Data || Size > 1024 * 1024 || std::memchr(Data, 0, Size)) return false;
		const FUTF8ToTCHAR Converted(Data, Size);
		Out = FString(Converted.Length(), Converted.Get());
		return true;
	}

	static void Invoke(sqlite3_context* Context, int, sqlite3_value** Args)
	{
		FString Key, Known, Given;
		const TSet<FString>* Allowed = static_cast<FConnectionState*>(sqlite3_user_data(Context))->Allowed;
		if (!Argument(Args[0], Key) || !Format::ValidName(Key) || (Allowed && !Allowed->Contains(Key)) ||
			!Argument(Args[1], Known) || !Argument(Args[2], Given))
		{
			sqlite3_result_error(Context, "Invalid calculation arguments", -1);
			return;
		}
		FCalculation Call;
		{
			FReadScopeLock Lock(RegistryLock);
			Call = Registry().FindRef(Key);
		}
		if (!Call)
		{
			sqlite3_result_error(Context, "Unregistered calculation", -1);
			return;
		}
		const FESQLValue Out = (*Call)(Known, Given);
		switch (Out.Type)
		{
		case EESQLType::Null: sqlite3_result_null(Context); return;
		case EESQLType::Integer: sqlite3_result_int64(Context, Out.IntegerValue); return;
		case EESQLType::Real:
			if (FMath::IsFinite(Out.RealValue)) { sqlite3_result_double(Context, Out.RealValue); return; }
			break;
		case EESQLType::Text:
			if (Out.TextValue.Len() == FCString::Strlen(*Out.TextValue))
			{
				const FTCHARToUTF8 Text(*Out.TextValue);
				sqlite3_result_text(Context, Text.Get(), Text.Length(), SQLITE_TRANSIENT);
				return;
			}
			break;
		default: break;
		}
		sqlite3_result_error(Context, "Invalid calculation result", -1);
	}

	bool Install(sqlite3* Db)
	{
		auto* State = FindState(Db);
		if (!State)
		{
			State = new FConnectionState;
			if (sqlite3_set_clientdata(Db, "esql_gameplay", State, [](void* Data){ delete static_cast<FConnectionState*>(Data); }) != SQLITE_OK)
				return false;
		}
		const int Flags = SQLITE_UTF8 | SQLITE_DIRECTONLY;
		return sqlite3_create_function_v2(Db, "esql_now", 0, Flags, State, Seconds, nullptr, nullptr, nullptr) == SQLITE_OK
			&& sqlite3_create_function_v2(Db, "esql_now_us", 0, Flags, State, ClockUs, nullptr, nullptr, nullptr) == SQLITE_OK
			&& sqlite3_create_function_v2(Db, "esql_call", 3, Flags | SQLITE_DETERMINISTIC, State, Invoke, nullptr, nullptr, nullptr) == SQLITE_OK;
	}

	// SQLite has already parsed the statement. Only inspect function names and
	// their first argument. Skip SQL comments and preserve each quoted token.
	static FString Token(const TCHAR*& P)
	{
		for (;;)
		{
			while (FChar::IsWhitespace(*P)) ++P;
			if (P[0] == '-' && P[1] == '-') { while (*P && *P != '\n') ++P; }
			else if (P[0] == '/' && P[1] == '*')
			{
				P += 2;
				while (*P && !(P[0] == '*' && P[1] == '/')) ++P;
				if (*P) P += 2;
			}
			else break;
		}
		if (!*P) return {};
		const TCHAR* First = P++;
		if (*First == '\'' || *First == '"' || *First == 96 || *First == '[')
		{
			const TCHAR End = *First == '[' ? ']' : *First;
			while (*P)
			{
				if (*P++ != End) continue;
				if (*P != End || End == ']') break;
				++P;
			}
		}
		else if (FChar::IsAlnum(*First) || *First == '_')
			while (FChar::IsAlnum(*P) || *P == '_') ++P;
		return FString(static_cast<int32>(P - First), First);
	}

	FESQLResult Validate(const FString& Sql, const TSet<FString>& Declared, TSet<FString>& Allowed)
	{
		const TCHAR* P = *Sql;
		bool Found = false;
		while (*P)
		{
			FString Part = Token(P);
			if (Part.Len() >= 2 && (Part[0] == '"' || Part[0] == 96 || Part[0] == '[')) Part = Part.Mid(1, Part.Len() - 2);
			if (!Part.Equals(TEXT("esql_call"), ESearchCase::IgnoreCase)) continue;
			const TCHAR* Next = P;
			if (Token(Next) != TEXT("(")) continue;
			Found = true;
			const FString Arg = Token(Next);
			if (Arg.StartsWith(TEXT("'")) && Arg.Len() >= 2 && Token(Next) == TEXT(","))
			{
				const FString Key = Arg.Mid(1, Arg.Len() - 2);
				if (!Format::ValidName(Key) || (!Declared.IsEmpty() && !Declared.Contains(Key)))
					return FESQLResult::Error(EESQLStatus::InvalidProfile, TEXT("Unexpected calculation ID: ") + Key);
				Allowed.Add(Key);
			}
			else if (Declared.IsEmpty())
				return FESQLResult::Error(EESQLStatus::InvalidProfile, TEXT("Dynamic esql_call requires a calculations list."));
		}
		if (!Found) return FESQLResult::Error(EESQLStatus::InvalidProfile, TEXT("Use esql_call directly in the contract."));
		FReadScopeLock Lock(RegistryLock);
		for (const FString& Key : Allowed)
			if (!Registry().Contains(Key)) return FESQLResult::Error(EESQLStatus::InvalidProfile, TEXT("Unregistered calculation: ") + Key);
		return {};
	}
}

namespace ESQLFunctions
{
	bool Register(const FString& Name, FCall Calculation)
	{
		using namespace ESQL::Functions;
		if (!ESQL::Format::ValidName(Name) || !Calculation) return false;
		FWriteScopeLock Lock(RegistryLock);
		if (Registry().Contains(Name)) return false;
		Registry().Add(Name, MakeShared<FCall, ESPMode::ThreadSafe>(MoveTemp(Calculation)));
		return true;
	}

	bool Unregister(const FString& Name)
	{
		FWriteScopeLock Lock(ESQL::Functions::RegistryLock);
		return ESQL::Functions::Registry().Remove(Name) == 1;
	}
}
