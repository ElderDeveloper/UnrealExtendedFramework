// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGItemAttachments.h"
#include "ESQLAttachmentComponent.h"
#include "GameFramework/PlayerController.h"
#include "Hash/Blake3.h"
#include "Misc/Base64.h"

namespace ESG::Items
{
	bool FAttachmentResult::BindDownload(UESQLAttachmentComponent& Component, APlayerController& Controller) const
	{
		check(IsInGameThread());
		const bool bValid = AllowPart && IsValid(&Controller) && Controller.HasAuthority() && Component.GetOwner()==&Controller;
		if (!bValid)
		{
			Component.NativeSessionPolicy = [](const FESQLSession&,APlayerController*,const FString&,bool,int64,int32){ return false; };
			return false;
		}
		Component.NativeSessionPolicy = [Permit=AllowPart,Expected=TWeakObjectPtr<APlayerController>(&Controller)]
			(const FESQLSession& Serving,APlayerController* Requester,const FString& Key,bool Upload,int64 Base,int32 Size)
		{
			return Requester && Expected.Get()==Requester && Permit(Serving,Key,Upload,Base,Size);
		};
		return true;
	}

	void SubmitAttachment(TSharedRef<FESQLSession> Session, FESGRequest Request, TArray<uint8> Bytes,
		TFunction<void(FESGResult)> Reply)
	{
		auto Input = Parse(Request.Input);
		if (Request.Resolve || Str(*Input,TEXT("do")) != TEXT("item_attachment_put") || Input->HasField(TEXT("data")) ||
			Bytes.IsEmpty() || Bytes.Num() > FESQLAttachmentStore::MaxBytes)
		{
			FESGResult Failure;
			Failure.Reason = TEXT("invalid_attachment");
			Reply(MoveTemp(Failure));
			return;
		}
		Input->SetStringField(TEXT("digest"),LexToString(FBlake3::HashBuffer(Bytes.GetData(),Bytes.Num())));
		Request.Input = Json(*Input);
		Request.Resolve = [Data=FBase64::Encode(Bytes)](const FJsonObject& Intent, const FJsonObject&)
		{
			auto Work = Clone(Intent);
			Work->SetStringField(TEXT("data"),Data);
			return Work;
		};
		Submit(Session,MoveTemp(Request),MoveTemp(Reply));
	}

	class FAttachmentRead : public TSharedFromThis<FAttachmentRead>
	{
	public:
		TWeakPtr<FESQLSession> Session;
		FESGRequest Request;
		TFunction<void(FAttachmentResult)> Reply;
		TFunction<void(FAttachmentExport)> ExportReply;
		FAttachmentExport Package;
		TArray<TSharedPtr<FJsonObject>> Entries;
		int32 Remaining = FESQLAttachmentStore::MaxBytes;
		int64 Epoch = 0;

		void Finish(const FString& Failure)
		{
			if (!Failure.IsEmpty())
			{
				Package = {};
				Package.Reason = Failure;
			}
			if (ExportReply) return ExportReply(MoveTemp(Package));
			FAttachmentResult Result;
			if (!Failure.IsEmpty()) Result.Reason = Failure;
			else
			{
				const auto& Info = *Entries[0];
				const FString Key = Str(Info,TEXT("key"));
				Result = MoveTemp(Package.Payloads.FindChecked(Key));
				auto Db = Session.Pin();
				if (Request.Disclose && Db)
				{
					const int64 Until = Int(Info,TEXT("until"),MAX_int64);
					// Any intervening commit conservatively expires this permit. The
					// next attempt must resolve custody and the exact link again.
					Result.AllowPart = [Weak=Session, World=Epoch, Serial=Db->GetRevision(), Key, Until,
						Base=Result.Revision, Size=Result.Bytes.Num(), Check=Request.Disclose]
						(const FESQLSession& Serving, const FString& Name, bool Upload, int64 Revision, int32 Total)
					{
						check(IsInGameThread());
						auto Active = Weak.Pin();
						return !Upload && (Total==0 || Total==Size) && Revision==Base &&
							Name.Equals(Key,ESearchCase::CaseSensitive) && Active.Get()==&Serving && Check() &&
							Active->IsOpen() && Active->GetWorldEpoch()==World && Active->GetRevision()==Serial &&
							Active->GetWorldTimeUs()/1000 < Until;
					};
				}
			}
			Reply(MoveTemp(Result));
		}

		void Authorize(bool Complete)
		{
			auto Db = Session.Pin();
			if (!Db || !Db->IsOpen() || Db->GetWorldEpoch()!=Epoch) return Finish(TEXT("closed"));
			Request.bPreview = true;
			Request.Request = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			Request.Now = FMath::Max<int64>(Request.Now,Db->GetWorldTimeUs()/1000);
			Submit(Db.ToSharedRef(),Request,[Self=AsShared(),Complete,Serial=Db->GetRevision()](FESGResult Answer)
			{
				auto Active = Self->Session.Pin();
				if (!Active || !Active->IsOpen() || Self->Epoch!=Active->GetWorldEpoch()) return Self->Finish(TEXT("closed"));
				if (!Answer.bAccepted || Answer.bReplay || Answer.Output.IsEmpty() || Answer.Revision<1)
					return Self->Finish(TEXT("access_denied"));
				// Update can publish several ready jobs before delivering the first
				// callback. Never stamp an earlier preview with a newer commit's serial.
				if (Complete && (Active->GetRevision()!=Serial || (!Self->ExportReply &&
					Active->GetWorldTimeUs()/1000>=Int(*Self->Entries[0],TEXT("until"),MAX_int64))))
					return Self->Finish(TEXT("stale_attachment"));
				if (Complete)
					return Self->Finish(Self->Package.Manifest.Equals(Answer.Output,ESearchCase::CaseSensitive)
						? FString() : FString(TEXT("stale_attachment")));
				// A preview reports the would-be next revision. Export must match the
				// entire committed snapshot, including owners with no attachments.
				Self->Package.ScopeRevision = Answer.Revision-1;
				Self->Package.Manifest = MoveTemp(Answer.Output);
				auto Info = Parse(Self->Package.Manifest);
				if (!Bool(*Info,TEXT("value"))) return Self->Finish(TEXT("access_denied"));
				if (Self->ExportReply)
				{
					Self->Request.ExpectedRevision = Self->Package.ScopeRevision;
					if (!Info->HasTypedField<EJson::Array>(TEXT("attachments"))) return Self->Finish(TEXT("invalid_attachment"));
					for (const auto& Entry : Arr(*Info,TEXT("attachments")))
					{
						if (!Entry || Entry->Type!=EJson::Object) return Self->Finish(TEXT("invalid_attachment"));
						Self->Entries.Add(Entry->AsObject());
					}
				}
				else Self->Entries.Add(Info);
				Self->Fetch();
			});
		}

		void Fetch()
		{
			const int32 Index = Package.Payloads.Num();
			if (Index==Entries.Num()) return Authorize(true);
			auto Db = Session.Pin();
			if (!Db || !Db->IsOpen() || Db->GetWorldEpoch()!=Epoch) return Finish(TEXT("closed"));
			if (Remaining<1) return Finish(TEXT("export_too_large"));
			const auto& Info = *Entries[Index];
			const int64 Revision = Int(Info,TEXT("base"));
			const FString Key = Str(Info,TEXT("key"));
			if (Revision<1 || !FESQLAttachmentStore::ValidKey(Key) || Package.Payloads.Contains(Key)) return Finish(TEXT("missing_attachment"));
			if (Int(Info,TEXT("size"))>Remaining) return Finish(TEXT("export_too_large"));
			auto Query = FESQLAttachmentStore::Fetch(Key,Revision,Remaining);
			Db->Read(MoveTemp(Query),[Self=AsShared(),Key,Revision,Index](FESQLResult Answer)
			{
				if (!Answer.IsSuccess() || Answer.Rows.Num()!=1 || Answer.Rows[0].Num()!=4)
					return Self->Finish(TEXT("missing_attachment"));
				auto& Payload = Answer.Rows[0][3].BlobValue;
				const auto& Entry = *Self->Entries[Index];
				if (Payload.IsEmpty() || Payload.Num()>Self->Remaining || Int(Entry,TEXT("size"),Payload.Num())!=Payload.Num() ||
					!LexToString(FBlake3::HashBuffer(Payload.GetData(),Payload.Num())).Equals(
						Str(Entry,TEXT("digest")),ESearchCase::CaseSensitive)) return Self->Finish(TEXT("stale_attachment"));
				Self->Remaining -= Payload.Num();
				auto& Result = Self->Package.Payloads.Add(Key);
				Result.Revision = Revision;
				Result.Bytes = MoveTemp(Payload);
				Self->Fetch();
			});
		}
	};

	void ExportAttachments(TSharedRef<FESQLSession> Session, FESGRequest Request, int32 ByteLimit,
		TFunction<void(FAttachmentExport)> Reply)
	{
		auto Task = MakeShared<FAttachmentRead>();
		Task->Session = Session;
		Task->Epoch = Session->GetWorldEpoch();
		Task->Remaining = ByteLimit;
		Task->Request = MoveTemp(Request);
		Task->ExportReply = MoveTemp(Reply);
		if (ByteLimit<1 || Task->Request.Resolve || Str(*Parse(Task->Request.Input),TEXT("do"))!=TEXT("item_export_check"))
			return Task->Finish(TEXT("invalid_attachment"));
		Task->Authorize(false);
	}

	void ReadAttachment(TSharedRef<FESQLSession> Session, FESGRequest Request, TFunction<void(FAttachmentResult)> Reply)
	{
		auto Task = MakeShared<FAttachmentRead>();
		Task->Session = Session;
		Task->Epoch = Session->GetWorldEpoch();
		Task->Request = MoveTemp(Request);
		Task->Reply = MoveTemp(Reply);
		if (Task->Request.Resolve || Str(*Parse(Task->Request.Input),TEXT("do")) != TEXT("item_attachment_info"))
			return Task->Finish(TEXT("invalid_attachment"));
		Task->Authorize(false);
	}
}
