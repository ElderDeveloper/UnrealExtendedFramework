// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "EMetaFacebookInput.h"
#include "EFBAuthSubsystem.h"
#include "EFBErrors.h"

namespace EMetaFacebook
{
    inline bool FirebaseCredential(const FEMetaReply& Reply, FEFBCredential& Out)
    {
        Out = FEFBCredential();
        if (!Valid(Reply)) return false;
        const FString& Token = Reply.Data.FindChecked(TEXT("Token"));
        if (const FString* Nonce = Reply.Data.Find(TEXT("RawNonce")))
            Out = FEFBCredential::MakeIdpToken(TEXT("facebook.com"), Token, FString(), *Nonce);
        else
            Out = FEFBCredential::MakeIdpToken(TEXT("facebook.com"), FString(), Token);
        return true;
    }

    /** Capture ExpectedGeneration before opening the Facebook dialog. */
    inline void Firebase(UEFBAuthSubsystem* Auth, int64 ExpectedGeneration, EIntent Intent,
                         const FEMetaReply& Reply, FDone Done)
    {
        FEFBCredential Credential;
        const bool bLink = Intent == EIntent::Link;
        if (!IsValid(Auth) || Auth->IsAuthTransitionInProgress() || Auth->GetSessionGeneration() != ExpectedGeneration
            || Auth->IsSignedIn() != bLink || !FirebaseCredential(Reply, Credential))
        {
            if (Done) Done(Failure());
            return;
        }
        TWeakObjectPtr<UEFBAuthSubsystem> Weak(Auth);
        const FString ExpectedUid = Auth->GetCurrentUid();
        UEFBAuthSubsystem::FOnUserResult Finish =
            [Weak, ExpectedUid, bLink, Done = MoveTemp(Done)](const FEFBError& Error, const FEFBUser& User)
            {
                if (!Done) return;
                if (!Weak.IsValid())
                {
                    Done(FEFResult::Cancelled(TEXT("MetaIdentity")));
                    return;
                }
                if (!Error.IsOk() || User.Uid.IsEmpty() || User.Uid != Weak->GetCurrentUid()
                    || (bLink && ExpectedUid != User.Uid))
                {
                    Done(Failure(Error.HasCode(EFBResultCodes::CredentialAlreadyInUse)
                        || Error.HasCode(EFBResultCodes::EmailAlreadyInUse)));
                    return;
                }
                Done(FEFResult::Success(TEXT("MetaIdentity")));
            };
        if (bLink) Auth->LinkWithCredential(Credential, MoveTemp(Finish));
        else Auth->SignInWithCredential(Credential, MoveTemp(Finish));
    }
}
