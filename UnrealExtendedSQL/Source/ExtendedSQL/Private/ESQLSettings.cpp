// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSettings.h"

#include "ESQLSubsystem.h"

namespace ESQL::Settings
{
	static bool Valid(const FString& Key, const FESQLValue* Value)
	{
		if (Key.IsEmpty() || Key.Len() != FCString::Strlen(*Key)) return false;
		return !Value || Value->Type == EESQLType::Text || Value->Type == EESQLType::Integer ||
			(Value->Type == EESQLType::Real && FMath::IsFinite(Value->RealValue));
	}

	static bool Ready(const FESQLSession& Session)
	{
		const auto* Fields = Session.ResidentColumns(TEXT("sql_config"));
		return Fields && Fields->Num() == 3 && (*Fields)[0].Equals(TEXT("key")) &&
			(*Fields)[1].Equals(TEXT("value")) && (*Fields)[2].Equals(TEXT("default_value"));
	}
}

FString UESQLSettings::Schema()
{
	return TEXT("CREATE TABLE sql_config(key TEXT PRIMARY KEY CHECK(length(key)>0), value ANY NOT NULL, ")
		TEXT("default_value ANY NOT NULL CHECK(typeof(default_value) IN ('integer','real','text') ")
		TEXT("AND typeof(value)=typeof(default_value))) STRICT;");
}

FESQLResult UESQLSettings::Defaults(const TMap<FString, FESQLValue>& Values, FESQLCommand& Out)
{
	Out = {};
	if (Values.IsEmpty()) return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("No SQL config defaults supplied."));
	for (const auto& Pair : Values)
		if (!ESQL::Settings::Valid(Pair.Key, &Pair.Value))
			return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid config key or value."));
	Out.DebugName = TEXT("config_defaults");
	// Bind a small group of rows per statement. A type change requires an explicit migration.
	int32 Index = 0;
	for (const auto& Pair : Values)
	{
		if (Index == 0)
		{
			auto& Insert = Out.Statements.AddDefaulted_GetRef();
			Insert.Sql = TEXT("INSERT INTO main.sql_config(key,value,default_value) VALUES ");
			Insert.ExpectedChanges = 0;
			Insert.RefusalReason = TEXT("Config type mismatch.");
		}
		auto& Step = Out.Statements.Last();
		const FString Suffix = FString::FromInt(Index);
		Step.Sql += FString::Printf(TEXT("%s(:k%s,:v%s,:v%s)"), Index ? TEXT(",") : TEXT(""), *Suffix, *Suffix, *Suffix);
		Step.Parameters.Add(TEXT("k") + Suffix, FESQLValue::Text(Pair.Key));
		Step.Parameters.Add(TEXT("v") + Suffix, Pair.Value);
		++Step.ExpectedChanges;
		Index = (Index + 1) % 32;
	}
	for (auto& Step : Out.Statements)
		Step.Sql += TEXT(" ON CONFLICT(key) DO UPDATE SET value=CASE WHEN value IS default_value THEN excluded.value ELSE value END,")
			TEXT("default_value=excluded.default_value WHERE typeof(default_value)=typeof(excluded.default_value)");
	return {};
}

FESQLResult UESQLSettings::Change(const FString& Key, const FESQLValue* Value, FESQLCommand& Out)
{
	Out = {};
	if (!ESQL::Settings::Valid(Key, Value))
		return FESQLResult::Error(EESQLStatus::InvalidArgument, TEXT("Invalid config key or value."));
	Out.DebugName = Value ? TEXT("config_set") : TEXT("config_reset");
	auto& Step = Out.Statements.AddDefaulted_GetRef();
	Step.Sql = Value ? TEXT("UPDATE main.sql_config SET value=:v WHERE key=:k AND typeof(default_value)=typeof(:v)")
		: TEXT("UPDATE main.sql_config SET value=default_value WHERE key=:k");
	Step.Parameters.Add(TEXT("k"), FESQLValue::Text(Key));
	if (Value) Step.Parameters.Add(TEXT("v"), *Value);
	Step.ExpectedChanges = 1;
	Step.RefusalReason = TEXT("Unknown setting or incompatible type.");
	return {};
}

bool UESQLSettings::Lookup(const FESQLSession& Session, const FString& Key, FESQLValue& Out, bool bDefault)
{
	Out = {};
	if (!ESQL::Settings::Ready(Session)) return false;
	const auto* Row = Session.FindRow(TEXT("sql_config"), FESQLKey({ FESQLValue::Text(Key) }));
	if (!Row) return false;
	Out = (*Row)[bDefault ? 2 : 1];
	return true;
}

TMap<FString, FESQLValue> UESQLSettings::ByPrefix(const FESQLSession& Session, const FString& Prefix)
{
	TMap<FString, FESQLValue> Result;
	if (!ESQL::Settings::Ready(Session)) return Result;
	const auto Cut = Session.PinResidents({ TEXT("sql_config") });
	if (Cut)
	{
		const auto Table = Cut->Pinned.FindRef(TEXT("sql_config"));
		if (Table)
			for (const auto& Bucket : Table->Buckets)
				if (Bucket)
					for (const auto& Pair : *Bucket)
						// No Unreal string starts with an empty one, but an empty prefix means every setting.
						if (Prefix.IsEmpty() || Pair.Value[0].TextValue.StartsWith(Prefix, ESearchCase::CaseSensitive))
							Result.Add(Pair.Value[0].TextValue, Pair.Value[1]);
	}
	return Result;
}

bool UESQLSettings::GetSQLConfig(UObject* WorldContextObject, const FString& ProfileId, const FString& Key, FESQLValue& Value, bool bDefault)
{
	Value = {};
	const auto Active = UESQLSubsystem::FindOpenSession(WorldContextObject, ProfileId);
	return Active && Lookup(*Active, Key, Value, bDefault);
}

TMap<FString, FESQLValue> UESQLSettings::GetSQLConfigByPrefix(UObject* WorldContextObject, const FString& ProfileId, const FString& Prefix)
{
	const auto Active = UESQLSubsystem::FindOpenSession(WorldContextObject, ProfileId);
	return Active ? ByPrefix(*Active, Prefix) : TMap<FString, FESQLValue>();
}

bool UESQLSettings::GetSQLConfigBool(UObject* WorldContextObject, const FString& ProfileId, const FString& Key, bool Fallback)
{
	const int64 V = GetSQLConfigInteger(WorldContextObject, ProfileId, Key, -1);
	return V == 0 || V == 1 ? V == 1 : Fallback;
}

int64 UESQLSettings::GetSQLConfigInteger(UObject* WorldContextObject, const FString& ProfileId, const FString& Key, int64 Fallback)
{
	FESQLValue V;
	return GetSQLConfig(WorldContextObject, ProfileId, Key, V) && V.Type == EESQLType::Integer ? V.IntegerValue : Fallback;
}

double UESQLSettings::GetSQLConfigFloat(UObject* WorldContextObject, const FString& ProfileId, const FString& Key, double Fallback)
{
	FESQLValue V;
	return GetSQLConfig(WorldContextObject, ProfileId, Key, V) && V.Type == EESQLType::Real ? V.RealValue : Fallback;
}

FString UESQLSettings::GetSQLConfigString(UObject* WorldContextObject, const FString& ProfileId, const FString& Key, const FString& Fallback)
{
	FESQLValue V;
	return GetSQLConfig(WorldContextObject, ProfileId, Key, V) && V.Type == EESQLType::Text ? V.TextValue : Fallback;
}
