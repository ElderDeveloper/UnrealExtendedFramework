// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLPropertyData.h"
#include "ESQLReferenceLibrary.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "Engine/Blueprint.h"
#include "Engine/DataTable.h"
#include "Engine/Level.h"
#include "Engine/LevelScriptBlueprint.h"
#include "Engine/World.h"
#include "Misc/EngineVersionComparison.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"

namespace ESQL::Properties
{
	namespace
	{
		const FName RegistryKey(TEXT("ExtendedSQLRows"));
		FDelegateHandle TagsHandle, MovedHandle;

		/** Most types cannot hold a row reference. Skip their values instead of walking every struct in an asset. */
		bool CanHold(const UStruct* Type, TMap<const UStruct*, bool>& Known)
		{
			if (Type == FESQLRowRef::StaticStruct()) return true;
			if (const bool* Answer = Known.Find(Type)) return *Answer;
			Known.Add(Type, true); // A type that contains itself is walked.
			bool bHolds = false;
			for (TFieldIterator<FProperty> It(Type); It && !bHolds; ++It)
			{
				TArray<FField*> Fields{*It};
				It->GetInnerFields(Fields);
				for (const FField* Field : Fields)
					if (const auto* Struct = CastField<FStructProperty>(Field)) bHolds |= CanHold(Struct->Struct, Known);
			}
			return Known.Add(Type, bHolds);
		}

		void AddReferences(FAssetRegistryTagsContext Context)
		{
			const UObject* Asset = Context.GetObject();
			if (!Asset || Asset->HasAnyFlags(RF_ClassDefaultObject)) return;
			TSet<FString> Refs;
			auto Add = [&Refs](const FESQLRowRef& Row)
			{
				if (Row.IsSet() && !Row.Table.IsEmpty()) Refs.Add(Token(Row));
			};
			TMap<const UStruct*, bool> Known;
			auto Scan = [&Add, &Known](const UStruct* Struct, const void* Address)
			{
				if (!Struct || !Address || !CanHold(Struct, Known)) return;
				for (TPropertyValueIterator<FStructProperty> It(Struct, Address); It; ++It)
					if (It->Key->Struct == FESQLRowRef::StaticStruct() && !It->Key->HasAnyPropertyFlags(CPF_Transient))
						Add(*static_cast<const FESQLRowRef*>(It->Value));
			};
			// Components, their Blueprint templates and other instanced objects live inside the asset.
			auto ScanObject = [&Scan](const UObject* Root)
			{
				if (!Root) return;
				Scan(Root->GetClass(), Root);
#if UE_VERSION_OLDER_THAN(5, 8, 0)
				constexpr bool Nested = true;
#else
				constexpr auto Nested = EGetObjectsFlags::IncludeNestedObjects;
#endif
				ForEachObjectWithOuter(Root, [&Scan](UObject* Inner)
				{
					if (!Inner->HasAnyFlags(RF_Transient)) Scan(Inner->GetClass(), Inner);
				}, Nested, RF_NoFlags, EInternalObjectFlags::Garbage);
			};
			ScanObject(Asset);
			const UBlueprint* Blueprint = Cast<UBlueprint>(Asset);
			if (const auto* World = Cast<UWorld>(Asset); World && World->PersistentLevel)
				Blueprint = World->PersistentLevel->GetLevelScriptBlueprint(true);
			if (Blueprint)
			{
				if (UClass* Generated = Blueprint->GeneratedClass)
				{
					ScanObject(Generated);
					ScanObject(Generated->GetDefaultObject(false));
				}
				TArray<UEdGraph*> Graphs;
				Blueprint->GetAllGraphs(Graphs);
				for (const auto* Graph : Graphs)
				{
					if (!Graph) continue;
					for (const UEdGraphNode* Node : Graph->Nodes)
					{
						if (!Node) continue;
						for (const auto* Pin : Node->Pins)
						{
							if (!Pin || Pin->PinType.PinSubCategoryObject != FESQLRowRef::StaticStruct() ||
								Pin->PinType.IsContainer() || Pin->DefaultValue.IsEmpty()) continue;
							FESQLRowRef Value;
							if (ReadReference(Pin->DefaultValue, Value)) Add(Value);
						}
					}
				}
			}
			else if (const auto* Table = Cast<UDataTable>(Asset))
			{
				for (const auto& Pair : Table->GetRowMap()) Scan(Table->GetRowStruct(), Pair.Value);
			}
			if (Refs.IsEmpty()) return;
			auto Sorted = Refs.Array();
			Sorted.Sort();
			Context.AddTag(UObject::FAssetRegistryTag(RegistryKey, TEXT("|") + FString::Join(Sorted, TEXT("|")) +
				TEXT("|"), UObject::FAssetRegistryTag::TT_Hidden));
		}

		TArray<FString> DeepReferences(const FCatalog& Catalog, const FESQLRowRef& Ref)
		{
			const FString& Name = Ref.Table;
			TArray<FString> Found = FindReferences(Ref);
			TArray<FString> Links;
			Catalog.Links.MultiFind(Token(Ref), Links);
			Found.Append(Links);
			const FTable* TargetTable = Catalog.Tables.Find(Name);
			const FValues* TargetRow = nullptr;
			if (TargetTable)
			{
				for (const auto& Row : TargetTable->Page->GetArrayField(TEXT("rows")))
					if (Exact(RowKey(TargetTable->Project(Row->AsArray(), TargetTable->Keys)), Ref.Key))
					{
						TargetRow = &Row->AsArray();
						break;
					}
			}
			for (const auto& Pair : Catalog.Tables)
			{
				const FTable& Table = Pair.Value;
				const FValues* ForeignKeys;
				if (!TargetRow || !Table.Metadata->TryGetArrayField(TEXT("foreign_keys"), ForeignKeys)) continue;
				for (const auto& Item : *ForeignKeys)
				{
					const auto Link = Item->AsObject();
					TArray<FString> Columns, Target;
					if (!Exact(Read(*Link, TEXT("table")), Name) ||
						!Link->TryGetStringArrayField(TEXT("columns"), Columns) ||
						!Link->TryGetStringArrayField(TEXT("target"), Target)) continue;
					const FValues Expected = TargetTable->Project(*TargetRow, Target);
					if (Expected.IsEmpty()) continue;
					for (const auto& Row : Table.Page->GetArrayField(TEXT("rows")))
					{
						const FValues Source = Table.Project(Row->AsArray(), Columns);
						if (Exact(RowKey(Source), RowKey(Expected)))
							Found.Add(Pair.Key + TEXT(" [") + RowKey(Table.Project(Row->AsArray(), Table.Keys)) +
								TEXT("]  /  ") + FString::Join(Columns, TEXT(", ")));
					}
				}
			}
			Found.Sort();
			return Found;
		}

		TSharedRef<SWidget> ReferencesMenu(const FESQLWorkbench& Bench, const FString& Name, const FValues& Key)
		{
			FCatalog Catalog;
			FString Error;
			if (!Catalog.Load(Bench, Error)) return SNew(STextBlock).Text(FText::FromString(Error));
			FESQLRowRef Ref;
			Ref.Profile = Catalog.Profile;
			Ref.Table = Name;
			Ref.Key = RowKey(Key);
			Ref.bHasKey = true;
			TArray<FString> Found = DeepReferences(Catalog, Ref);
			if (Found.IsEmpty()) Found.Add(TEXT("No matching SQL rows or indexed assets."));
			Found.Add(TEXT("Saved assets report literal references. Dynamic strings are not indexed."));
			return SNew(SBox).WidthOverride(500).MaxDesiredHeight(380)
				[SNew(SScrollBox) + SScrollBox::Slot()
				[SNew(STextBlock).Text(FText::FromString(FString::Join(Found, TEXT("\n")))).AutoWrapText(true)]];
		}
	}

	void RegisterReferences()
	{
		TagsHandle = UObject::FAssetRegistryTag::OnGetExtraObjectTagsWithContext.AddStatic(&AddReferences);
		auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		MovedHandle = Registry.OnAssetRenamed().AddStatic(&OnMoved);
	}

	void UnregisterReferences()
	{
		UObject::FAssetRegistryTag::OnGetExtraObjectTagsWithContext.Remove(TagsHandle);
		if (auto* Module = FModuleManager::GetModulePtr<FAssetRegistryModule>(TEXT("AssetRegistry")))
			if (auto* Registry = Module->TryGet()) Registry->OnAssetRenamed().Remove(MovedHandle);
	}

	TArray<FString> FindReferences(const FESQLRowRef& Row)
	{
		FARFilter Filter;
		Filter.TagsAndValues.Add(RegistryKey, TOptional<FString>());
		TArray<FAssetData> Assets;
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().GetAssets(Filter, Assets);
		TArray<FString> Found;
		const FString Query = TEXT("|") + Token(Row) + TEXT("|");
		for (const auto& Asset : Assets)
		{
			FString Tags;
			if (Asset.GetTagValue(RegistryKey, Tags) && Tags.Contains(Query, ESearchCase::CaseSensitive))
				Found.Add(Asset.GetSoftObjectPath().ToString());
		}
		Found.Sort();
		return Found;
	}
}

bool UESQLReferenceLibrary::FindSQLDeepReferences(const FESQLRowRef& Row, TArray<FString>& Locations, FString& Error)
{
	Locations.Reset();
	Error.Reset();
	if (!Row.IsSet() || Row.Table.IsEmpty())
	{
		Error = TEXT("Supply a SQL table and a row key.");
		return false;
	}
	const auto Catalog = ESQL::Properties::Lookup(Row.Profile, Error);
	if (!Catalog) return false;
	auto Resolved = Row;
	Resolved.Profile = Catalog->Profile;
	Locations = ESQL::Properties::DeepReferences(*Catalog, Resolved);
	return true;
}

TSharedRef<SWidget> ESQL::MakeReferenceBrowser(const FESQLWorkbench& Workbench, const FString& Table,
	const TArray<TSharedPtr<FJsonValue>>& Key)
{
	return SNew(SComboButton).OnGetMenuContent_Lambda([Workbench, Table, Key]
		{ return Properties::ReferencesMenu(Workbench, Table, Key); })
		.ButtonContent()[SNew(STextBlock).Text(FText::FromString(TEXT("Find references")))];
}
