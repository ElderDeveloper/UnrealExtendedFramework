// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemChestView.h"

namespace ESG::Items
{
	bool FChestView::Bind(const FString& Scope,const FString& Issuer,const FString& Root,const FString& Container,
		int64 Generation,int64 Until,TFunction<bool()> Check)
	{
		Close();
		if (!Id(Scope) || !Id(Issuer) || !Id(Root) || !Id(Container) || Generation<=0 || Until<=0 || !Check || !Check()) return false;
		ScopeID=Scope;
		Viewer=Issuer;
		RootID=Root;
		Bag=Container;
		Lease=Generation;
		Expires=Until;
		Allowed=MoveTemp(Check);
		return true;
	}

	void FChestView::ClearPages()
	{
		Rows.Values.Reset();
		if (Current) *Current=false;
		Current.Reset();
		Pending.Invalidate();
		Complete=false;
		Revision=-1;
	}

	void FChestView::Close()
	{
		ClearPages();
		Lease=Expires=Floor=0;
		Allowed=TFunction<bool()>{};
	}

	bool FChestView::CheckAccess(int64 Now)
	{
		if (Now>=0 && Now<Expires && Allowed && Allowed()) return true;
		Close();
		return false;
	}

	void FChestView::Invalidate(int64 NewRevision)
	{
		if (!Lease || NewRevision<=Floor) return;
		Floor=NewRevision;
		ClearPages();
	}

	FGuid FChestView::Next(int64 Now,int32 Limit,FESGRequest& Request)
	{
		if (!CheckAccess(Now) || Pending.IsValid() || Complete || Limit<1 || Limit>64) return {};
		Request=FESGRequest{};
		Request.Scope=ScopeID;
		Request.Issuer=Viewer;
		Request.Now=Now;
		Request.bPreview=true;
		Pending=FGuid::NewGuid();
		Request.Request=Pending.ToString(EGuidFormats::Digits);
		FJsonObject Page;
		Page.SetStringField(TEXT("do"),TEXT("item_watch"));
		Page.SetStringField(TEXT("container"),Bag);
		Page.SetNumberField(TEXT("offset"),Rows.Values.Num());
		Page.SetNumberField(TEXT("limit"),Limit);
		Ensure(Page,TEXT("access")).SetNumberField(RootID,Lease);
		if (Revision>=0) Page.SetNumberField(TEXT("revision"),Revision);
		Request.Input=Json(Page);
		Current=MakeShared<bool>(true);
		auto Authorized=[Check=Allowed, Ticket=TWeakPtr<bool>(Current)]()
		{
			auto Live=Ticket.Pin();
			return Live && *Live && Check();
		};
		Request.Resolve=[Authorized](const FJsonObject& Input,const FJsonObject&) -> TSharedPtr<FJsonObject>
		{
			if (!Authorized()) return {};
			auto Plan=Clone(Input);
			Plan->SetBoolField(TEXT("verified"),true);
			return Plan;
		};
		Request.Disclose=Authorized;
		return Pending;
	}

	bool FChestView::Receive(FGuid Ticket,int64 Now,const FESGResult& Answer)
	{
		if (!CheckAccess(Now) || !Ticket.IsValid() || Pending!=Ticket) return false;
		Pending.Invalidate();
		if (!Answer.bAccepted || Answer.bReplay || Answer.Output.IsEmpty())
		{
			if (Answer.Reason==TEXT("access_expired") || Answer.Reason==TEXT("access_denied") || Answer.Reason==TEXT("denied") || Answer.Reason==TEXT("private")) Close();
			else ClearPages();
			return false;
		}
		const auto Page=Parse(Answer.Output);
		const int64 Seen=Int(*Page,TEXT("revision"),-1), Latest=Int(*Page,TEXT("view_revision"),Seen);
		const auto& Incoming=Arr(*Page,TEXT("rows"));
		const int64 NextOffset=Rows.Values.Num()+Incoming.Num();
		const int64 Total=Int(*Page,TEXT("count"),-1);
		if (Latest<Floor || (Revision>=0 && Seen!=Revision) || Str(*Page,TEXT("root"))!=RootID ||
			Str(*Page,TEXT("container"))!=Bag || Int(*Page,TEXT("generation"))!=Lease || Int(*Page,TEXT("offset"),-1)!=Rows.Values.Num() ||
			!Page->HasTypedField<EJson::Array>(TEXT("rows")) || Incoming.Num()>64 || Total<NextOffset ||
			(Total>NextOffset && (Incoming.IsEmpty() || Int(*Page,TEXT("next"))!=NextOffset)))
		{
			ClearPages();
			return false;
		}
		for (const auto& V : Incoming)
		{
			if (V->Type!=EJson::Object) { ClearPages(); return false; }
			const auto Key=Str(*V->AsObject(),TEXT("stack"));
			if (!Id(Key) || Rows.HasField(Key)) { ClearPages(); return false; }
			Rows.SetField(Key,V);
		}
		Revision=Seen;
		Floor=Latest;
		Complete=NextOffset==Total;
		return true;
	}

	const FJsonObject* FChestView::Find(int64 Now,const FString& Stack)
	{
		return CheckAccess(Now) ? Obj(Rows,Stack) : nullptr;
	}
}
