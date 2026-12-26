// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGPlan.h"

/** One host game-thread writer for a declared lossy resource.
 * Use ordinary plan costs for any debit that authorizes a durable award. */
class EXTENDEDSQLDYNAMICACTIONS_API FESGDynamicCheckpoint : public TSharedFromThis<FESGDynamicCheckpoint>
{
public:
	/** Construct from the accepted output of dynamic_checkpoint_bind or a fresh dynamic_checkpoint_read. */
	static TSharedPtr<FESGDynamicCheckpoint> Restore(const FESGResult& Result);

	/** Set an absolute correction. New writes remain dirty across a concurrent flush. */
	bool Stage(int64 NewUnits,int64 Now);
	bool Spend(int64 Amount,int64 Now);
	bool Due(int64 Now) const;
	bool IsDirty() const { return Revision != Saved; }
	bool IsBusy() const { return bBusy; }
	bool NeedsRetry() const { return bRetry; }
	int64 GetRevision() const { return Revision; }
	int64 GetSavedRevision() const { return Saved; }
	int64 GetUnits() const { return Units; }
	const FString& GetSource() const { return Source; }

	/** Optional handoff publishes the final value and changes source in one checked write.
	 * A nonterminal result must retry the captured request before another flush. */
	bool Flush(TSharedRef<FESQLSession> Db,FESGRequest Request,FString Handoff,TFunction<void(FESGResult)> Reply);
	bool Retry(TSharedRef<FESQLSession> Db,TFunction<void(FESGResult)> Reply);

private:
	FString Scope, Issuer, Source, Resource, To;
	int64 Generation=0, Units=0, Revision=0, Saved=0, Sent=0;
	int64 Window=0, DirtySince=-1, Last=0, AfterSend=-1;
	bool bBusy=false, bRetry=false;
	FESGRequest Pending;
	void Send(TSharedRef<FESQLSession> Db,TFunction<void(FESGResult)> Reply);
};
