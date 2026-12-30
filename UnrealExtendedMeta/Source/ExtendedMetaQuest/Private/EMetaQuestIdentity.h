// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "OVR_Platform.h"

namespace EMetaQuest
{
    enum class EIdentity { Missing, Changed, Recheck, Verified };

    // Entitlement and the subsequent account/age lookups are independent requests.
    // An initially unknown user must be rechecked once a real identity is available.
    inline EIdentity VerifyIdentity(ovrMessageHandle Message, ovrID Expected, ovrID& Verified)
    {
        Verified = 0;
        const auto User = Message ? ovr_Message_GetUser(Message) : nullptr;
        const auto Id = User ? ovr_User_GetID(User) : 0;
        if (!Id) return EIdentity::Missing;
        if (ovr_GetLoggedInUserID() != Id || (Expected && Expected != Id)) return EIdentity::Changed;
        if (!Expected) return EIdentity::Recheck;
        Verified = Id;
        return EIdentity::Verified;
    }

    inline bool IsAdult(ovrMessageHandle Message)
    {
        const auto Age = Message ? ovr_Message_GetUserAccountAgeCategory(Message) : nullptr;
        return Age && ovr_UserAccountAgeCategory_GetAgeCategory(Age) == ovrAccountAgeCategory_Ad;
    }
}
