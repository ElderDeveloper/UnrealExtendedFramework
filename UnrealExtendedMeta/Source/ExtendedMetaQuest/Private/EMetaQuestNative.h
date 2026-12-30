// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include "EMetaQuestSession.h"
#include "EMetaQuestGuards.h"

#if WITH_EMETA_QUEST
#include "Containers/Ticker.h"
#include "OVRPlatformSubsystem.h"

class UEMetaQuestProvider;

namespace EMetaQuest
{
    inline FString String(const char* Text)
    {
        return Text ? FString(UTF8_TO_TCHAR(Text)) : FString();
    }

    inline FEMetaReply Success()
    {
        FEMetaReply Reply;
        Reply.Result = FEFResult::Success(Source);
        return Reply;
    }

    inline FEMetaReply Failure(const TCHAR* Code)
    {
        FEMetaReply Reply;
        Reply.Result = FEFResult::Failure(Source, Code, TEXT("Quest operation did not complete"));
        return Reply;
    }

    enum class EStep : uint8
    {
        Ownership, User, Age, Definitions, Progress, Write, Board, Presence, Clear, Invite,
        Proof, Products, Checkout, Purchases, CachedPurchases
    };

    struct FRequest
    {
        FGuid Id;
        FName Operation;
        FEMetaArgs Args;
        FEMetaDone Done;
        FEMetaReply Reply = Success();
        TMap<FString,FEMetaRow> DefinitionsById;
        EStep Step = EStep::Ownership;
        int32 Pages = 0;
        FSubmission Submission;
        uint64 Revision = 0;
        FString Get(const TCHAR* Key) const { return Args.FindRef(Key); }
    };
    using FCall = TSharedRef<FRequest>;

    struct FAnswer
    {
        ovrRequest NativeId;
        FSubmission Submission;
        TOvrMessageHandlePtr Message;
        bool bError;
    };

    struct FGroupKey
    {
        FString Destination;
        FString Lobby;
        FString Match;

        bool operator==(const FGroupKey& Other) const
        {
            return Destination.Equals(Other.Destination, ESearchCase::CaseSensitive)
                && Lobby.Equals(Other.Lobby, ESearchCase::CaseSensitive)
                && Match.Equals(Other.Match, ESearchCase::CaseSensitive);
        }
    };

    struct FPage
    {
        FString Board;
        TOvrMessageHandlePtr Message;
    };

    class FQuestBridge final : public IEMetaBridge, public TSharedFromThis<FQuestBridge>
    {
    public:
        virtual void Start(UGameInstance* Game, FEMetaNotify Notify) override;
        virtual bool Supports(FName Operation) const override;
        virtual bool IsReady() const override { return Session->CanUse(); }
        virtual void Execute(FGuid RequestId, FName Operation, const FEMetaArgs& Args, FEMetaDone Done) override;
        virtual void Cancel(FGuid RequestId) override;
        virtual void Stop() override;

    private:
        void BeginPump();
        bool Tick(float DeltaSeconds);
        void Suspend();
        void Resume();
        void Revoke();
        void CheckOwnership();
        void ObserveQueueUser(ovrID User, EQueueObservation Observation);
        void SetReady(bool bAdult = false);
        void Block(const TCHAR* Reason);
        void Emit(FName Event, FEMetaReply Reply);
        void Send(FCall Call, EStep Step, ovrRequest Id);
        void Receive(FCall Call, const FAnswer& Answer);
        void Reject(FCall Call, const TCHAR* Reason);
        void Forget(ovrRequest Id);

        void RequestDefinitions(FCall Call);
        void Definitions(FCall Call, ovrMessageHandle Message);
        void Progress(FCall Call, ovrMessageHandle Message);
        void QueryBoard(FCall Call);
        void Board(FCall Call, const TOvrMessageHandlePtr& Message);
        void Checkout(FCall Call);
        void Products(FCall Call, ovrMessageHandle Message);
        void Purchases(FCall Call, ovrMessageHandle Message);
        bool AddPurchase(FCall Call, ovrPurchaseHandle Purchase);
        void Presence(FCall Call);
        void Join(const FString& Destination, const FString& Lobby, const FString& Match);
        void ReadLaunch();
        void OnIntent(TOvrMessageHandlePtr Message, bool bError);
        void OnLaunch(TOvrMessageHandlePtr Message, bool bError);
        void OnLeave(TOvrMessageHandlePtr Message, bool bError);

        const TSharedRef<FSession> Session = MakeShared<FSession>();
        TWeakObjectPtr<UOvrPlatformSubsystem> Platform;
        TWeakObjectPtr<UEMetaQuestProvider> Store;
        FEMetaNotify Notify;
        FTSTicker::FDelegateHandle Ticker;
        FDelegateHandle Background, Foreground, Intent, Launch, Leave;
        TMap<ovrRequest,FCall> InFlight;
        TArray<FAnswer> Answers;
        TMap<FString,FPage> Cursors;
        TMap<FString,double> RecentJoins;
        TSet<FString> UncertainCounts;
        TSet<FString> UncertainCheckouts;
        FString AppId;
        uint64 Generation = 1;
        uint64 NextSerial = 0;
        uint64 LastCountChange = 0;
        uint64 LastPurchaseChange = 0;
        ovrID Account = 0;
        ovrID RecoveryOwner = 0;
        double Deadline = 0;
        bool bStopping = false;
        bool bPumping = false;
        bool bAwaitingStart = false;
        bool bCheckRequested = false;
        bool bSuspended = false;
        TGroupGate<FGroupKey> Group;
        bool bReadLaunch = true;
        bool bNotifyJoin = false;
        ovrID VerifiedAtLaunch = 0;
        bool bClearPresence = false;
        bool bLeaveRequested = false;
    };
}
#endif
