// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "EFBChecks.h"
#include "EFBCodecs.h"
#include "EFBDocument.h"
#include "EFBErrors.h"
#include "EFBJwtDecode.h"
#include "EFBLog.h"
#include "EFBQuery.h"
#include "EFBServiceCore.h"
#include "EFBTags.h"
#include "EFBTypes.h"
#include "EFBValue.h"
#include "EFBTestClock.h"
#include "EFBTestTypes.h"
#include "Platform/EFPlatformProvider.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFBSharedValuesTest, "UnrealExtendedFirebase.Shared.Values",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFBSharedValuesTest::RunTest(const FString&)
{
	const FEFBValue NullA = FEFBValue::MakeNull();
	const FEFBValue NullB;
	TestTrue(TEXT("default value is null"), NullB.IsNull());
	TestTrue(TEXT("null equals null"), NullA == NullB);

	const FEFBValue Map1 = FEFBValue::MakeMap({
		{ TEXT("name"), FEFBValue::MakeString(TEXT("Ada")) },
		{ TEXT("score"), FEFBValue::MakeInt64(9007199254740995LL) },
	});
	const FEFBValue Map2 = Map1.WithMapField(TEXT("level"), FEFBValue::MakeInt64(7));
	FEFBValue Found;
	TestFalse(TEXT("original map was not mutated"), Map1.TryGetField(TEXT("level"), Found));
	TestTrue(TEXT("new map contains added field"), Map2.TryGetField(TEXT("level"), Found) && Found.AsInt64() == 7);
	TestTrue(TEXT("original field preserved"), Map2.TryGetField(TEXT("score"), Found) && Found.AsInt64() == 9007199254740995LL);

	const FEFBValue Map3 = Map2.WithoutMapField(TEXT("level"));
	TestTrue(TEXT("removing field restores equality"), Map1 == Map3);

	const FEFBValue Arr1 = FEFBValue::MakeArray({ FEFBValue::MakeInt64(1) });
	const FEFBValue Arr2 = Arr1.WithArrayItem(FEFBValue::MakeInt64(2));
	TestEqual(TEXT("original array untouched"), Arr1.AsArray().Num(), 1);
	TestEqual(TEXT("new array has item"), Arr2.AsArray().Num(), 2);

	const FEFBValue NanA = FEFBValue::MakeDouble(std::numeric_limits<double>::quiet_NaN());
	const FEFBValue NanB = FEFBValue::MakeDouble(std::numeric_limits<double>::quiet_NaN());
	TestTrue(TEXT("NaN equals NaN for value comparison"), NanA == NanB);

	const FEFBValue InfPos = FEFBValue::MakeDouble(std::numeric_limits<double>::infinity());
	const FEFBValue InfNeg = FEFBValue::MakeDouble(-std::numeric_limits<double>::infinity());
	TestTrue(TEXT("+Inf != -Inf"), InfPos != InfNeg);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFBSharedCodecsTest, "UnrealExtendedFirebase.Shared.Codecs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFBSharedCodecsTest::RunTest(const FString&)
{
	// 1. Firestore value round-trip for every type
	const TArray<uint8> SampleBytes = { 0xDE, 0xAD, 0xBE, 0xEF, 0x01 };
	FEFBTimestamp Ts;
	Ts.Seconds = 1796900000LL;
	Ts.Nanoseconds = 123456789; // Firestore rounds down to microseconds (123456000)

	const FEFBValue Complex = FEFBValue::MakeMap({
		{ TEXT("nullVal"), FEFBValue::MakeNull() },
		{ TEXT("boolVal"), FEFBValue::MakeBool(true) },
		{ TEXT("bigInt"), FEFBValue::MakeInt64(9007199254740999LL) },
		{ TEXT("nanVal"), FEFBValue::MakeDouble(std::numeric_limits<double>::quiet_NaN()) },
		{ TEXT("infVal"), FEFBValue::MakeDouble(std::numeric_limits<double>::infinity()) },
		{ TEXT("negInf"), FEFBValue::MakeDouble(-std::numeric_limits<double>::infinity()) },
		{ TEXT("tsVal"), FEFBValue::MakeTimestamp(Ts) },
		{ TEXT("strVal"), FEFBValue::MakeString(TEXT("hello")) },
		{ TEXT("bytesVal"), FEFBValue::MakeBytes(SampleBytes) },
		{ TEXT("refVal"), FEFBValue::MakeReference(TEXT("projects/p/databases/(default)/documents/a/b")) },
		{ TEXT("geoVal"), FEFBValue::MakeGeoPoint(FEFBGeoPoint{ 41.0082, 28.9784 }) },
		{ TEXT("arrVal"), FEFBValue::MakeArray({ FEFBValue::MakeInt64(1), FEFBValue::MakeString(TEXT("two")) }) },
	});

	const TSharedRef<FJsonObject> FsJson = EFBCodecs::ValueToFirestoreJson(Complex);
	FEFBValue Decoded;
	TestTrue(TEXT("Firestore JSON decodes"), EFBCodecs::FirestoreJsonToValue(FsJson, Decoded));

	FEFBValue Field;
	TestTrue(TEXT("bigInt exact"), Decoded.TryGetField(TEXT("bigInt"), Field) && Field.AsInt64() == 9007199254740999LL);
	TestTrue(TEXT("NaN round-trips"), Decoded.TryGetField(TEXT("nanVal"), Field) && FMath::IsNaN(Field.AsDouble()));
	TestTrue(TEXT("+Inf round-trips"), Decoded.TryGetField(TEXT("infVal"), Field) && !FMath::IsFinite(Field.AsDouble()) && Field.AsDouble() > 0.0);
	TestTrue(TEXT("-Inf round-trips"), Decoded.TryGetField(TEXT("negInf"), Field) && !FMath::IsFinite(Field.AsDouble()) && Field.AsDouble() < 0.0);
	TestTrue(TEXT("timestamp truncated to microseconds"), Decoded.TryGetField(TEXT("tsVal"), Field) && Field.AsTimestamp() == Ts.TruncatedToMicroseconds());
	TestTrue(TEXT("bytes round-trip"), Decoded.TryGetField(TEXT("bytesVal"), Field) && Field.AsBytes() == SampleBytes);

	// Accept numeric integerValue and URL-safe unpadded base64 and non-UTC timestamp offsets on input
	{
		TSharedPtr<FJsonObject> NumIntObj = MakeShared<FJsonObject>();
		NumIntObj->SetNumberField(TEXT("integerValue"), 12345);
		FEFBValue V;
		TestTrue(TEXT("numeric integerValue accepted"), EFBCodecs::FirestoreJsonToValue(NumIntObj, V) && V.AsInt64() == 12345);

		TSharedPtr<FJsonObject> UrlSafeBytes = MakeShared<FJsonObject>();
		UrlSafeBytes->SetStringField(TEXT("bytesValue"), EFBJwtDecode::Base64UrlEncode(SampleBytes.GetData(), SampleBytes.Num()));
		TestTrue(TEXT("unpadded URL-safe base64 accepted"), EFBCodecs::FirestoreJsonToValue(UrlSafeBytes, V) && V.AsBytes() == SampleBytes);

		FEFBTimestamp ParsedOffset;
		TestTrue(TEXT("RFC 3339 with +03:00 offset parses"), FEFBTimestamp::FromRfc3339(TEXT("2026-12-10T15:00:00.123456789+03:00"), ParsedOffset));
		FEFBTimestamp ParsedUtc;
		TestTrue(TEXT("RFC 3339 UTC parses"), FEFBTimestamp::FromRfc3339(TEXT("2026-12-10T12:00:00.123456789Z"), ParsedUtc));
		TestEqual(TEXT("offset normalized to UTC"), ParsedOffset.Seconds, ParsedUtc.Seconds);
		TestEqual(TEXT("nanoseconds preserved"), ParsedOffset.Nanoseconds, 123456789);
	}

	// 2. runQuery array: complete, empty-match, and truncated (§8.3, §11.11)
	{
		FEFBQueryResult QRes;
		TestTrue(TEXT("empty match parses"), EFBCodecs::ParseRunQueryResponse(TEXT("[{\"readTime\":\"2026-12-10T12:00:00Z\"}]"), QRes));
		TestEqual(TEXT("zero docs on empty match"), QRes.Documents.Num(), 0);
		TestFalse(TEXT("truncated runQuery array fails"), EFBCodecs::ParseRunQueryResponse(TEXT("[{\"document\":{\"name\":\"projects/p/databases/(default)/documents/a/1\"}"), QRes));
	}

	// 3. Callable JSON Int64Value wrapping beyond 2^53 (§6.1)
	{
		const FEFBValue Payload = FEFBValue::MakeMap({
			{ TEXT("small"), FEFBValue::MakeInt64(42) },
			{ TEXT("huge"), FEFBValue::MakeInt64(9007199254740999LL) },
		});
		const FString Body = EFBCodecs::BuildCallableRequestBody(Payload);
		TestTrue(TEXT("huge int64 wrapped with protobuf Int64Value"), Body.Contains(TEXT("type.googleapis.com/google.protobuf.Int64Value")));

		FEFBValue ResultVal;
		const FString Reply = TEXT("{\"result\":{\"big\":{\"@type\":\"type.googleapis.com/google.protobuf.Int64Value\",\"value\":\"9007199254740999\"},\"u\":{\"@type\":\"type.googleapis.com/google.protobuf.UInt64Value\",\"value\":\"9007199254741000\"}}}");
		TestTrue(TEXT("callable wrapped int64/uint64 decode"), EFBCodecs::ParseCallableResultBody(Reply, ResultVal));
		TestTrue(TEXT("big int64 decoded"), ResultVal.TryGetField(TEXT("big"), Field) && Field.AsInt64() == 9007199254740999LL);
		TestTrue(TEXT("uint64 decoded"), ResultVal.TryGetField(TEXT("u"), Field) && Field.AsInt64() == 9007199254741000LL);
	}

	// 4. USTRUCT codec (§6.1)
	{
		FEFBTestPlayerProfile Source;
		Source.DisplayName = TEXT("Kemal");
		Source.HighScore = 9007199254740997LL;
		Source.Rating = 4.75;
		Source.bPremium = true;
		Source.Rarity = EEFBTestRarity::Legendary;
		Source.LastLoginUtc = FDateTime(2026, 12, 10, 10, 30, 0);
		Source.RoleTag = EFBTags::FirebaseRoot;
		Source.FeaturedItem = { TEXT("sword_01"), 3 };
		Source.Badges = { TEXT("alpha"), TEXT("founder") };
		Source.Counters.Add(TEXT("wins"), 12);

		TMap<FString, FEFBValue> Fields;
		const FEFBError WriteErr = EFBCodecs::StructToFieldMap(Source, Fields, EEFBFieldNaming::CamelCase);
		TestTrue(TEXT("struct encodes"), WriteErr.IsOk());
		TestTrue(TEXT("camelCase field name"), Fields.Contains(TEXT("displayName")));
		TestFalse(TEXT("transient property skipped"), Fields.Contains(TEXT("transientSecret")));
		TestTrue(TEXT("FDateTime encoded as Timestamp"), Fields[TEXT("lastLoginUtc")].IsTimestamp());
		TestTrue(TEXT("FGameplayTag encoded as String"), Fields[TEXT("roleTag")].IsString() && Fields[TEXT("roleTag")].AsString() == TEXT("Extended.Firebase"));
		TestTrue(TEXT("enum encoded by authored name"), Fields[TEXT("rarity")].AsString() == TEXT("Legendary"));
		TestTrue(TEXT("int64 encoded as Integer"), Fields[TEXT("highScore")].IsInteger() && Fields[TEXT("highScore")].AsInt64() == 9007199254740997LL);

		// Missing field preserves default; unknown enum fails field while filling the rest
		Fields.Remove(TEXT("preservedDefault"));
		FEFBTestPlayerProfile Dest;
		Dest.PreservedDefault = 99;
		TestTrue(TEXT("struct decodes cleanly"), EFBCodecs::FieldMapToStruct(Fields, Dest).IsOk());
		TestEqual(TEXT("displayName restored"), Dest.DisplayName, FString(TEXT("Kemal")));
		TestEqual(TEXT("highScore restored"), Dest.HighScore, 9007199254740997LL);
		TestEqual(TEXT("missing field keeps existing value"), Dest.PreservedDefault, 99);
		TestEqual(TEXT("nested struct restored"), Dest.FeaturedItem.Quantity, 3);
		TestEqual(TEXT("rarity restored"), Dest.Rarity, EEFBTestRarity::Legendary);

		Fields.Add(TEXT("rarity"), FEFBValue::MakeString(TEXT("MythicUnknown")));
		FEFBTestPlayerProfile Partial;
		const FEFBError EnumErr = EFBCodecs::FieldMapToStruct(Fields, Partial);
		TestTrue(TEXT("unknown enum returns InvalidArgument"), EnumErr.HasCode(EFBResultCodes::InvalidArgument));
		TestEqual(TEXT("other fields still populated on unknown enum"), Partial.DisplayName, FString(TEXT("Kemal")));

		// Object pointer rejected
		FEFBTestObjectPointerStruct BadStruct;
		TMap<FString, FEFBValue> BadFields;
		TestTrue(TEXT("UObject pointer rejected"), EFBCodecs::StructToFieldMap(BadStruct, BadFields).HasCode(EFBResultCodes::InvalidArgument));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFBSharedChecksTest, "UnrealExtendedFirebase.Shared.Checks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFBSharedChecksTest::RunTest(const FString&)
{
	// Firestore ids and paths
	TestTrue(TEXT("valid doc path"), EFBChecks::ValidateDocumentPath(TEXT("players/user_1/items/sword")).IsOk());
	TestFalse(TEXT("odd path rejected as doc"), EFBChecks::ValidateDocumentPath(TEXT("players")).IsOk());
	TestFalse(TEXT("dunder id rejected"), EFBChecks::ValidateDocumentId(TEXT("__reserved__")).IsOk());
	TestFalse(TEXT("dot id rejected"), EFBChecks::ValidateDocumentId(TEXT("..")).IsOk());
	TestFalse(TEXT("slash id rejected"), EFBChecks::ValidateDocumentId(TEXT("a/b")).IsOk());
	TestFalse(TEXT("id > 1500 bytes rejected"), EFBChecks::ValidateDocumentId(FString::ChrN(1501, TEXT('a'))).IsOk());
	TestTrue(TEXT("id == 1500 bytes accepted"), EFBChecks::ValidateDocumentId(FString::ChrN(1500, TEXT('a'))).IsOk());

	// Field path quoting (§6.5)
	TestEqual(TEXT("simple path unquoted"), EFBChecks::FormatFieldPath({ TEXT("stats"), TEXT("wins_1") }), FString(TEXT("stats.wins_1")));
	TestEqual(TEXT("special chars backticked and escaped"),
		EFBChecks::FormatFieldPath({ TEXT("a.b"), TEXT("c`d\\e") }),
		FString(TEXT("`a.b`.`c\\`d\\\\e`")));

	// Array inside array & nesting depth > 20
	const FEFBValue NestedArr = FEFBValue::MakeArray({ FEFBValue::MakeArray({ FEFBValue::MakeInt64(1) }) });
	TestFalse(TEXT("array inside array rejected"), EFBChecks::ValidateFirestoreValue(NestedArr).IsOk());

	FEFBValue Deep = FEFBValue::MakeInt64(1);
	for (int32 Depth = 0; Depth < 21; ++Depth)
	{
		Deep = FEFBValue::MakeMap({ { TEXT("k"), Deep } });
	}
	TestFalse(TEXT("nesting > 20 rejected"), EFBChecks::ValidateFirestoreValue(Deep).IsOk());

	// Query cursor & in/not-in caps
	TArray<FEFBValue> ThirtyOne;
	for (int32 i = 0; i < 31; ++i) ThirtyOne.Add(FEFBValue::MakeInt64(i));
	TestFalse(TEXT("in with 31 values rejected"),
		EFBChecks::ValidateFirestoreQuery(FEFBFirestoreQuery::Collection(TEXT("c")).WhereField(TEXT("x"), EEFBFilterOp::In, FEFBValue::MakeArray(ThirtyOne))).IsOk());

	TArray<FEFBValue> Eleven;
	for (int32 i = 0; i < 11; ++i) Eleven.Add(FEFBValue::MakeInt64(i));
	TestFalse(TEXT("not-in with 11 values rejected"),
		EFBChecks::ValidateFirestoreQuery(FEFBFirestoreQuery::Collection(TEXT("c")).WhereField(TEXT("x"), EEFBFilterOp::NotIn, FEFBValue::MakeArray(Eleven))).IsOk());

	TestFalse(TEXT("cursor longer than orderBy rejected"),
		EFBChecks::ValidateFirestoreQuery(FEFBFirestoreQuery::Collection(TEXT("c")).OrderBy(TEXT("a")).StartAt({ FEFBValue::MakeInt64(1), FEFBValue::MakeInt64(2) })).IsOk());

	// Realtime Database keys & shallow conflict
	TestTrue(TEXT("valid RTDB key"), EFBChecks::ValidateDatabaseKey(TEXT("player_123")).IsOk());
	TestFalse(TEXT("RTDB key with dot rejected"), EFBChecks::ValidateDatabaseKey(TEXT("a.b")).IsOk());
	TestFalse(TEXT("RTDB key with $ rejected"), EFBChecks::ValidateDatabaseKey(TEXT("$key")).IsOk());
	TestFalse(TEXT("RTDB key > 768 bytes rejected"), EFBChecks::ValidateDatabaseKey(FString::ChrN(769, TEXT('x'))).IsOk());
	FEFBDatabaseQuery BadDbQuery;
	BadDbQuery.bShallow = true;
	BadDbQuery.LimitToFirst = 5;
	TestFalse(TEXT("shallow combined with limit rejected"), EFBChecks::ValidateDatabaseQuery(BadDbQuery).IsOk());

	// Storage object names & metadata
	TestTrue(TEXT("valid storage path"), EFBChecks::ValidateStorageObjectName(TEXT("saves/u1/slot0.sav")).IsOk());
	TestFalse(TEXT("well-known acme rejected"), EFBChecks::ValidateStorageObjectName(TEXT(".well-known/acme-challenge/tok")).IsOk());
	TestFalse(TEXT("storage wildcard rejected"), EFBChecks::ValidateStorageObjectName(TEXT("a*b")).IsOk());
	TestFalse(TEXT("storage colon rejected"), EFBChecks::ValidateStorageObjectName(TEXT("a:b")).IsOk());
	TestEqual(TEXT("percent encode segment"), EFBChecks::PercentEncodeSegment(TEXT("saves/u1/a b.sav")), FString(TEXT("saves%2Fu1%2Fa%20b%2Esav")));

	// Auth uid, email, custom claims
	TestFalse(TEXT("uid > 128 rejected"), EFBChecks::ValidateUid(FString::ChrN(129, TEXT('u'))).IsOk());
	TestTrue(TEXT("valid email"), EFBChecks::ValidateEmailSyntax(TEXT("player@example.com")).IsOk());
	TestFalse(TEXT("bad email rejected"), EFBChecks::ValidateEmailSyntax(TEXT("not-an-email")).IsOk());
	TestFalse(TEXT("reserved claim rejected"), EFBChecks::ValidateCustomClaimsJson(TEXT("{\"admin\":true,\"sub\":\"x\"}")).IsOk());
	TestTrue(TEXT("valid custom claims accepted"), EFBChecks::ValidateCustomClaimsJson(TEXT("{\"role\":\"mod\"}")).IsOk());

	// Remote Config custom signals & Messaging topics
	TMap<FString, FString> TooManySignals;
	for (int32 i = 0; i < 101; ++i) TooManySignals.Add(FString::Printf(TEXT("k%d"), i), TEXT("v"));
	TestFalse(TEXT("101 custom signals rejected"), EFBChecks::ValidateCustomSignals(TooManySignals).IsOk());
	TestTrue(TEXT("valid topic name"), EFBChecks::ValidateTopicName(TEXT("news_v1-global.en~1%20")).IsOk());
	TestFalse(TEXT("topic with space rejected"), EFBChecks::ValidateTopicName(TEXT("bad topic")).IsOk());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEFBSharedErrorsJwtClockTest, "UnrealExtendedFirebase.Shared.ErrorsJwtAndClock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FEFBSharedErrorsJwtClockTest::RunTest(const FString&)
{
	// Walk the entire error mapping table (§6.2, §16.1)
	const TArray<FEFBErrorMappingEntry> Mappings = EFBErrorMapper::GetAllErrorMappings();
	TestTrue(TEXT("error mapping table is populated"), Mappings.Num() >= 80);
	for (const FEFBErrorMappingEntry& Row : Mappings)
	{
		TestFalse(TEXT("normalized code non-empty"), Row.NormalizedCode.IsEmpty());
		if (Row.bHasNativeCode)
		{
			const FEFBError Err = EFBErrorMapper::FromNativeCode(Row.Service, Row.NativeCode, Row.SourceKey);
			TestEqual(TEXT("native mapping matches table code"), Err.Result.Code, Row.NormalizedCode);
			TestEqual(TEXT("native mapping matches retryable"), Err.IsRetryable(), Row.bRetryable);
		}
	}

	// Auth reason parsing with detail suffix
	FString Reason;
	bool bRetry = false;
	TestEqual(TEXT("EMAIL_EXISTS maps to EmailAlreadyInUse"),
		EFBErrorMapper::MapAuthReason(TEXT("EMAIL_EXISTS : duplicate"), Reason, bRetry), FString(EFBResultCodes::EmailAlreadyInUse));
	TestEqual(TEXT("extracted reason trimmed"), Reason, FString(TEXT("EMAIL_EXISTS")));

	// Callable body status wins over HTTP status (§7.3)
	const FEFBError CallErr = EFBErrorMapper::FromCallableResponse(500, TEXT("{\"error\":{\"status\":\"PERMISSION_DENIED\",\"message\":\"nope\"}}"));
	TestEqual(TEXT("callable body status wins"), CallErr.Result.Code, FString(EFBResultCodes::PermissionDenied));

	// RTDB 401 token expired vs rules denied (§7.1)
	const FEFBError DbExpired = EFBErrorMapper::FromRestResponse(EEFBService::Database, 401, TEXT("{\"error\":\"Auth token is expired\"}"));
	const FEFBError DbDenied = EFBErrorMapper::FromRestResponse(EEFBService::Database, 401, TEXT("{\"error\":\"Permission denied\"}"));
	TestEqual(TEXT("RTDB expired token -> Unauthenticated"), DbExpired.Result.Code, FString(EFBResultCodes::Unauthenticated));
	TestEqual(TEXT("RTDB rules denied -> PermissionDenied"), DbDenied.Result.Code, FString(EFBResultCodes::PermissionDenied));

	// Platform code translation (§6.2)
	TestEqual(TEXT("NotFound translates to EFPlatformResultCodes::NotFound"),
		EFBErrorMapper::ToPlatformResult(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::NotFound, TEXT("missing"))).Code,
		FString(EFPlatformResultCodes::NotFound));
	TestEqual(TEXT("Unauthenticated translates to NotSignedIn"),
		EFBErrorMapper::ToPlatformResult(FEFBError::Make(EEFBService::Firestore, EFBResultCodes::Unauthenticated, TEXT("auth"))).Code,
		FString(EFPlatformResultCodes::NotSignedIn));

	// Unverified JWT decode
	const FString Header = EFBJwtDecode::Base64UrlEncodeString(TEXT("{\"alg\":\"RS256\",\"kid\":\"k1\",\"typ\":\"JWT\"}"));
	const FString Payload = EFBJwtDecode::Base64UrlEncodeString(TEXT("{\"iss\":\"https://securetoken.google.com/myproj\",\"aud\":\"myproj\",\"sub\":\"u123\",\"iat\":1000,\"exp\":4600,\"auth_time\":999,\"firebase\":{\"sign_in_provider\":\"anonymous\"},\"role\":\"vip\"}"));
	const FString FakeJwt = Header + TEXT(".") + Payload + TEXT(".AAAA");
	FEFBDecodedJwt Decoded;
	TestTrue(TEXT("JWT decodes"), EFBJwtDecode::DecodeUnverified(FakeJwt, Decoded));
	TestEqual(TEXT("alg"), Decoded.Algorithm, FString(TEXT("RS256")));
	TestEqual(TEXT("kid"), Decoded.KeyId, FString(TEXT("k1")));
	TestEqual(TEXT("sub"), Decoded.Subject, FString(TEXT("u123")));
	TestEqual(TEXT("provider"), Decoded.SignInProvider, FString(TEXT("anonymous")));
	TestTrue(TEXT("custom claim extracted"), Decoded.CustomClaimsJson.Contains(TEXT("vip")));

	// Unsigned RFC 7519 JWT with empty 3rd segment (trailing dot, as emitted by Firebase Auth Emulator)
	const FString UnsignedHeader = EFBJwtDecode::Base64UrlEncodeString(TEXT("{\"alg\":\"none\",\"typ\":\"JWT\"}"));
	const FString UnsignedJwt = UnsignedHeader + TEXT(".") + Payload + TEXT(".");
	FEFBDecodedJwt UnsignedDecoded;
	TestTrue(TEXT("unsigned trailing-dot JWT decodes"), EFBJwtDecode::DecodeUnverified(UnsignedJwt, UnsignedDecoded));
	TestEqual(TEXT("unsigned alg"), UnsignedDecoded.Algorithm, FString(TEXT("none")));
	TestEqual(TEXT("unsigned sub"), UnsignedDecoded.Subject, FString(TEXT("u123")));
	TestEqual(TEXT("unsigned signature bytes empty"), UnsignedDecoded.SignatureBytes.Num(), 0);
	TestFalse(TEXT("4-segment JWT rejected"), EFBJwtDecode::DecodeUnverified(UnsignedJwt + TEXT("extra."), UnsignedDecoded));

	// Injected clock + circuit breaker (§11.10, §11.12)
	const TSharedRef<FEFBTestClock> TestClock = MakeShared<FEFBTestClock>();
	FEFBServerClock ServerClock(TestClock);
	TestTrue(TEXT("HTTP Date updates server offset"), ServerClock.UpdateFromHttpDateHeader(TEXT("Thu, 10 Dec 2026 12:02:00 GMT")));
	TestEqual(TEXT("server clock ahead by 120s"), FMath::RoundToInt64(ServerClock.GetOffsetSeconds()), static_cast<int64>(120));

	FEFBCircuitBreaker Breaker(3, 30.0, TestClock);
	TestTrue(TEXT("initially closed"), Breaker.AllowRequest());
	Breaker.RecordFailure(true);
	Breaker.RecordFailure(true);
	TestFalse(TEXT("still closed after 2"), Breaker.IsOpen());
	Breaker.RecordFailure(true);
	TestTrue(TEXT("opens on 3rd failure"), Breaker.IsOpen());
	TestFalse(TEXT("refuses requests while open"), Breaker.AllowRequest());
	TestClock->AdvanceSeconds(31.0);
	TestTrue(TEXT("allows single probe after cooldown"), Breaker.AllowRequest());
	TestFalse(TEXT("blocks second concurrent request during probe"), Breaker.AllowRequest());
	Breaker.RecordSuccess();
	TestFalse(TEXT("probe success closes breaker"), Breaker.IsOpen());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
