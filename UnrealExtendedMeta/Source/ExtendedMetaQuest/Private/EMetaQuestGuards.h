// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include <cstdint>

namespace EMetaQuest
{
    // Native request IDs may be reused after cancellation or between pages. Match
    // the specific submission as well as the account that issued the operation.
    struct FSubmission
    {
        std::uint64_t AccountGeneration = 0;
        std::uint64_t Serial = 0;

        constexpr bool Accepts(FSubmission Received, std::uint64_t CurrentGeneration) const
        {
            return Serial != 0 && Serial == Received.Serial &&
                AccountGeneration == Received.AccountGeneration && AccountGeneration == CurrentGeneration;
        }
    };

    constexpr bool SameAccount(std::uint64_t Owner, std::uint64_t CurrentUser)
    {
        return Owner != 0 && Owner == CurrentUser;
    }

    constexpr bool AccountAllowed(bool Entitled, bool RequiresAgeCheck, bool Adult,
        std::uint64_t Owner, std::uint64_t CurrentUser)
    {
        return Entitled && (!RequiresAgeCheck || Adult) && SameAccount(Owner, CurrentUser);
    }

    // A game instance may lose SDK access without logging out. Keep the last
    // account exposed by this provider across pauses and inconclusive retries.
    enum class EQueueObservation { Checking, Active, Ready, SignedOut };

    struct FQueueOwner
    {
        // Return the single former account to cancel. Zero means do nothing.
        std::uint64_t Observe(std::uint64_t CurrentUser, EQueueObservation Observation)
        {
            const bool bSignedOut = Observation == EQueueObservation::SignedOut
                || Observation == EQueueObservation::Active;
            if (!CurrentUser && !bSignedOut) return 0;
            const std::uint64_t Previous = Owner;
            if (CurrentUser != Owner) Owner = 0;
            if (CurrentUser && Observation == EQueueObservation::Ready) Owner = CurrentUser;
            return Previous != CurrentUser ? Previous : 0;
        }

    private:
        std::uint64_t Owner = 0;
    };

    // Keep the desired session while a set is outstanding. A leave for an old
    // destination cannot clear a new one, even if the replies arrive out of order.
    template<class KeyType>
    struct TGroupGate
    {
        KeyType Key{};
        std::uint64_t Revision = 0;
        bool bActive = false;
        bool bJoinable = false;

        void Reset()
        {
            ++Revision;
            Key = KeyType{};
            bActive = bJoinable = false;
        }

        std::uint64_t Begin(const KeyType& Group)
        {
            Reset();
            Key = Group;
            bActive = true;
            return Revision;
        }

        bool Confirm(std::uint64_t Submission, bool Joinable)
        {
            if (!bActive || Submission != Revision) return false;
            bJoinable = Joinable;
            return true;
        }

        bool Leave(const KeyType& Group)
        {
            if (!bActive || !(Group == Key)) return false;
            Reset();
            return true;
        }
    };
}
