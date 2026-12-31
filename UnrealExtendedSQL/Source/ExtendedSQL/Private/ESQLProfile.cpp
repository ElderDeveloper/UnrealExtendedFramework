// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLSession.h"

#include "ESQLFormat.h"
#include "ESQLFileLayer.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/Paths.h"

namespace ESQL::Format
{
	static FESQLResult Invalid(const TCHAR* Reason)
	{
		return FESQLResult::Error(EESQLStatus::InvalidProfile, Reason);
	}

	bool ValidName(const FString& Id)
	{
		if (Id.IsEmpty() || Id.Len() > 64 || Id[0] < 'a' || Id[0] > 'z') return false;
		for (const TCHAR C : Id)
		{
			if ((C < 'a' || C > 'z') && (C < '0' || C > '9') && C != '_') return false;
		}
		return true;
	}

	static bool ValidPath(const FString& Path)
	{
		return !Path.IsEmpty() && !FPaths::IsRelative(Path) && Path.Len() == FCString::Strlen(*Path)
			&& !Path.EndsWith(TEXT("/")) && !Path.EndsWith(TEXT("\\"));
	}

	bool ReadLimit(const FJsonObject& Object, const TCHAR* Name, int32& Out)
	{
		if (!Object.HasField(Name)) return true;
		const TSharedPtr<FJsonValue> Field = Object.TryGetField(Name);
		if (!Field || Field->Type != EJson::Number) return false;
		const double Value = Field->AsNumber();
		if (!(Value >= 1 && Value <= MAX_int32) || static_cast<int32>(Value) != Value) return false;
		Out = static_cast<int32>(Value);
		return true;
	}
}

FESQLResult FESQLProfile::Validate() const
{
	using namespace ESQL::Format;
	if (Format != 1 || !ValidName(Id)) return Invalid(TEXT("Expected a format-1 profile with a snake_case ID."));
	if (!Limits.IsValid() || MaxImageMB < 1 || MaxImageMB > 1024) return Invalid(TEXT("Invalid connection budget."));
	if (MaxResidentBytes < 1 || MaxResidentBytes > 1024LL * 1024 * 1024)
		return Invalid(TEXT("Invalid resident memory budget."));
	TSet<FString> Names;
	for (const FESQLResidentSpec& Spec : Resident)
	{
		if (!ValidName(Spec.Table) || Names.Contains(Spec.Table) || (Spec.bCatalog && CatalogPath.IsEmpty()))
			return Invalid(TEXT("Invalid or ambiguous resident table."));
		Names.Add(Spec.Table);
		TSet<FString> Fields;
		for (const auto& Field : Spec.Lists)
		{
			if (!ValidName(Field) || Fields.Contains(Field)) return Invalid(TEXT("Invalid or repeated list column."));
			Fields.Add(Field);
		}
	}
	for (const FString& Name : Tracked)
	{
		if (Role != EESQLRole::Authority || !ValidName(Name) || Name.StartsWith(TEXT("esql_")) || Names.Contains(Name))
			return Invalid(TEXT("Tracked tables require unique authority table names outside the resident set."));
		Names.Add(Name);
	}
	if (!InitialImagePath.IsEmpty() && (Storage != EESQLStorage::Memory || Role != EESQLRole::Authority ||
		OpenMode != EESQLOpenMode::Create || bManagedWorld || RequiredWorldVersion != 0 || !SnapshotPath.IsEmpty() ||
		!ValidPath(InitialImagePath) || (!CatalogPath.IsEmpty() && FPaths::IsSamePath(InitialImagePath, CatalogPath))))
		return Invalid(TEXT("An initial image requires its own absolute path and a new unmanaged authority memory world."));
	if (!SnapshotPath.IsEmpty() && (Storage != EESQLStorage::Memory || Role != EESQLRole::Authority ||
		!ValidPath(SnapshotPath) || !InitialSchema.IsEmpty() ||
		(!CatalogPath.IsEmpty() && FPaths::IsSamePath(SnapshotPath, CatalogPath))))
		return Invalid(TEXT("Restore requires a separate snapshot and an unseeded memory world."));
	if (InitialSchema.Len() != FCString::Strlen(*InitialSchema) ||
		(!InitialSchema.IsEmpty() && OpenMode != EESQLOpenMode::Create))
		return Invalid(TEXT("Schema creation requires a new database."));
	if (Storage == EESQLStorage::Image)
	{
		if ((Role != EESQLRole::Inspector && Role != EESQLRole::Catalog) || OpenMode != EESQLOpenMode::ReadOnly
			|| !ValidPath(Path) || !CatalogPath.IsEmpty())
			return Invalid(TEXT("An image requires one absolute, read-only catalog or inspection path."));
		return {};
	}
	if (Storage == EESQLStorage::Memory)
	{
		if (OpenMode != EESQLOpenMode::Create || !Path.IsEmpty() ||
			(Role != EESQLRole::Authority && Role != EESQLRole::Replica))
			return Invalid(TEXT("In-memory databases require a new authority or replica session without a path."));
	}
	else if (Storage != EESQLStorage::Durable || Role != EESQLRole::Authority || !ValidPath(Path)
		|| (OpenMode != EESQLOpenMode::Create && OpenMode != EESQLOpenMode::OpenExisting))
	{
		return Invalid(TEXT("A durable database requires an absolute authority path and explicit open intent."));
	}
	if (!CatalogPath.IsEmpty() && (!ValidPath(CatalogPath) || FPaths::IsSamePath(Path, CatalogPath)))
		return Invalid(TEXT("The attached catalog requires its own absolute path."));
	return {};
}

bool FESQLProfile::RequiresNativeFiles() const
{
	return Storage == EESQLStorage::Durable || Role == EESQLRole::Inspector ||
		!SnapshotPath.IsEmpty() || !InitialImagePath.IsEmpty() || bManagedWorld || RequiredWorldVersion != 0;
}

FESQLResult FESQLProfile::CheckSupport() const
{
	check(IsInGameThread());
	FESQLResult Result = Validate();
	if (!Result.IsSuccess()) return Result;
	if (RequiresNativeFiles() && !ESQL::FileLayer::IsSupported())
		return FESQLResult::Error(EESQLStatus::Unsupported, TEXT("This SQL profile requires native file storage."));
	if (!ESQL::FileLayer::RegisterRuntime())
		return FESQLResult::Error(EESQLStatus::Unsupported, TEXT("SQLite file layer unavailable."));
	return {};
}

FESQLResult FESQLProfile::FromJson(const FString& Json, const FString& Database, FESQLProfile& InOutProfile)
{
	using namespace ESQL::Format;
	FEFJsonObject Root;
	if (!UEFJsonLibrary::ParseJsonObject(Json, Root) || !Root.IsValid()) return Invalid(TEXT("Invalid profile JSON."));
	const TSharedPtr<FJsonObject>* Databases = nullptr;
	const TSharedPtr<FJsonObject>* Entry = nullptr;
	FESQLProfile P = InOutProfile;
	FString Mode;
	if (!Root.Object->HasTypedField<EJson::String>(TEXT("id")) || !Root.Object->TryGetStringField(TEXT("id"), P.Id)
		|| !Root.Object->HasField(TEXT("format")) || !ReadLimit(*Root.Object, TEXT("format"), P.Format)
		|| !ValidName(Database) || !Root.Object->TryGetObjectField(TEXT("databases"), Databases)
		|| !(*Databases)->TryGetObjectField(Database, Entry) || !(*Entry)->TryGetStringField(TEXT("storage"), Mode))
		return Invalid(TEXT("Profile is missing id, format or the requested database."));
	if (Mode == TEXT("image")) P.Storage = EESQLStorage::Image;
	else if (Mode == TEXT("memory")) P.Storage = EESQLStorage::Memory;
	else if (Mode == TEXT("durable")) P.Storage = EESQLStorage::Durable;
	else return Invalid(TEXT("Unknown storage mode."));
	const bool bReplica = (*Entry)->HasField(TEXT("replica_of"));
	if (bReplica != (P.Role == EESQLRole::Replica) || (bReplica && !(*Entry)->HasTypedField<EJson::String>(TEXT("replica_of"))))
		return Invalid(TEXT("Profile and requested replica role differ."));
	const TArray<TSharedPtr<FJsonValue>>* Attach = nullptr;
	if ((*Entry)->HasField(TEXT("attach")))
	{
		if (!(*Entry)->TryGetArrayField(TEXT("attach"), Attach) || Attach->Num() != 1 ||
			(*Attach)[0]->Type != EJson::String || (*Attach)[0]->AsString() != TEXT("catalog") || P.CatalogPath.IsEmpty())
			return Invalid(TEXT("Supply one declared catalog attachment."));
		const TSharedPtr<FJsonObject>* Catalog = nullptr;
		FString StorageName;
		if (!(*Databases)->TryGetObjectField(TEXT("catalog"), Catalog) ||
			!(*Catalog)->TryGetStringField(TEXT("storage"), StorageName) || StorageName != TEXT("image"))
			return Invalid(TEXT("The catalog attachment must name an image."));
	}
	else if (!P.CatalogPath.IsEmpty()) return Invalid(TEXT("Undeclared catalog attachment."));
	P.Resident.Reset();
	if (Root.Object->HasField(TEXT("resident")))
	{
		const TArray<TSharedPtr<FJsonValue>>* Declarations;
		if (!Root.Object->TryGetArrayField(TEXT("resident"), Declarations)) return Invalid(TEXT("Invalid resident declarations."));
		for (const auto& Value : *Declarations)
		{
			const TSharedPtr<FJsonObject>* Object;
			FString Qualified, Owner;
			FESQLResidentSpec Spec;
			if (!Value->TryGetObject(Object) || !(*Object)->TryGetStringField(TEXT("table"), Qualified) ||
				!Qualified.Split(TEXT("."), &Owner, &Spec.Table) || !ValidName(Owner) || !ValidName(Spec.Table) ||
				!(*Databases)->HasField(Owner) ||
				((*Object)->HasField(TEXT("lists")) && !(*Object)->TryGetStringArrayField(TEXT("lists"), Spec.Lists)))
				return Invalid(TEXT("Expected a qualified resident table and optional list columns."));
			Spec.bCatalog = Owner == TEXT("catalog") && !P.CatalogPath.IsEmpty();
			if (Owner == Database || Spec.bCatalog) P.Resident.Add(MoveTemp(Spec));
		}
	}
	P.Tracked.Reset();
	if (Root.Object->HasField(TEXT("tracked")))
	{
		TArray<FString> Names;
		if (!Root.Object->TryGetStringArrayField(TEXT("tracked"), Names))
			return Invalid(TEXT("Expected an array of qualified tracked tables."));
		for (const auto& Qualified : Names)
		{
			FString Owner, Table, StorageName;
			const TSharedPtr<FJsonObject>* Source;
			if (!Qualified.Split(TEXT("."), &Owner, &Table) || !ValidName(Owner) || !ValidName(Table) ||
				!(*Databases)->TryGetObjectField(Owner, Source) || (*Source)->HasField(TEXT("replica_of")) ||
				!(*Source)->TryGetStringField(TEXT("storage"), StorageName) || StorageName == TEXT("image"))
				return Invalid(TEXT("Expected a qualified authority table in tracked."));
			if (Owner == Database) P.Tracked.Add(Table);
		}
	}
	if (Root.Object->HasField(TEXT("budgets")))
	{
		const TSharedPtr<FJsonObject>* Budgets = nullptr;
		if (!Root.Object->TryGetObjectField(TEXT("budgets"), Budgets) || !ReadLimit(**Budgets, TEXT("image_mb"), P.MaxImageMB)
			|| !ReadLimit(**Budgets, TEXT("queue_depth"), P.Limits.MaxQueueDepth)
			|| !ReadLimit(**Budgets, TEXT("max_rows"), P.Limits.MaxRows)
			|| !ReadLimit(**Budgets, TEXT("max_result_bytes"), P.Limits.MaxResultBytes)
			|| !ReadLimit(**Budgets, TEXT("read_steps"), P.Limits.MaxReadSteps)
			|| !ReadLimit(**Budgets, TEXT("max_statements"), P.Limits.MaxStatements)
			|| !ReadLimit(**Budgets, TEXT("command_steps"), P.Limits.MaxCommandSteps)
			|| !ReadLimit(**Budgets, TEXT("read_timeout_ms"), P.Limits.ReadTimeoutMs))
			return Invalid(TEXT("Storage and execution budgets must be positive integers."));
		if ((*Budgets)->HasField(TEXT("resident_mb")))
		{
			int32 MB = 0;
			if (!ReadLimit(**Budgets, TEXT("resident_mb"), MB) || MB > 1024)
				return Invalid(TEXT("Expected a resident memory budget of 1 to 1024 MiB."));
			P.MaxResidentBytes = MB * 1024LL * 1024;
		}
	}
	FESQLResult Result = P.Validate();
	if (Result.IsSuccess()) InOutProfile = MoveTemp(P);
	return Result;
}
