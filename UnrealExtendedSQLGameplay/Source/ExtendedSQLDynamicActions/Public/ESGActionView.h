// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

class FESQLSession;

enum class EESGActionPhase : uint8 { Invalid, Active, Completed, Cancelled, Released };

/** An owning controller's view of one activation. Issue a fresh grant per
 * authenticated binding, activation and world lifetime. No plan or source
 * data belongs in this payload. Observers get independently approved cues. */
struct EXTENDEDSQLDYNAMICACTIONS_API FESGActionView
{
	FGuid Grant;
	/** Scope revision for resource reconciliation, and the activation's own revision. */
	int64 Revision = 0, ActionRevision = 0;
	/** Last accepted input sequence (zero for an unslotted action) and pulse ordinal. */
	int64 Sequence = 0, Pulse = 0;
	EESGActionPhase Phase = EESGActionPhase::Invalid;

	/** Read an already committed action on the host. Derive Issuer from the
	 * controller binding. CanDisclose must check that binding and the current
	 * grant at delivery. A failed read or lost access returns an empty view. */
	static void Read(TSharedRef<FESQLSession> Session, const FString& Scope, const FString& Issuer,
		const FString& Activation, FGuid Grant, TFunction<bool()> CanDisclose, TFunction<void(FESGActionView)> Reply);
};

/** One local presentation binding. Neither a correction nor a data packet can
 * grant access. A correction can arrive before or after its committed row. */
class EXTENDEDSQLDYNAMICACTIONS_API FESGActionMirror
{
public:
	bool Bind(FGuid Grant);
	void Revoke(FGuid Grant);
	bool Correct(FGuid Grant, int64 Revision, int64 Sequence);
	bool Accept(const FESGActionView& Update);
	bool Current(FESGActionView& Out) const;
private:
	FGuid Active;
	/** Grants that ended. A late packet for one of them never binds again. */
	TArray<FGuid> Retired;
	int64 RequiredRevision = 0, RequiredSequence = 0;
	FESGActionView Latest;
};
