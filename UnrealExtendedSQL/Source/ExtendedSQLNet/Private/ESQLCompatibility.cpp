// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLCompatibility.h"

#include "ESQLFormat.h"
#include "ESQLSubsystem.h"
#include "Hash/Blake3.h"
#include "Misc/ByteSwap.h"

namespace ESQL::Compatibility
{
	constexpr int32 MaxTables = 64;

	static bool DigestValid(const FString& Value)
	{
		if (Value.Len() != 64) return false;
		for (const TCHAR C : Value) if (!FChar::IsHexDigit(C)) return false;
		return true;
	}

	// Length-prefixed UTF-8 and little-endian numbers keep the digest independent of platform and map iteration.
	struct FDigest
	{
		FBlake3 Hash;

		void Integer(uint64 Value)
		{
			const uint64 LE = INTEL_ORDER64(Value);
			Hash.Update(&LE, sizeof(LE));
		}

		void Text(const FString& Value)
		{
			const FTCHARToUTF8 UTF8(*Value, Value.Len());
			Integer(UTF8.Length());
			if (UTF8.Length()) Hash.Update(UTF8.Get(), UTF8.Length());
		}

		bool Cell(const FESQLValue& Value)
		{
			Integer(static_cast<uint8>(Value.Type));
			switch (Value.Type)
			{
				case EESQLType::Null: break;
				case EESQLType::Integer: Integer(Value.IntegerValue); break;
				case EESQLType::Real:
				{
					uint64 Bits;
					FMemory::Memcpy(&Bits, &Value.RealValue, sizeof(Bits));
					Integer(Bits);
					break;
				}
				case EESQLType::Text: Text(Value.TextValue); break;
				case EESQLType::Blob:
					Integer(Value.BlobValue.Num());
					if (!Value.BlobValue.IsEmpty()) Hash.Update(Value.BlobValue.GetData(), Value.BlobValue.Num());
					break;
				default: return false;
			}
			return true;
		}
	};

}

bool FESQLCatalogManifest::IsValid() const
{
	using ESQL::Compatibility::DigestValid;
	if (Tables.IsEmpty() || Tables.Num() > ESQL::Compatibility::MaxTables ||
		(Parts.Num() && Parts.Num() != Tables.Num())) return false;
	for (const auto& Pair : Tables)
	{
		if (!ESQL::Format::ValidName(Pair.Key) || !DigestValid(Pair.Value)) return false;
		if (Parts.Num())
		{
			const auto* Info = Parts.Find(Pair.Key);
			if (!Info || !DigestValid(Info->Definition) || !DigestValid(Info->Indexes) ||
				!DigestValid(Info->Triggers) || !DigestValid(Info->Rows)) return false;
		}
	}
	return true;
}

FString FESQLCatalogManifest::Encode() const
{
	if (!IsValid()) return {};
	TArray<FString> Names;
	Tables.GetKeys(Names);
	Names.Sort();
	FString Wire(Parts.IsEmpty() ? TEXT("1|") : TEXT("2|"));
	for (const auto& Name : Names)
	{
		Wire += Name + TEXT("=") + Tables.FindChecked(Name);
		if (const auto* D = Parts.Find(Name))
			Wire += TEXT(",") + D->Definition + TEXT(",") + D->Indexes + TEXT(",") + D->Triggers + TEXT(",") + D->Rows;
		Wire += TEXT("|");
	}
	return Wire;
}

bool FESQLCatalogManifest::Decode(const FString& Wire, FESQLCatalogManifest& Out)
{
	Out = {};
	const bool bSchema = Wire.StartsWith(TEXT("2|"));
	if (Wire.Len() > MaxWireCharacters || (!bSchema && !Wire.StartsWith(TEXT("1|"))) ||
		!Wire.EndsWith(TEXT("|")) || Wire.Len() != FCString::Strlen(*Wire)) return false;
	FESQLCatalogManifest Parsed;
	int32 Offset = 2;
	while (Offset < Wire.Len())
	{
		const int32 End = Wire.Find(TEXT("|"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Offset);
		FString Name, Digest;
		if (End == INDEX_NONE || Parsed.Tables.Num() >= ESQL::Compatibility::MaxTables ||
			!Wire.Mid(Offset, End - Offset).Split(TEXT("="), &Name, &Digest) || Parsed.Tables.Contains(Name)) return false;
		if (bSchema)
		{
			if (Digest.Len() != 324) return false;
			TArray<FString> Fields;
			if (Digest.ParseIntoArray(Fields, TEXT(","), false) != 5) return false;
			Digest = Fields[0];
			auto& Detail = Parsed.Parts.Add(Name);
			Detail.Definition = Fields[1];
			Detail.Indexes = Fields[2];
			Detail.Triggers = Fields[3];
			Detail.Rows = Fields[4];
		}
		Parsed.Tables.Add(Name, Digest);
		Offset = End + 1;
	}
	if (!Parsed.IsValid()) return false;
	Out = MoveTemp(Parsed);
	return true;
}

static bool FingerprintImagesInternal(TConstArrayView<FESQLTableImage> Images, const FESQLResult* Objects,
	FESQLCatalogManifest& Manifest, FString& Error)
{
	using namespace ESQL::Compatibility;
	Manifest = {};
	Error = TEXT("Expected 1 to 64 distinct, named public tables with complete rows.");
	if (Images.IsEmpty() || Images.Num() > MaxTables) return false;
	FESQLCatalogManifest Built;
	for (const auto& Image : Images)
	{
		if (!ESQL::Format::ValidName(Image.Table) || Built.Tables.Contains(Image.Table) || Image.Columns.IsEmpty()) return false;
		FDigest Table;
		Table.Text(TEXT("ESQL.Table.1"));
		Table.Text(Image.Table);
		for (const auto* Names : { &Image.Columns, &Image.Keys })
		{
			Table.Integer(Names->Num());
			for (const auto& Name : *Names) Table.Text(Name);
		}
		TArray<FBlake3Hash> Digests;
		Digests.Reserve(Image.Rows.Num());
		for (const auto& Row : Image.Rows)
		{
			if (Row.Num() != Image.Columns.Num()) return false;
			FDigest Digest;
			for (const auto& Value : Row) if (!Digest.Cell(Value)) return false;
			Digests.Add(Digest.Hash.Finalize());
		}
		Digests.Sort();
		Table.Integer(Digests.Num());
		for (const auto& Digest : Digests) Table.Hash.Update(Digest.GetBytes(), sizeof(FBlake3Hash::ByteArray));
		Built.Tables.Add(Image.Table, LexToString(Table.Hash.Finalize()));
		if (Objects)
		{
			auto& Parts = Built.Parts.Add(Image.Table);
			FDigest Definition, Indexes, Triggers, Rows;
			bool bFound = false;
			for (const auto& Row : Objects->Rows)
			{
				if (Row.Num() != 4) return false;
				if (!Row[0].TextValue.Equals(Image.Table)) continue;
				const auto& Type = Row[1].TextValue;
				auto& Section = Type == TEXT("table") ? Definition : Type == TEXT("index") ? Indexes : Triggers;
				Section.Text(Row[2].TextValue);
				Section.Text(Row[3].TextValue);
				bFound |= Type == TEXT("table");
			}
			if (!bFound)
			{
				Error = TEXT("Missing catalog table definition for ") + Image.Table;
				return false;
			}
			for (const auto& Digest : Digests) Rows.Hash.Update(Digest.GetBytes(), sizeof(FBlake3Hash::ByteArray));
			Parts.Definition = LexToString(Definition.Hash.Finalize());
			Parts.Indexes = LexToString(Indexes.Hash.Finalize());
			Parts.Triggers = LexToString(Triggers.Hash.Finalize());
			Parts.Rows = LexToString(Rows.Hash.Finalize());
		}
	}
	Manifest = MoveTemp(Built);
	Error.Reset();
	return true;
}

bool UESQLCompatibility::FingerprintImages(TConstArrayView<FESQLTableImage> Images, FESQLCatalogManifest& Manifest, FString& Error)
{
	return FingerprintImagesInternal(Images, nullptr, Manifest, Error);
}

bool UESQLCompatibility::FingerprintSQLTables(UObject* WorldContextObject, const FString& ProfileId, const TArray<FString>& PublicTables,
	FESQLCatalogManifest& Manifest, FString& Error)
{
	const auto Session = UESQLSubsystem::FindOpenSession(WorldContextObject, ProfileId);
	TArray<FESQLTableImage> Images;
	if (!Session || PublicTables.IsEmpty() || PublicTables.Num() > ESQL::Compatibility::MaxTables ||
		!Session->CaptureResidents(PublicTables, Images))
	{
		Manifest = {};
		Error = TEXT("Expected 1 to 64 public resident tables in an open SQL session.");
		return false;
	}
	return FingerprintImages(Images, Manifest, Error);
}

bool UESQLCompatibility::FingerprintSQLCatalog(const FString& CatalogPath, const TArray<FString>& PublicTables,
	FESQLCatalogManifest& Manifest, FString& Error)
{
	Manifest = {};
	if (PublicTables.IsEmpty() || PublicTables.Num() > ESQL::Compatibility::MaxTables)
	{
		Error = TEXT("Expected 1 to 64 public catalog tables.");
		return false;
	}
	FESQLProfile Profile;
	Profile.Id = TEXT("catalog_preflight");
	Profile.Role = EESQLRole::Catalog;
	Profile.Storage = EESQLStorage::Image;
	Profile.OpenMode = EESQLOpenMode::ReadOnly;
	Profile.Path = CatalogPath;
	Profile.Limits.MaxRows = 4096;
	Profile.Limits.MaxReadSteps = 1000000;
	// The step limit bounds this read. The clock would also count the time that a busy loading screen takes away.
	Profile.Limits.ReadTimeoutMs = 10000;
	for (const auto& Table : PublicTables) Profile.Resident.Add({Table, {}, false});
	TSharedPtr<FESQLSession> Session;
	const auto Opened = FESQLSession::Open(Profile, Session);
	if (!Opened.IsSuccess())
	{
		Error = Opened.Message;
		return false;
	}
	TArray<FESQLTableImage> Images;
	const bool bOK = Session->CaptureResidents(PublicTables, Images);
	FESQLStatement Query;
	Query.Sql = TEXT("SELECT tbl_name,type,name,sql FROM main.sqlite_schema WHERE type IN ('table','trigger','index') ")
		TEXT("AND sql IS NOT NULL AND tbl_name IN (");
	for (int32 I = 0; I < PublicTables.Num(); ++I)
	{
		const FString Key = FString::Printf(TEXT("t%d"), I);
		if (I) Query.Sql += TEXT(",");
		Query.Sql += TEXT(":") + Key;
		Query.Parameters.Add(Key, FESQLValue::Text(PublicTables[I]));
	}
	Query.Sql += TEXT(") ORDER BY tbl_name,type,name");
	FESQLResult Objects;
	Session->Read(MoveTemp(Query), [&](FESQLResult Value){ Objects = MoveTemp(Value); });
	// Closing this private catalog drains the read before the capture goes out of scope.
	Session->Close();
	if (!bOK || !Objects.IsSuccess())
	{
		Error = bOK ? Objects.Message : TEXT("Cannot read the selected catalog tables.");
		return false;
	}
	return FingerprintImagesInternal(Images, &Objects, Manifest, Error);
}

FESQLCatalogReport UESQLCompatibility::CompareSQLTables(const FESQLCatalogManifest& Host, const FESQLCatalogManifest& Guest)
{
	FESQLCatalogReport Report;
	if (!Host.IsValid() || !Guest.IsValid()) return Report;
	Report.bCompared = true;
	Report.bComparedSchema = !Host.Parts.IsEmpty() && !Guest.Parts.IsEmpty();
	for (const auto& Pair : Host.Tables)
	{
		const auto* Local = Guest.Tables.Find(Pair.Key);
		if (!Local) Report.MissingOnGuest.Add(Pair.Key);
		else
		{
			bool bChanged = *Local != Pair.Value;
			if (Report.bComparedSchema)
			{
				const auto& A = Host.Parts.FindChecked(Pair.Key);
				const auto& B = Guest.Parts.FindChecked(Pair.Key);
				const auto Compare = [&](const FString& First, const FString& Second, TArray<FString>& List)
				{
					if (First != Second) { List.Add(Pair.Key); bChanged = true; }
				};
				Compare(A.Definition, B.Definition, Report.ChangedDefinitions);
				Compare(A.Indexes, B.Indexes, Report.ChangedIndexes);
				Compare(A.Triggers, B.Triggers, Report.ChangedTriggers);
				Compare(A.Rows, B.Rows, Report.ChangedRows);
			}
			if (bChanged) Report.Changed.Add(Pair.Key);
		}
	}
	for (const auto& Pair : Guest.Tables)
		if (!Host.Tables.Contains(Pair.Key)) Report.ExtraOnGuest.Add(Pair.Key);
	Report.MissingOnGuest.Sort();
	Report.ExtraOnGuest.Sort();
	Report.Changed.Sort();
	Report.ChangedDefinitions.Sort();
	Report.ChangedIndexes.Sort();
	Report.ChangedTriggers.Sort();
	Report.ChangedRows.Sort();
	return Report;
}
