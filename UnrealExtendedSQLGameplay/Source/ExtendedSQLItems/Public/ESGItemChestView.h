// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#include "ESGPlan.h"

namespace ESG::Items
{
	/** One host-side paged projection for an authenticated shared container lease.
	 * Pass a current reach/permission check to Bind. Use weak captures for actors.
	 * On a revoke or identity change call Close before sending anything else.
	 * Notify invalidations even when a page is still waiting for delivery. Pass the view_revision of any committed
	 * move. One that did not touch this chest only makes the view load its pages again. */
	class EXTENDEDSQLITEMS_API FChestView
	{
	public:
		bool Bind(const FString& Scope,const FString& Issuer,const FString& Root,const FString& Container,
			int64 Generation,int64 Until,TFunction<bool()> Check);
		void Close();
		void Invalidate(int64 NewRevision);

		/** Returns the ticket to present to Receive, or an invalid GUID if no page is needed. */
		FGuid Next(int64 Now,int32 Limit,FESGRequest& Request);
		bool Receive(FGuid Ticket,int64 Now,const FESGResult& Answer);

		/** Rechecks expiry and permission before exposing any cached row. */
		const FJsonObject* Find(int64 Now,const FString& Stack);
		int64 GetRevision() const { return Revision; }
		int32 Num() const { return Rows.Values.Num(); }
		bool IsComplete() const { return Complete; }
	private:
		FString ScopeID, Viewer, RootID, Bag;
		int64 Lease=0, Expires=0, Revision=-1, Floor=0;
		FGuid Pending;
		TSharedPtr<bool> Current;
		TFunction<bool()> Allowed;
		FJsonObject Rows;
		bool Complete=false;

		bool CheckAccess(int64 Now);
		void ClearPages();
	};
}
