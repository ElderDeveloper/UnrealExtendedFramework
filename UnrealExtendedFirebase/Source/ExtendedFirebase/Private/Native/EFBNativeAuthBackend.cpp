// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Native/EFBNativeBackends.h"

#if WITH_EXTENDEDFIREBASE_SDK && WITH_EFB_AUTH

#include "EFBCodecs.h"
#include "Native/EFBAppRegistry.h"
#include "Native/EFBFutureBridge.h"
#include "Native/EFBNativeCodecs.h"
#include "Native/EFBThirdPartyIncludes.h"
#include <atomic>
#include <exception>

namespace
{
	FEFBError CatchAuthSdkException(const std::exception& Ex)
	{
		return FEFBError::InvalidArgument(EEFBService::Auth,
			FString::Printf(TEXT("Auth native SDK exception: %s"), UTF8_TO_TCHAR(Ex.what())));
	}

	bool BuildNativeCredential(const FEFBCredential& InCred, firebase::auth::Credential& OutNative, FEFBError& OutErr)
	{
		switch (InCred.Kind)
		{
		case EEFBCredentialKind::EmailPassword:
			OutNative = firebase::auth::EmailAuthProvider::GetCredential(
				EFBFutureBridge::ToStdString(InCred.Email).c_str(),
				EFBFutureBridge::ToStdString(InCred.Password).c_str());
			return OutNative.is_valid();

		case EEFBCredentialKind::PlayGamesAuthCode:
			OutNative = firebase::auth::PlayGamesAuthProvider::GetCredential(
				EFBFutureBridge::ToStdString(InCred.Token).c_str());
			return OutNative.is_valid();

		case EEFBCredentialKind::IdpToken:
		{
			const std::string Tok = EFBFutureBridge::ToStdString(InCred.Token);
			const std::string Access = EFBFutureBridge::ToStdString(InCred.AccessToken);
			const std::string Nonce = EFBFutureBridge::ToStdString(InCred.RawNonce);
			if (InCred.ProviderId.Equals(TEXT("google.com"), ESearchCase::IgnoreCase))
			{
				OutNative = firebase::auth::GoogleAuthProvider::GetCredential(
					Tok.empty() ? nullptr : Tok.c_str(),
					Access.empty() ? nullptr : Access.c_str());
			}
			else if (InCred.ProviderId.Equals(TEXT("github.com"), ESearchCase::IgnoreCase))
			{
				OutNative = firebase::auth::GitHubAuthProvider::GetCredential(
					Access.empty() ? Tok.c_str() : Access.c_str());
			}
			else
			{
				const std::string ProviderUtf8 = EFBFutureBridge::ToStdString(InCred.ProviderId);
				if (!Nonce.empty())
				{
					OutNative = firebase::auth::OAuthProvider::GetCredential(
						ProviderUtf8.c_str(),
						Tok.c_str(),
						Nonce.c_str(),
						Access.empty() ? nullptr : Access.c_str());
				}
				else
				{
					OutNative = firebase::auth::OAuthProvider::GetCredential(
						ProviderUtf8.c_str(),
						Tok.c_str(),
						Access.empty() ? nullptr : Access.c_str());
				}
			}
			return OutNative.is_valid();
		}

		default:
			OutErr = FEFBError::NotAvailable(EEFBService::Auth, TEXT("Credential kind is not supported on native desktop back end."));
			return false;
		}
	}

	struct FExtractedIdTokenInfo
	{
		FString Token;
		int64 ExpiresInSeconds = 3600;
		FString CustomClaimsJson;
		FDateTime ExpirationUtc;
	};

	FExtractedIdTokenInfo ExtractTokenResult(const firebase::auth::IdTokenResult& Res)
	{
		FExtractedIdTokenInfo Info;
		Info.Token = EFBFutureBridge::FromStdString(Res.token);
		if (Res.expiration_timestamp > 0)
		{
			Info.ExpirationUtc = FDateTime::FromUnixTimestamp(static_cast<int64>(Res.expiration_timestamp));
			const int64 NowSec = FDateTime::UtcNow().ToUnixTimestamp();
			const int64 Delta = static_cast<int64>(Res.expiration_timestamp) - NowSec;
			Info.ExpiresInSeconds = FMath::Max<int64>(60, Delta);
		}
		if (!Res.claims.empty())
		{
			static const TSet<FString> StandardClaims = {
				TEXT("aud"), TEXT("auth_time"), TEXT("email"), TEXT("email_verified"),
				TEXT("exp"), TEXT("firebase"), TEXT("iat"), TEXT("iss"), TEXT("name"),
				TEXT("phone_number"), TEXT("picture"), TEXT("sub"), TEXT("user_id")
			};
			TMap<FString, FEFBValue> Custom;
			for (const auto& Pair : Res.claims)
			{
				if (!Pair.first.is_string()) continue;
				const FString Key = UTF8_TO_TCHAR(Pair.first.string_value());
				if (!StandardClaims.Contains(Key))
				{
					Custom.Add(Key, EFBNativeCodecs::VariantToValue(Pair.second));
				}
			}
			if (Custom.Num() > 0)
			{
				Info.CustomClaimsJson = EFBCodecs::ValueToDatabaseJsonString(FEFBValue::MakeMap(MoveTemp(Custom)));
			}
		}
		return Info;
	}

	struct FNativeAuthListenerState
	{
		std::atomic<bool> bAlive{ true };
		firebase::auth::Auth* NativeAuth = nullptr;
		TFunction<void(const FEFBUser&, bool)> OnAuthState;
		TFunction<void(const FString&, const FDateTime&)> OnIdToken;
	};

	class FEFBNativeAuthStateListener final : public firebase::auth::AuthStateListener
	{
	public:
		FEFBNativeAuthStateListener(TSharedRef<FEFBServiceCore> InCore, TSharedRef<FNativeAuthListenerState, ESPMode::ThreadSafe> InState)
			: ServiceCore(MoveTemp(InCore))
			, Lifetime(ServiceCore->GetLifetime())
			, State(MoveTemp(InState))
		{
		}

		virtual void OnAuthStateChanged(firebase::auth::Auth* Auth) override
		{
			if (!State->bAlive.load(std::memory_order_acquire) || !Lifetime->IsAlive() || !Auth) return;
			const firebase::auth::User Cur = Auth->current_user();
			const bool bSignedIn = Cur.is_valid();
			FEFBUser UeUser = bSignedIn ? EFBNativeCodecs::UserToEFBUser(Cur) : FEFBUser();
			TSharedRef<FNativeAuthListenerState, ESPMode::ThreadSafe> LocalState = State;
			ServiceCore->PostToGameThread([LocalState, UeUser = MoveTemp(UeUser), bSignedIn]() mutable
			{
				if (!LocalState->bAlive.load(std::memory_order_acquire) || !LocalState->OnAuthState)
				{
					return;
				}
				// Re-check live SDK user on the game thread so a stale queued callback (e.g. initial
				// AddAuthStateListener null event racing with SignInAnonymously) never signs out a newer session.
				if (LocalState->NativeAuth)
				{
					const firebase::auth::User Live = LocalState->NativeAuth->current_user();
					if (Live.is_valid() != bSignedIn)
					{
						return;
					}
					if (bSignedIn && EFBFutureBridge::FromStdString(Live.uid()) != UeUser.Uid)
					{
						return;
					}
				}
				LocalState->OnAuthState(UeUser, bSignedIn);
			});
		}

	private:
		TSharedRef<FEFBServiceCore> ServiceCore;
		TSharedRef<FEFBLifetime, ESPMode::ThreadSafe> Lifetime;
		TSharedRef<FNativeAuthListenerState, ESPMode::ThreadSafe> State;
	};

	class FEFBNativeIdTokenListener final : public firebase::auth::IdTokenListener
	{
	public:
		FEFBNativeIdTokenListener(TSharedRef<FEFBServiceCore> InCore, TSharedRef<FNativeAuthListenerState, ESPMode::ThreadSafe> InState)
			: ServiceCore(MoveTemp(InCore))
			, Lifetime(ServiceCore->GetLifetime())
			, State(MoveTemp(InState))
		{
		}

		virtual void OnIdTokenChanged(firebase::auth::Auth* Auth) override
		{
			if (!State->bAlive.load(std::memory_order_acquire) || !Lifetime->IsAlive() || !Auth) return;
			firebase::auth::User Cur = Auth->current_user();
			if (!Cur.is_valid()) return;

			TSharedRef<FNativeAuthListenerState, ESPMode::ThreadSafe> LocalState = State;
			TSharedRef<FEFBServiceCore> Core = ServiceCore;
			const TSharedRef<FEFBLifetime, ESPMode::ThreadSafe> LocalLife = Lifetime;
			Cur.GetIdTokenResult(false).OnCompletion([LocalState, Core, LocalLife](const firebase::Future<firebase::auth::IdTokenResult>& Fut)
			{
				if (!LocalState->bAlive.load(std::memory_order_acquire) || !LocalLife->IsAlive() || Fut.error() != 0 || !Fut.result()) return;
				const FExtractedIdTokenInfo Info = ExtractTokenResult(*Fut.result());
				Core->PostToGameThread([LocalState, Info]()
				{
					if (LocalState->bAlive.load(std::memory_order_acquire) && LocalState->OnIdToken)
					{
						LocalState->OnIdToken(Info.Token, Info.ExpirationUtc);
					}
				});
			});
		}

	private:
		TSharedRef<FEFBServiceCore> ServiceCore;
		TSharedRef<FEFBLifetime, ESPMode::ThreadSafe> Lifetime;
		TSharedRef<FNativeAuthListenerState, ESPMode::ThreadSafe> State;
	};

	class FEFBNativeAuthBackend final : public IEFBAuthBackend, public TSharedFromThis<FEFBNativeAuthBackend>
	{
	public:
		FEFBNativeAuthBackend(firebase::auth::Auth* InAuth, TSharedRef<FEFBServiceCore> InCore)
			: NativeAuth(InAuth)
			, ServiceCore(MoveTemp(InCore))
			, ListenerState(MakeShared<FNativeAuthListenerState, ESPMode::ThreadSafe>())
		{
		}

		virtual ~FEFBNativeAuthBackend() override
		{
			ListenerState->bAlive.store(false, std::memory_order_release);
			ListenerState->NativeAuth = nullptr;
			ListenerState->OnAuthState = nullptr;
			ListenerState->OnIdToken = nullptr;
			if (NativeAuth)
			{
				try
				{
					if (AuthListener.IsValid())
					{
						NativeAuth->RemoveAuthStateListener(AuthListener.Get());
					}
					if (TokenListener.IsValid())
					{
						NativeAuth->RemoveIdTokenListener(TokenListener.Get());
					}
				}
				catch (const std::exception&)
				{
				}
			}
			AuthListener.Reset();
			TokenListener.Reset();
		}

		virtual bool IsNativeBackend() const override { return true; }

		virtual void SetNativeAuthCallbacks(
			TFunction<void(const FEFBUser& User, bool bSignedIn)> OnNativeAuthStateChanged,
			TFunction<void(const FString& Token, const FDateTime& ExpirationUtc)> OnNativeIdTokenChanged) override
		{
			ListenerState->NativeAuth = NativeAuth;
			ListenerState->OnAuthState = MoveTemp(OnNativeAuthStateChanged);
			ListenerState->OnIdToken = MoveTemp(OnNativeIdTokenChanged);
			if (!NativeAuth) return;
			try
			{
				if (!AuthListener.IsValid() && ListenerState->OnAuthState)
				{
					AuthListener = MakeUnique<FEFBNativeAuthStateListener>(ServiceCore, ListenerState);
					NativeAuth->AddAuthStateListener(AuthListener.Get());
				}
				if (!TokenListener.IsValid() && ListenerState->OnIdToken)
				{
					TokenListener = MakeUnique<FEFBNativeIdTokenListener>(ServiceCore, ListenerState);
					NativeAuth->AddIdTokenListener(TokenListener.Get());
				}
			}
			catch (const std::exception&)
			{
			}
		}

		static FEFBAuthSessionData ExtractSession(const firebase::auth::AuthResult& Res, const FString& Fingerprint)
		{
			FEFBAuthSessionData Data;
			Data.User = EFBNativeCodecs::UserToEFBUser(Res.user);
			Data.ExpiresInSeconds = 3600;
			Data.AccountFingerprint = Fingerprint;
			return Data;
		}

		void BindAuthResultWithToken(
			const firebase::Future<firebase::auth::AuthResult>& Fut,
			const FString& Fingerprint,
			bool bNormalizeLinkConflict,
			const FString& ConflictProviderId,
			TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone)
		{
			TWeakPtr<FEFBNativeAuthBackend> WeakSelf = AsWeak();
			TSharedRef<FEFBServiceCore> Core = ServiceCore;
			EFBFutureBridge::Bind<firebase::auth::AuthResult, FEFBAuthSessionData>(
				Fut, Core, EEFBService::Auth, false,
				[Fingerprint](const firebase::auth::AuthResult& Res) { return ExtractSession(Res, Fingerprint); },
				[WeakSelf, Core, bNormalizeLinkConflict, ConflictProviderId, OnDone = MoveTemp(OnDone)](const FEFBError& Err, FEFBAuthSessionData Session) mutable
				{
					if (!Err.IsOk())
					{
						FEFBError OutErr = Err;
						if (bNormalizeLinkConflict && (OutErr.HasCode(EFBResultCodes::EmailAlreadyInUse) || OutErr.HasCode(EFBResultCodes::CredentialAlreadyInUse)))
						{
							OutErr.Result.Code = EFBResultCodes::CredentialAlreadyInUse;
							OutErr.ConflictProvider = ConflictProviderId;
						}
						if (OnDone) OnDone(OutErr, FEFBAuthSessionData());
						return;
					}
					TSharedPtr<FEFBNativeAuthBackend> Self = WeakSelf.Pin();
					if (!Self.IsValid() || !Self->NativeAuth)
					{
						if (OnDone) OnDone(FEFBError::Cancelled(EEFBService::Auth), FEFBAuthSessionData());
						return;
					}
					firebase::auth::User Cur = Self->NativeAuth->current_user();
					if (!Cur.is_valid())
					{
						if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Session);
						return;
					}
					try
					{
						const firebase::Future<firebase::auth::IdTokenResult> TokFut = Cur.GetIdTokenResult(false);
						EFBFutureBridge::Bind<firebase::auth::IdTokenResult, FExtractedIdTokenInfo>(
							TokFut, Core, EEFBService::Auth, false,
							[](const firebase::auth::IdTokenResult& R) { return ExtractTokenResult(R); },
							[Session = MoveTemp(Session), OnDone = MoveTemp(OnDone)](const FEFBError& TokErr, FExtractedIdTokenInfo Info) mutable
							{
								if (!TokErr.IsOk())
								{
									if (OnDone) OnDone(TokErr, FEFBAuthSessionData());
									return;
								}
								Session.IdToken = MoveTemp(Info.Token);
								Session.ExpiresInSeconds = Info.ExpiresInSeconds;
								if (!Info.CustomClaimsJson.IsEmpty())
								{
									Session.User.CustomClaimsJson = MoveTemp(Info.CustomClaimsJson);
								}
								if (OnDone) OnDone(FEFBError::Ok(EEFBService::Auth), Session);
							});
					}
					catch (const std::exception& Ex)
					{
						if (OnDone) OnDone(CatchAuthSdkException(Ex), FEFBAuthSessionData());
					}
				});
		}

		virtual void SignInAnonymously(const FEFBSignInOptions& Options, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) override
		{
			try
			{
				BindAuthResultWithToken(NativeAuth->SignInAnonymously(), Options.AccountFingerprint, false, FString(), MoveTemp(OnDone));
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchAuthSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBAuthSessionData()); });
			}
		}

		virtual void SignInWithEmailPassword(const FString& Email, const FString& Password, const FEFBSignInOptions& Options, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) override
		{
			try
			{
				BindAuthResultWithToken(
					NativeAuth->SignInWithEmailAndPassword(EFBFutureBridge::ToStdString(Email).c_str(), EFBFutureBridge::ToStdString(Password).c_str()),
					Options.AccountFingerprint, false, FString(), MoveTemp(OnDone));
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchAuthSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBAuthSessionData()); });
			}
		}

		virtual void CreateUserWithEmailPassword(const FString& Email, const FString& Password, const FEFBSignInOptions& Options, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) override
		{
			try
			{
				BindAuthResultWithToken(
					NativeAuth->CreateUserWithEmailAndPassword(EFBFutureBridge::ToStdString(Email).c_str(), EFBFutureBridge::ToStdString(Password).c_str()),
					Options.AccountFingerprint, false, FString(), MoveTemp(OnDone));
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchAuthSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBAuthSessionData()); });
			}
		}

		virtual void SignInWithCustomToken(const FString& CustomToken, const FEFBSignInOptions& Options, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) override
		{
			try
			{
				BindAuthResultWithToken(
					NativeAuth->SignInWithCustomToken(EFBFutureBridge::ToStdString(CustomToken).c_str()),
					Options.AccountFingerprint, false, FString(), MoveTemp(OnDone));
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchAuthSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBAuthSessionData()); });
			}
		}

		virtual void SignInWithCredential(const FEFBCredential& Credential, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) override
		{
			if (Credential.Kind == EEFBCredentialKind::CustomToken)
			{
				FEFBSignInOptions Opts;
				Opts.AccountFingerprint = Credential.AccountFingerprint;
				SignInWithCustomToken(Credential.Token, Opts, MoveTemp(OnDone));
				return;
			}
			try
			{
				firebase::auth::Credential NativeCred;
				FEFBError CredErr;
				if (!BuildNativeCredential(Credential, NativeCred, CredErr))
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), CredErr]() mutable
					{
						if (OnDone) OnDone(CredErr.IsOk() ? FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Invalid credential.")) : CredErr, FEFBAuthSessionData());
					});
					return;
				}
				BindAuthResultWithToken(NativeAuth->SignInAndRetrieveDataWithCredential(NativeCred), Credential.AccountFingerprint, false, FString(), MoveTemp(OnDone));
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchAuthSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBAuthSessionData()); });
			}
		}

		virtual void LinkWithCredential(const FString&, const FEFBCredential& Credential, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) override
		{
			try
			{
				firebase::auth::User Cur = NativeAuth->current_user();
				if (!Cur.is_valid())
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable
					{
						if (OnDone) OnDone(FEFBError::NotSignedIn(EEFBService::Auth), FEFBAuthSessionData());
					});
					return;
				}
				firebase::auth::Credential NativeCred;
				FEFBError CredErr;
				if (!BuildNativeCredential(Credential, NativeCred, CredErr))
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), CredErr]() mutable
					{
						if (OnDone) OnDone(CredErr.IsOk() ? FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Invalid credential.")) : CredErr, FEFBAuthSessionData());
					});
					return;
				}
				const FString ConflictProvider = Credential.Kind == EEFBCredentialKind::EmailPassword ? TEXT("password") : Credential.ProviderId;
				BindAuthResultWithToken(Cur.LinkWithCredential(NativeCred), Credential.AccountFingerprint, true, ConflictProvider, MoveTemp(OnDone));
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchAuthSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBAuthSessionData()); });
			}
		}

		virtual void Reauthenticate(const FString&, const FEFBCredential& Credential, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) override
		{
			try
			{
				firebase::auth::User Cur = NativeAuth->current_user();
				if (!Cur.is_valid())
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable
					{
						if (OnDone) OnDone(FEFBError::NotSignedIn(EEFBService::Auth), FEFBAuthSessionData());
					});
					return;
				}
				firebase::auth::Credential NativeCred;
				FEFBError CredErr;
				if (!BuildNativeCredential(Credential, NativeCred, CredErr))
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), CredErr]() mutable
					{
						if (OnDone) OnDone(CredErr.IsOk() ? FEFBError::InvalidArgument(EEFBService::Auth, TEXT("Invalid credential.")) : CredErr, FEFBAuthSessionData());
					});
					return;
				}
				BindAuthResultWithToken(Cur.ReauthenticateAndRetrieveData(NativeCred), Credential.AccountFingerprint, false, FString(), MoveTemp(OnDone));
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchAuthSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBAuthSessionData()); });
			}
		}

		virtual void UnlinkProvider(const FString&, const FString& ProviderId, TFunction<void(const FEFBError&, const FEFBUser&)> OnDone) override
		{
			try
			{
				firebase::auth::User Cur = NativeAuth->current_user();
				if (!Cur.is_valid())
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotSignedIn(EEFBService::Auth), FEFBUser()); });
					return;
				}
				EFBFutureBridge::Bind<firebase::auth::AuthResult, FEFBUser>(
					Cur.Unlink(EFBFutureBridge::ToStdString(ProviderId).c_str()),
					ServiceCore, EEFBService::Auth, true,
					[](const firebase::auth::AuthResult& R) { return EFBNativeCodecs::UserToEFBUser(R.user); },
					MoveTemp(OnDone));
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchAuthSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBUser()); });
			}
		}

		virtual void RefreshIdToken(const FString&, TFunction<void(const FEFBError&, const FString&, const FString&, int64)> OnDone) override
		{
			try
			{
				firebase::auth::User Cur = NativeAuth->current_user();
				if (!Cur.is_valid())
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotSignedIn(EEFBService::Auth), FString(), FString(), 0); });
					return;
				}
				EFBFutureBridge::Bind<firebase::auth::IdTokenResult, FExtractedIdTokenInfo>(
					Cur.GetIdTokenResult(true),
					ServiceCore, EEFBService::Auth, false,
					[](const firebase::auth::IdTokenResult& R) { return ExtractTokenResult(R); },
					[OnDone = MoveTemp(OnDone)](const FEFBError& Err, FExtractedIdTokenInfo Info) mutable
					{
						if (OnDone) OnDone(Err, Info.Token, FString(), Info.ExpiresInSeconds);
					});
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchAuthSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FString(), FString(), 0); });
			}
		}

		virtual void ReloadUser(const FString&, TFunction<void(const FEFBError&, const FEFBUser&)> OnDone) override
		{
			try
			{
				firebase::auth::User Cur = NativeAuth->current_user();
				if (!Cur.is_valid())
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotSignedIn(EEFBService::Auth), FEFBUser()); });
					return;
				}
				TWeakPtr<FEFBNativeAuthBackend> WeakSelf = AsWeak();
				EFBFutureBridge::BindVoid(Cur.Reload(), ServiceCore, EEFBService::Auth, false,
					[WeakSelf, OnDone = MoveTemp(OnDone)](const FEFBError& Err) mutable
					{
						TSharedPtr<FEFBNativeAuthBackend> Self = WeakSelf.Pin();
						FEFBUser Updated = (Err.IsOk() && Self.IsValid() && Self->NativeAuth)
							? EFBNativeCodecs::UserToEFBUser(Self->NativeAuth->current_user())
							: FEFBUser();
						if (OnDone) OnDone(Err, Updated);
					});
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchAuthSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBUser()); });
			}
		}

		virtual void UpdateProfile(const FString&, const FString& DisplayName, const FString& PhotoUrl, TFunction<void(const FEFBError&, const FEFBUser&)> OnDone) override
		{
			try
			{
				firebase::auth::User Cur = NativeAuth->current_user();
				if (!Cur.is_valid())
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotSignedIn(EEFBService::Auth), FEFBUser()); });
					return;
				}
				// Pass nullptr for empty fields so SDK only modifies explicitly provided profile fields (§8.2).
				const std::string NameUtf8 = EFBFutureBridge::ToStdString(DisplayName);
				const std::string PhotoUtf8 = EFBFutureBridge::ToStdString(PhotoUrl);
				firebase::auth::User::UserProfile Profile;
				Profile.display_name = DisplayName.IsEmpty() ? nullptr : NameUtf8.c_str();
				Profile.photo_url = PhotoUrl.IsEmpty() ? nullptr : PhotoUtf8.c_str();

				TWeakPtr<FEFBNativeAuthBackend> WeakSelf = AsWeak();
				EFBFutureBridge::BindVoid(Cur.UpdateUserProfile(Profile), ServiceCore, EEFBService::Auth, true,
					[WeakSelf, OnDone = MoveTemp(OnDone)](const FEFBError& Err) mutable
					{
						TSharedPtr<FEFBNativeAuthBackend> Self = WeakSelf.Pin();
						FEFBUser Updated = (Err.IsOk() && Self.IsValid() && Self->NativeAuth)
							? EFBNativeCodecs::UserToEFBUser(Self->NativeAuth->current_user())
							: FEFBUser();
						if (OnDone) OnDone(Err, Updated);
					});
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchAuthSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBUser()); });
			}
		}

		virtual void UpdatePassword(const FString&, const FString& NewPassword, TFunction<void(const FEFBError&, const FEFBAuthSessionData&)> OnDone) override
		{
			try
			{
				firebase::auth::User Cur = NativeAuth->current_user();
				if (!Cur.is_valid())
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotSignedIn(EEFBService::Auth), FEFBAuthSessionData()); });
					return;
				}
				TWeakPtr<FEFBNativeAuthBackend> WeakSelf = AsWeak();
				EFBFutureBridge::BindVoid(Cur.UpdatePassword(EFBFutureBridge::ToStdString(NewPassword).c_str()), ServiceCore, EEFBService::Auth, true,
					[WeakSelf, OnDone = MoveTemp(OnDone)](const FEFBError& Err) mutable
					{
						FEFBAuthSessionData Session;
						TSharedPtr<FEFBNativeAuthBackend> Self = WeakSelf.Pin();
						if (Err.IsOk() && Self.IsValid() && Self->NativeAuth)
						{
							Session.User = EFBNativeCodecs::UserToEFBUser(Self->NativeAuth->current_user());
						}
						if (OnDone) OnDone(Err, Session);
					});
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchAuthSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err, FEFBAuthSessionData()); });
			}
		}

		virtual void SendPasswordResetEmail(const FString& Email, const FString& LanguageCode, TFunction<void(const FEFBError&)> OnDone) override
		{
			try
			{
				if (!LanguageCode.IsEmpty())
				{
					NativeAuth->set_language_code(EFBFutureBridge::ToStdString(LanguageCode).c_str());
				}
				EFBFutureBridge::BindVoid(
					NativeAuth->SendPasswordResetEmail(EFBFutureBridge::ToStdString(Email).c_str()),
					ServiceCore, EEFBService::Auth, true, MoveTemp(OnDone));
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchAuthSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void SendEmailVerification(const FString&, const FString& LanguageCode, TFunction<void(const FEFBError&)> OnDone) override
		{
			try
			{
				firebase::auth::User Cur = NativeAuth->current_user();
				if (!Cur.is_valid())
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotSignedIn(EEFBService::Auth)); });
					return;
				}
				if (!LanguageCode.IsEmpty())
				{
					NativeAuth->set_language_code(EFBFutureBridge::ToStdString(LanguageCode).c_str());
				}
				EFBFutureBridge::BindVoid(Cur.SendEmailVerification(), ServiceCore, EEFBService::Auth, true, MoveTemp(OnDone));
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchAuthSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void SendVerifyAndChangeEmail(const FString&, const FString& NewEmail, const FString& LanguageCode, TFunction<void(const FEFBError&)> OnDone) override
		{
			try
			{
				firebase::auth::User Cur = NativeAuth->current_user();
				if (!Cur.is_valid())
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotSignedIn(EEFBService::Auth)); });
					return;
				}
				if (!LanguageCode.IsEmpty())
				{
					NativeAuth->set_language_code(EFBFutureBridge::ToStdString(LanguageCode).c_str());
				}
				EFBFutureBridge::BindVoid(
					Cur.SendEmailVerificationBeforeUpdatingEmail(EFBFutureBridge::ToStdString(NewEmail).c_str()),
					ServiceCore, EEFBService::Auth, true, MoveTemp(OnDone));
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchAuthSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void DeleteAccount(const FString&, TFunction<void(const FEFBError&)> OnDone) override
		{
			try
			{
				firebase::auth::User Cur = NativeAuth->current_user();
				if (!Cur.is_valid())
				{
					ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone)]() mutable { if (OnDone) OnDone(FEFBError::NotSignedIn(EEFBService::Auth)); });
					return;
				}
				EFBFutureBridge::BindVoid(Cur.Delete(), ServiceCore, EEFBService::Auth, true, MoveTemp(OnDone));
			}
			catch (const std::exception& Ex)
			{
				const FEFBError Err = CatchAuthSdkException(Ex);
				ServiceCore->DeferToNextTick([OnDone = MoveTemp(OnDone), Err]() mutable { if (OnDone) OnDone(Err); });
			}
		}

		virtual void SignOutNative() override
		{
			if (NativeAuth)
			{
				try
				{
					NativeAuth->SignOut();
				}
				catch (const std::exception&)
				{
				}
			}
		}

	private:
		firebase::auth::Auth* NativeAuth = nullptr;
		TSharedRef<FEFBServiceCore> ServiceCore;
		TSharedRef<FNativeAuthListenerState, ESPMode::ThreadSafe> ListenerState;
		TUniquePtr<FEFBNativeAuthStateListener> AuthListener;
		TUniquePtr<FEFBNativeIdTokenListener> TokenListener;
	};
}

TSharedPtr<IEFBAuthBackend> EFBNativeBackends::CreateAuthBackend(const FString& AppName, const FEFBEmulatorConfig& Emulator, const TSharedRef<FEFBServiceCore>& ServiceCore)
{
	firebase::auth::Auth* Auth = FEFBAppRegistry::Get().GetAuth(AppName, Emulator);
	if (!Auth) return nullptr;
	return MakeShared<FEFBNativeAuthBackend>(Auth, ServiceCore);
}

#else

TSharedPtr<IEFBAuthBackend> EFBNativeBackends::CreateAuthBackend(const FString&, const FEFBEmulatorConfig&, const TSharedRef<FEFBServiceCore>&)
{
	return nullptr;
}

#endif
