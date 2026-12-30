// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "EMetaTypes.h"

namespace EMetaFacebook
{
    enum class EIntent : uint8 { SignIn, Link };
    using FDone = TFunction<void(const FEFResult&)>;

    /** Validate the shape of a fresh Mobile.Login reply. The provider must still verify it. */
    inline bool Valid(const FEMetaReply& Reply)
    {
        if (!Reply.Result.IsSuccess() || Reply.Result.Source != FName(TEXT("MetaMobile")))
            return false;
        const FString* Kind = Reply.Data.Find(TEXT("TokenType"));
        const FString* Token = Reply.Data.Find(TEXT("Token"));
        const FString* Nonce = Reply.Data.Find(TEXT("RawNonce"));
        if (!Kind || !Token || Token->IsEmpty() || Token->Len() > 16384)
            return false;
        if (Kind->Equals(TEXT("AccessToken"), ESearchCase::CaseSensitive))
            return !Nonce;
        return Kind->Equals(TEXT("AuthenticationToken"), ESearchCase::CaseSensitive)
            && Nonce && !Nonce->IsEmpty();
    }

    inline FEFResult Failure(bool bConflict = false)
    {
        return FEFResult::Failure(TEXT("MetaIdentity"), bConflict ? TEXT("AccountConflict") : TEXT("IdentityRejected"),
            TEXT("The requested identity operation was not confirmed."));
    }
}
