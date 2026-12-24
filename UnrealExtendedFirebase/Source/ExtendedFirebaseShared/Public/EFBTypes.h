// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include <atomic>
#include "EFBTypes.generated.h"

/** Back end configured per target in UEFBBuildSettings (§4.3, §5.3). */
UENUM(BlueprintType)
enum class EEFBBackendMode : uint8
{
	/** Native on Android and iOS; REST in the editor and on Win64, macOS and Linux. */
	Auto,
	/** Official Firebase C++ SDK (development only on desktop). */
	Native,
	/** SDK-free REST back end on ExtendedFirebaseRest. */
	Rest
};

/** Back end currently active at run time (§4.3). */
UENUM(BlueprintType)
enum class EEFBActiveBackend : uint8
{
	None,
	Native,
	Rest,
	Fake
};

/** Logical Firebase service identifier used in errors, tracing and circuit breakers. */
UENUM(BlueprintType)
enum class EEFBService : uint8
{
	App,
	Auth,
	Firestore,
	Database,
	Storage,
	Functions,
	RemoteConfig,
	AppCheck,
	Analytics,
	Messaging,
	Installations,
	Crashlytics,
	Admin
};

/** Whether a failed write may have reached and modified the server (§11.8). */
UENUM(BlueprintType)
enum class EEFBWriteOutcome : uint8
{
	/** Request was never sent, or the server explicitly refused it. */
	NotApplied,
	/** Connection dropped or timed out after sending (or 499/504); read back before retrying non-idempotent writes. */
	Unknown,
	/** Confirmed applied (including an idempotent repeat that found the write already done). */
	Applied
};

/** Where Firestore reads come from (§8.3). */
UENUM(BlueprintType)
enum class EEFBGetSource : uint8
{
	Default,
	Server,
	Cache
};

/** How Firestore reads expose unresolved local server timestamps (§8.3). */
UENUM(BlueprintType)
enum class EEFBServerTimestampBehavior : uint8
{
	Estimate,
	Previous,
	None
};

/** Field naming strategy when converting USTRUCTs to Firestore documents (§4.7, §6.1). */
UENUM(BlueprintType)
enum class EEFBFieldNaming : uint8
{
	AsAuthored,
	CamelCase
};

UENUM(BlueprintType)
enum class EEFBLeaderboardSortOrder : uint8
{
	Descending,
	Ascending
};

UENUM(BlueprintType)
enum class EEFBLeaderboardUpdateRule : uint8
{
	KeepBest,
	Latest
};

UENUM(BlueprintType)
enum class EEFBLeaderboardWritePath : uint8
{
	Direct,
	Callable
};

UENUM(BlueprintType)
enum class EEFBAuthStateReason : uint8
{
	Requested,
	NewSignIn,
	RestoredSession,
	Linked,
	SessionExpired,
	UserDisabled,
	UserDeleted,
	AccountChanged,
	TokensRevoked,
	Unknown
};

UENUM(BlueprintType)
enum class EEFBAdminCredentialSource : uint8
{
	Auto,
	CommandLine,
	EnvironmentJson,
	EnvironmentFile,
	MetadataServer,
	CredentialStore,
	Emulator
};

UENUM(BlueprintType)
enum class EEFBAppCheckProviderType : uint8
{
	None,
	Debug,
	Custom,
	PlayIntegrity,
	AppAttest,
	DeviceCheck
};

UENUM(BlueprintType)
enum class EEFBValueSource : uint8
{
	Static,
	Default,
	Remote
};

UENUM(BlueprintType)
enum class EEFBCredentialKind : uint8
{
	None,
	CustomToken,
	IdpToken,
	PlayGamesAuthCode,
	GameCenter,
	EmailPassword
};

/** Public Firebase app options for one environment (configuration, never secrets, §14, §15.2). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBAppOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	FString ProjectId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	FString AppId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	FString ApiKey;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	FString DatabaseUrl;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	FString StorageBucket;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	FString MessagingSenderId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	FString MeasurementId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	FString ProjectNumber;

	bool IsConfigured() const { return !ProjectId.IsEmpty(); }
};

/** Latitude/longitude pair for Firestore GeoPoint values (§6.1). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBGeoPoint
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	double Latitude = 0.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	double Longitude = 0.0;

	bool operator==(const FEFBGeoPoint& Other) const
	{
		return Latitude == Other.Latitude && Longitude == Other.Longitude;
	}

	bool operator!=(const FEFBGeoPoint& Other) const { return !(*this == Other); }
};

/** High-precision UTC timestamp (seconds since Unix epoch + nanoseconds, §6.1). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBTimestamp
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	int64 Seconds = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	int32 Nanoseconds = 0;

	static FEFBTimestamp Now();
	static FEFBTimestamp FromDateTime(const FDateTime& UtcDateTime);
	FDateTime ToDateTime() const;

	/** Formats as RFC 3339 UTC with 0, 3, 6 or 9 fractional digits. */
	FString ToRfc3339() const;

	/** Parses RFC 3339 timestamps (UTC 'Z' or +/-HH:MM offset, up to 9 fractional digits). */
	static bool FromRfc3339(const FString& Text, FEFBTimestamp& OutTimestamp);

	/** Firestore stores microseconds and rounds down (§6.1). */
	FEFBTimestamp TruncatedToMicroseconds() const;

	bool IsValid() const { return Seconds != 0 || Nanoseconds != 0; }

	bool operator==(const FEFBTimestamp& Other) const
	{
		return Seconds == Other.Seconds && Nanoseconds == Other.Nanoseconds;
	}

	bool operator!=(const FEFBTimestamp& Other) const { return !(*this == Other); }

	bool operator<(const FEFBTimestamp& Other) const
	{
		return Seconds != Other.Seconds ? Seconds < Other.Seconds : Nanoseconds < Other.Nanoseconds;
	}
};

/** Runtime capability flags advertised by a back end (§4.3). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBBackendCapabilities
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase")
	bool bSupportsListeners = false;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase")
	bool bSupportsOfflineCache = false;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase")
	bool bSupportsOnDisconnect = false;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase")
	bool bSupportsTransferPause = false;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase")
	bool bSupportsRealtimeConfig = false;
};

/** Options structs for future-proof public API signatures (§4.7). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBGetOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	EEFBGetSource Source = EEFBGetSource::Default;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	EEFBServerTimestampBehavior ServerTimestampBehavior = EEFBServerTimestampBehavior::Estimate;

	/** 0 uses the service default timeout. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase", meta = (ClampMin = "0"))
	float TimeoutSeconds = 0.f;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBWriteOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	bool bMerge = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	TArray<FString> MergeFields;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	bool bHasPreconditionExists = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	bool bPreconditionExists = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	bool bHasPreconditionUpdateTime = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	FEFBTimestamp PreconditionUpdateTime;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase", meta = (ClampMin = "0"))
	float TimeoutSeconds = 0.f;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBQueryOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	EEFBGetSource Source = EEFBGetSource::Default;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	EEFBServerTimestampBehavior ServerTimestampBehavior = EEFBServerTimestampBehavior::Estimate;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase", meta = (ClampMin = "0"))
	float TimeoutSeconds = 0.f;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBListenOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	bool bIncludeMetadataChanges = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	EEFBServerTimestampBehavior ServerTimestampBehavior = EEFBServerTimestampBehavior::Estimate;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBTransferOptions
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	FString ContentType;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	FString CacheControl;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	FString ContentDisposition;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	FString ContentEncoding;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	FString ContentLanguage;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	TMap<FString, FString> CustomMetadata;

	/** Max bytes accepted on download; 0 uses DefaultDownloadMaxBytes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase", meta = (ClampMin = "0"))
	int64 MaxDownloadBytes = 0;

	/** When listing over REST, also fetch metadata per item (extra request per item, §8.5). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	bool bIncludeMetadata = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase", meta = (ClampMin = "0"))
	float TimeoutSeconds = 0.f;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBCallOptions
{
	GENERATED_BODY()

	/** Empty uses UEFBSettings::DefaultRegion. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	FString Region;

	/** 0 uses UEFBSettings::FunctionsTimeoutSeconds (70s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase", meta = (ClampMin = "0"))
	float TimeoutSeconds = 0.f;

	/** Request a single-use App Check token for replay-protected callables (§8.6). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	bool bLimitedUseAppCheckToken = false;

	/** Caller promises repeating the callable cannot duplicate side effects (§11.3). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	bool bIdempotent = false;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBSignInOptions
{
	GENERATED_BODY()

	/** Platform account fingerprint (e.g. hash of SteamID) to prevent cross-account REST session reuse (§11.5). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase")
	FString AccountFingerprint;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase", meta = (ClampMin = "0"))
	float TimeoutSeconds = 0.f;
};

/** Signed-in or Admin-managed Firebase user record (§4.7, §8.2, §9.5). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBUser
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	FString Uid;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	FString Email;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	FString DisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	FString PhotoUrl;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	FString PhoneNumber;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	FString ProviderId;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	TArray<FString> ProviderIds;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	bool bIsAnonymous = false;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	bool bEmailVerified = false;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	bool bDisabled = false;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	FEFBTimestamp CreatedAt;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	FEFBTimestamp LastSignInAt;

	/** Unix seconds after which tokens are valid (Admin revocation check, §9.4). */
	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	int64 ValidSinceSeconds = 0;

	/** Raw JSON object of custom claims set by Admin. */
	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	FString CustomClaimsJson;

	bool IsValid() const { return !Uid.IsEmpty(); }
};

/** Credential supplied by game code or a credential provider (§8.2). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBCredential
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Auth")
	EEFBCredentialKind Kind = EEFBCredentialKind::None;

	/** Provider id such as google.com, apple.com, github.com, playgames.google.com, oidc.<id>. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Auth")
	FString ProviderId;

	/** Custom token, OAuth/OIDC ID token, or Play Games server auth code. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Auth")
	FString Token;

	/** Optional OAuth access token (for providers like GitHub or Google). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Auth")
	FString AccessToken;

	/** Raw nonce for Sign in with Apple / OIDC. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Auth")
	FString RawNonce;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Auth")
	FString Email;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Auth")
	FString Password;

	// Game Center fields (§7.3, §8.2)
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Auth")
	FString GameCenterPlayerId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Auth")
	FString GameCenterPublicKeyUrl;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Auth")
	FString GameCenterSignature;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Auth")
	FString GameCenterSalt;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Auth")
	int64 GameCenterTimestamp = 0;

	/** Stable fingerprint of the local platform account (§11.5). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Auth")
	FString AccountFingerprint;

	static FEFBCredential MakeCustomToken(const FString& InCustomToken, const FString& InFingerprint = FString());
	static FEFBCredential MakeEmailPassword(const FString& InEmail, const FString& InPassword, const FString& InFingerprint = FString());
	static FEFBCredential MakeIdpToken(const FString& InProviderId, const FString& InIdToken, const FString& InAccessToken = FString(), const FString& InRawNonce = FString(), const FString& InFingerprint = FString());
	static FEFBCredential MakePlayGamesAuthCode(const FString& InServerAuthCode, const FString& InFingerprint = FString());
};

/** Decoded client ID token result (§8.2). */
USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBIdTokenResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	FString Token;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	FDateTime AuthTimeUtc;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	FDateTime IssuedAtUtc;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	FDateTime ExpirationTimeUtc;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	FString SignInProvider;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Auth")
	FString ClaimsJson;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBTransferProgress
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	int64 BytesTransferred = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	int64 TotalBytes = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	float Fraction = 0.f;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBStorageMetadata
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Storage")
	FString Name;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Storage")
	FString Bucket;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	FString Generation;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	FString Metageneration;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Storage")
	FString ContentType;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	int64 SizeBytes = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Storage")
	FString CacheControl;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Storage")
	FString ContentDisposition;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Storage")
	FString ContentEncoding;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Storage")
	FString ContentLanguage;

	/** Download token(s) from firebaseStorageDownloadTokens (never logged, §8.5). */
	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	FString DownloadTokens;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Storage")
	TMap<FString, FString> CustomMetadata;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	FEFBTimestamp CreatedAt;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	FEFBTimestamp UpdatedAt;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBStorageItem
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	FString Bucket;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	FString FullPath;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	int64 SizeBytes = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	FEFBTimestamp UpdatedAt;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	bool bHasMetadata = false;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBStorageListResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	TArray<FEFBStorageItem> Items;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	TArray<FString> Prefixes;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Storage")
	FString NextPageToken;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBRemoteMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messaging")
	FString MessageId;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messaging")
	FString From;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messaging")
	FString Title;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messaging")
	FString Body;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messaging")
	FString Icon;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messaging")
	TMap<FString, FString> Data;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messaging")
	bool bNotificationOpened = false;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messaging")
	FString CollapseKey;

	UPROPERTY(BlueprintReadOnly, Category = "Firebase|Messaging")
	FEFBTimestamp SentTime;
};

USTRUCT(BlueprintType)
struct EXTENDEDFIREBASESHARED_API FEFBLeaderboardBoardConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Platform")
	EEFBLeaderboardSortOrder SortOrder = EEFBLeaderboardSortOrder::Descending;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Platform")
	EEFBLeaderboardUpdateRule UpdateRule = EEFBLeaderboardUpdateRule::KeepBest;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Firebase|Platform")
	EEFBLeaderboardWritePath WritePath = EEFBLeaderboardWritePath::Callable;
};

/**
 * Injectable clock abstraction for monotonic durations and UTC timestamps (§11.12, §16.1).
 * Offline tests replace this clock so time-dependent rules run deterministically without sleeping.
 */
class EXTENDEDFIREBASESHARED_API IEFBClock
{
public:
	virtual ~IEFBClock() = default;

	/** Monotonic seconds (like FPlatformTime::Seconds()). Never jumps backwards. */
	virtual double NowMonotonicSeconds() const = 0;

	/** Wall-clock UTC time (like FDateTime::UtcNow()). */
	virtual FDateTime NowUtc() const = 0;
};

/** Tracks server-time offset estimated from HTTP Date headers or RTDB .info/serverTimeOffset (§11.12). */
class EXTENDEDFIREBASESHARED_API FEFBServerClock
{
public:
	explicit FEFBServerClock(TSharedPtr<IEFBClock> InClock = nullptr);

	/** Current monotonic seconds from the underlying clock. */
	double NowMonotonicSeconds() const;

	/** Current local UTC time from the underlying clock. */
	FDateTime NowLocalUtc() const;

	/** Estimated server UTC time (local UTC + observed offset). */
	FDateTime NowServerUtc() const;

	/** Estimated server Unix timestamp in seconds. */
	int64 NowServerUnixSeconds() const;

	/** Estimated offset (server - local) in seconds. */
	double GetOffsetSeconds() const { return OffsetSeconds.load(std::memory_order_acquire); }

	bool HasServerEstimate() const { return bHasEstimate.load(std::memory_order_acquire); }

	/** Updates offset from an HTTP Date header (RFC 7231 IMF-fixdate). Returns true if parsed. */
	bool UpdateFromHttpDateHeader(const FString& DateHeader);

	/** Updates offset directly from a millisecond offset (e.g. RTDB .info/serverTimeOffset). */
	void UpdateOffsetMilliseconds(int64 InOffsetMs);

	/** Parses an RFC 7231 HTTP-date string into UTC FDateTime. */
	static bool ParseHttpDate(const FString& DateHeader, FDateTime& OutUtc);

	/** Returns the global default system clock. */
	static TSharedRef<IEFBClock> GetDefaultClock();

private:
	TSharedRef<IEFBClock> Clock;
	std::atomic<double> OffsetSeconds{ 0.0 };
	std::atomic<bool> bHasEstimate{ false };
};

namespace EFBTypes
{
	EXTENDEDFIREBASESHARED_API const TCHAR* ServiceToString(EEFBService Service);
	EXTENDEDFIREBASESHARED_API const TCHAR* ActiveBackendToString(EEFBActiveBackend Backend);
	EXTENDEDFIREBASESHARED_API const TCHAR* BackendModeToString(EEFBBackendMode Mode);
}
