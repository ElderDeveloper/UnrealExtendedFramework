// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "ESQLSession.h"

/** One game-thread command registry and admission budget per open, managed durable world. */
class EXTENDEDSQLNET_API FESQLAuthority final
{
public:
	/** Resolve a fresh server-side connection handle through the project's authenticated login. */
	using FVerify = TFunction<bool(uint64 Connection, FString& OutPlayer, bool& bOutSpectator)>;
	/** Validate gameplay inputs and bind a stable checked command, without executing it. */
	using FBuild = TFunction<bool(const FString& Player, const TArray<FESQLValue>& Args, FESQLCommand& Out)>;
	using FReply = TFunction<void(EESQLStatus Status, FString PublicReason)>;
	using FClock = TFunction<double()>;
	struct FSignature
	{
		FString Name;
		int32 Version = 0;
		TArray<EESQLType> Types;
	};

	FESQLAuthority(TSharedRef<FESQLSession> Session, int64 Epoch, FVerify Verify, FClock Clock = {});
	~FESQLAuthority();
	FESQLAuthority(const FESQLAuthority&) = delete;
	FESQLAuthority& operator=(const FESQLAuthority&) = delete;

	/** Registration closes at the first successful login. Bump Version when changing the factory. */
	bool Register(FString Name, int32 Version, TArray<EESQLType> Types, FBuild Build,
		int32 PerSecond = 20, FString Refusal = {});
	FString Fingerprint() const;
	static FString Fingerprint(TArray<FSignature> Commands);

	/** Retire the transport named by Evicted, if nonzero. Keep this authority through map changes. */
	bool Connect(uint64 Connection, FString& OutPlayer, uint64& Evicted);
	void Disconnect(uint64 Connection);
	bool IsConnected(uint64 Connection) const;
	/** Derive owner visibility only from a verified connection. Spectators have no owner identity. */
	FString ViewerId(uint64 Connection) const;
	bool BeginBaseline(uint64 Connection);
	void EndBaseline(uint64 Connection);

	/**
	 * The host derives Connection from the sender. The guest supplies only the remaining data.
	 * A zero ticket means an immediate reply. Route replies only to the same live connection,
	 * after its dependent projected data has been applied.
	 */
	int64 Submit(uint64 Connection, const FString& World, int64 Epoch, int64 Number,
		const FString& Name, int32 Version, const TArray<FESQLValue>& Args, FReply Reply);

private:
	struct FImpl;
	TUniquePtr<FImpl> Impl;
};
