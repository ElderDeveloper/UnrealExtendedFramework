// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLAttachmentComponent.h"

FString FESQLAttachmentStore::Schema()
{
	return TEXT("CREATE TABLE sql_attachment_index(attachment_key TEXT PRIMARY KEY,")
		TEXT("revision INTEGER NOT NULL CHECK(revision>0),stamp TEXT NOT NULL,")
		TEXT("byte_count INTEGER NOT NULL CHECK(byte_count BETWEEN 1 AND 8388608)) STRICT;")
		TEXT("CREATE TABLE sql_attachment_data(attachment_key TEXT PRIMARY KEY REFERENCES sql_attachment_index(attachment_key) ON DELETE CASCADE,")
		TEXT("payload BLOB NOT NULL CHECK(length(payload) BETWEEN 1 AND 8388608)) STRICT;");
}

bool FESQLAttachmentStore::ValidKey(const FString& Key)
{
	return !Key.IsEmpty() && Key.Len() <= 128 && Key.Len() == FCString::Strlen(*Key);
}

bool FESQLAttachmentStore::AppendPut(FESQLCommand& Command, const FString& Key, int64 BaseRevision, TArray<uint8> Bytes)
{
	if (!ValidKey(Key) || Bytes.IsEmpty() || Bytes.Num() > MaxBytes || BaseRevision < 0 || BaseRevision == MAX_int64) return false;

	auto& Index = Command.Statements.AddDefaulted_GetRef();
	Index.ExpectedChanges = 1;
	Index.RefusalReason = TEXT("Attachment revision conflict");
	Index.Parameters.Add(TEXT("key"), FESQLValue::Text(Key));
	Index.Parameters.Add(TEXT("stamp"), FESQLValue::Text(FGuid::NewGuid().ToString()));
	Index.Parameters.Add(TEXT("size"), FESQLValue::Integer(Bytes.Num()));
	if (!BaseRevision)
	{
		Index.Sql = TEXT("INSERT INTO main.sql_attachment_index(attachment_key,revision,stamp,byte_count) ")
			TEXT("VALUES(:key,1,:stamp,:size) ON CONFLICT(attachment_key) DO NOTHING");
	}
	else
	{
		Index.Sql = TEXT("UPDATE main.sql_attachment_index SET revision=revision+1,stamp=:stamp,byte_count=:size ")
			TEXT("WHERE attachment_key=:key AND revision=:base");
		Index.Parameters.Add(TEXT("base"), FESQLValue::Integer(BaseRevision));
	}

	auto& Data = Command.Statements.AddDefaulted_GetRef();
	Data.Sql = TEXT("INSERT INTO main.sql_attachment_data(attachment_key,payload) VALUES(:key,:data) ")
		TEXT("ON CONFLICT(attachment_key) DO UPDATE SET payload=excluded.payload");
	Data.Parameters.Add(TEXT("key"), FESQLValue::Text(Key));
	Data.Parameters.Add(TEXT("data"), FESQLValue::Blob(MoveTemp(Bytes)));
	Data.ExpectedChanges = 1;
	return true;
}

FESQLStatement FESQLAttachmentStore::Fetch(const FString& Key, int64 Revision, int32 Limit, const FGuid& CachedStamp)
{
	FESQLStatement Query;
	Query.Sql = TEXT("SELECT i.revision,i.stamp,i.byte_count,CASE WHEN i.stamp<>:stamp THEN d.payload END ")
		TEXT("FROM main.sql_attachment_index AS i JOIN main.sql_attachment_data AS d USING(attachment_key) ")
		TEXT("WHERE i.attachment_key=:key AND (:revision=0 OR i.revision=:revision) ")
		TEXT("AND i.byte_count BETWEEN 1 AND :limit AND length(d.payload)=i.byte_count");
	Query.Parameters.Add(TEXT("key"), FESQLValue::Text(Key));
	Query.Parameters.Add(TEXT("revision"), FESQLValue::Integer(Revision));
	Query.Parameters.Add(TEXT("limit"), FESQLValue::Integer(FMath::Min(MaxBytes, Limit)));
	Query.Parameters.Add(TEXT("stamp"), FESQLValue::Text(CachedStamp.IsValid() ? CachedStamp.ToString() : FString()));
	return Query;
}
