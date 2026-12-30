// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLProperties.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Blueprint/BlueprintSupport.h"
#include "ESQLPropertyData.h"
#include "GameplayTagsManager.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "PropertyCustomizationHelpers.h"
#include "ThumbnailRendering/ThumbnailManager.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace ESQL::Properties
{
	namespace
	{
		bool IsSupported(const FString& Type)
		{
			return Type == TEXT("asset") || Type == TEXT("class") || Type == TEXT("enum") ||
				Type == TEXT("tag") || Type == TEXT("localized");
		}

		UClass* BoundClass(const FJsonObject& Spec)
		{
			const TCHAR* Field = Read(Spec, TEXT("type")) == TEXT("asset") ? TEXT("class") : TEXT("base");
			const FString Path = Read(Spec, Field);
			if (Path.IsEmpty()) return UObject::StaticClass();
			if (!FPackageName::IsValidObjectPath(Path)) return nullptr;
			return FSoftClassPath(Path).ResolveClass();
		}

		bool ValidPath(const FString& Path, bool bClass, const UClass* Required, TSet<FName>* Packages)
		{
			if (!Required || !FPackageName::IsValidObjectPath(Path)) return false;
			const FSoftObjectPath Soft(Path);
			if (Soft.IsSubobject()) return false;
			if (bClass && Path.StartsWith(TEXT("/Script/")))
			{
				const UClass* Class = FSoftClassPath(Path).ResolveClass();
				return Class && Class->IsChildOf(Required) && Exact(Class->GetPathName(), Path);
			}
			auto& Registry = IAssetRegistry::GetChecked();
			FString ObjectPath = Path;
			if (bClass && !ObjectPath.RemoveFromEnd(TEXT("_C"), ESearchCase::CaseSensitive)) return false;
			const FAssetData Data = Registry.GetAssetByObjectPath(FSoftObjectPath(ObjectPath));
			if (!Data.IsValid() || Data.IsRedirector() || !Exact(Data.GetObjectPathString(), ObjectPath)) return false;
			FTopLevelAssetPath Actual = Data.AssetClassPath;
			if (bClass)
			{
				FString Generated;
				if (!Data.GetTagValue(FBlueprintTags::GeneratedClassPath, Generated) ||
					!Exact(FPackageName::ExportTextPathToObjectPath(Generated), Path)) return false;
				Actual = Soft.GetAssetPath();
			}
			if (Required != UObject::StaticClass() && Actual != Required->GetClassPathName())
			{
				TArray<FTopLevelAssetPath> Parents;
				if (!Registry.GetAncestorClassNames(Actual, Parents) || !Parents.Contains(Required->GetClassPathName())) return false;
			}
			if (Packages) Packages->Add(Data.PackageName);
			return true;
		}

		FDocument MakeCell(const FString& Value, bool bNull = false)
		{
			const auto Cell = MakeShared<FJsonObject>();
			Cell->SetStringField(TEXT("type"), bNull ? TEXT("null") : TEXT("text"));
			Cell->SetStringField(TEXT("value"), bNull ? FString() : Value);
			return Cell;
		}

		TSharedRef<SWidget> Message(const FString& Text)
		{
			return SNew(STextBlock).Text(FText::FromString(Text)).AutoWrapText(true);
		}

		bool LoadPreview(const FJsonObject& Preview, FCatalog& Catalog, FString& Error)
		{
			const FDocument *State, *Metadata, *Tables;
			if (!Preview.TryGetObjectField(TEXT("candidate"), State) ||
				!(*State)->TryGetObjectField(TEXT("tables"), Tables) ||
				!Preview.TryGetObjectField(TEXT("candidate_metadata"), Metadata))
			{
				Error = TEXT("Preview omitted the merged catalog or its metadata.");
				return false;
			}
			for (const auto& Pair : (*Tables)->Values)
			{
				const FDocument* Spec;
				const FString TableName(Pair.Key);
				if (!(*Metadata)->TryGetObjectField(TableName, Spec))
				{
					Error = TEXT("Missing metadata for ") + TableName;
					return false;
				}
				const auto Data = MakeShared<FJsonObject>(*Pair.Value->AsObject());
				Data->SetObjectField(TEXT("metadata"), *Spec);
				Catalog.Tables.Add(TableName, FTable(Data));
			}
			return true;
		}
	}

	TArray<FChoice> Names(const FJsonObject& Spec)
	{
		TArray<FChoice> Result;
		if (Read(Spec, TEXT("type")) == TEXT("enum"))
		{
			const FString Path = Read(Spec, TEXT("enum"));
			if (!FPackageName::IsValidObjectPath(Path)) return Result;
			const auto* Enum = FindObject<UEnum>(nullptr, *Path);
			if (!Enum) return Result;
			for (int32 I = 0; I < Enum->NumEnums(); ++I)
			{
				const FString Name = Enum->GetNameStringByIndex(I);
				if (Enum->HasMetaData(TEXT("Hidden"), I) ||
					(I == Enum->NumEnums() - 1 && Name.EndsWith(TEXT("_MAX")))) continue;
				Result.Add(FChoice{Name, Name + TEXT("  |  ") + Enum->GetDisplayNameTextByIndex(I).ToString(), {}, false});
			}
		}
		else
		{
			const FString Root = Read(Spec, TEXT("root"));
			FGameplayTagContainer All;
			UGameplayTagsManager::Get().RequestAllGameplayTags(All, true);
			for (const FGameplayTag& Tag : All)
			{
				const FString Name = Tag.ToString();
				if (Root.IsEmpty() || Exact(Root, Name) || Name.StartsWith(Root + TEXT("."), ESearchCase::CaseSensitive))
					Result.Add(FChoice{Name, Name, {}, false});
			}
			Result.Sort([](const FChoice& A, const FChoice& B) { return A.Value < B.Value; });
		}
		return Result;
	}

	bool HoldsPath(const FJsonObject& Spec, const FString& Path)
	{
		const UClass* Required = BoundClass(Spec);
		return Required && ValidPath(Path, Read(Spec, TEXT("type")) == TEXT("class"), Required, nullptr);
	}

	TSharedRef<SWidget> PathPicker(const FJsonObject& Spec, const FString& Path, bool bOptional, TFunction<void(const TOptional<FString>&)> Set)
	{
		UClass* Required = BoundClass(Spec);
		if (!Required) return Message(TEXT("Unknown Unreal class in column metadata."));
		const bool bValid = HoldsPath(Spec, Path);
		if (Read(Spec, TEXT("type")) == TEXT("class"))
			return SNew(SClassPropertyEntryBox).MetaClass(Required).AllowNone(bOptional)
				.SelectedClass_Lambda([bValid, Path]() -> const UClass* { return bValid ? FSoftClassPath(Path).ResolveClass() : nullptr; })
				.OnSetClass_Lambda([Set](const UClass* Chosen) { Set(Chosen ? TOptional<FString>(Chosen->GetPathName()) : TOptional<FString>()); });
		return SNew(SObjectPropertyEntryBox).AllowedClass(Required).AllowClear(bOptional)
			.DisplayThumbnail(true).ThumbnailPool(UThumbnailManager::Get().GetSharedThumbnailPool())
			.ObjectPath(bValid ? Path : FString())
			.OnObjectChanged_Lambda([Set](const FAssetData& Data) { Set(Data.IsValid() ? TOptional<FString>(Data.GetObjectPathString()) : TOptional<FString>()); });
	}
}

bool ESQL::ValidateProperties(const FESQLWorkbench& Workbench, FString& Error, TSet<FName>* CookPackages,
	const FJsonObject* Preview, TFunction<void(const FString&, const FString&)> InspectText)
{
	using namespace Properties;
	FCatalog Catalog;
	Error.Reset();
	TSet<FName> Packages;
	if (Preview ? !LoadPreview(*Preview, Catalog, Error) : !Catalog.Load(Workbench, Error)) return false;
	for (const auto& Pair : Catalog.Tables)
	{
		const FTable& Table = Pair.Value;
		for (int32 I = 0; I < Table.Columns.Num(); ++I)
		{
			const FJsonObject* Spec = Table.Descriptor(Table.Columns[I]);
			const FString Type = Spec ? Read(*Spec, TEXT("type")) : FString();
			const bool bSupported = IsSupported(Type);
			if (!bSupported && !InspectText) continue;
			const FString Location = Pair.Key + TEXT(".") + Table.Columns[I];
			const bool bPath = Type == TEXT("asset") || Type == TEXT("class");
			const bool bNamed = Type == TEXT("enum") || Type == TEXT("tag");
			const UClass* Required = bPath ? BoundClass(*Spec) : nullptr;
			TSet<FString, FExactKeys> Allowed;
			if (bNamed) for (FChoice& Choice : Names(*Spec)) Allowed.Add(MoveTemp(Choice.Value));
			if ((bPath && !Required) || (bNamed && Allowed.IsEmpty()) ||
				(Type == TEXT("localized") && (Read(*Spec, TEXT("namespace")).IsEmpty() || Table.Keys.IsEmpty())))
			{
				Error = TEXT("Unresolved Unreal field descriptor for ") + Location;
				return false;
			}
			for (const auto& Item : Table.Page->GetArrayField(TEXT("rows")))
			{
				const auto& Row = Item->AsArray();
				const auto Cell = Row[I]->AsObject();
				const FString Kind = Read(*Cell, TEXT("type"));
				if (Kind == TEXT("null")) continue;
				const FString Value = Read(*Cell, TEXT("value"));
				if (InspectText && !bPath && Kind == TEXT("text")) InspectText(Location, Value);
				if (!bSupported) continue;
				if (Kind != TEXT("text") || (bPath && !ValidPath(Value, Type == TEXT("class"), Required, &Packages)) ||
					(bNamed && !Allowed.Contains(Value)))
				{
					Error = Location + TEXT(" [") + RowKey(Table.Project(Row, Table.Keys)) +
						TEXT("] has an invalid ") + Type + TEXT(" value '") + Value + TEXT("'.");
					return false;
				}
			}
		}
	}
	if (CookPackages) CookPackages->Append(Packages);
	return true;
}

TSharedPtr<SWidget> ESQL::MakePropertyEditor(const FESQLWorkbench& Workbench, const FString& Table,
	const FString& Column, const TArray<TSharedPtr<FJsonValue>>& Key, const FJsonObject& Cell, TFunction<void()> Reload)
{
	using namespace Properties;
	const FTable* View = CurrentTable(Workbench, Table);
	if (!View) return nullptr;
	const FJsonObject* Spec = View->Descriptor(Column);
	const FString Type = Spec ? Read(*Spec, TEXT("type")) : FString();
	const FString Value = Read(Cell, TEXT("value"));
	const bool bNull = Read(Cell, TEXT("type")) == TEXT("null");
	TArray<FString> Optional;
	View->Metadata->TryGetStringArrayField(TEXT("optional"), Optional);
	const bool bOptional = Optional.Contains(Column);
	auto Apply = [Workbench, Table, Key, Column, Expected = MakeShared<FJsonObject>(Cell), Reload](const FDocument& Proposed)
	{
		const auto Request = MakeShared<FJsonObject>();
		Request->SetStringField(TEXT("table"), Table);
		Request->SetStringField(TEXT("column"), Column);
		Request->SetArrayField(TEXT("key"), Key);
		Request->SetObjectField(TEXT("expected_cell"), Expected);
		Request->SetObjectField(TEXT("value"), Proposed);
		FDocument Reply;
		FString Error;
		if (Workbench.Run(TEXT("edit"), Request, Reply, Error)) Reload();
		else FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Error));
	};
	if (!IsSupported(Type))
	{
		const FValues* Links;
		if (!View->Metadata->TryGetArrayField(TEXT("foreign_keys"), Links)) return nullptr;
		for (const auto& Item : *Links)
		{
			const auto Link = Item->AsObject();
			TArray<FString> Fields, Target;
			if (!Link->TryGetStringArrayField(TEXT("columns"), Fields) ||
				Fields.Num() != 1 || Fields[0] != Column || !Link->TryGetStringArrayField(TEXT("target"), Target)) continue;
			FString Error;
			auto Catalog = Lookup(Read(*View->Page, TEXT("profile")), Error);
			if (!Catalog) return Message(Error);
			const auto* Parent = Catalog->Tables.Find(Read(*Link, TEXT("table")));
			if (!Parent) return Message(TEXT("Referenced table is missing."));
			const FString Current = RowKey({MakeShared<FJsonValueObject>(MakeShared<FJsonObject>(Cell))});
			return Picker(Parent->Choices(FString(), Target),
				[Current, bNull] { return bNull ? TOptional<FString>() : TOptional<FString>(Current); },
				[Apply](const FChoice* Choice) { Apply(Choice ? Choice->Cells[0]->AsObject() : MakeCell({}, true)); }, bOptional);
		}
		return nullptr;
	}

	if (Type == TEXT("enum") || Type == TEXT("tag"))
	{
		return Picker(Names(*Spec), [Value, bNull] { return bNull ? TOptional<FString>() : TOptional<FString>(Value); },
			[Apply](const FChoice* Choice) { Apply(Choice ? MakeCell(Choice->Value) : MakeCell({}, true)); }, bOptional);
	}

	const auto Box = SNew(SVerticalBox);
	if (Type == TEXT("localized"))
	{
		FESQLRowRef Row;
		Row.Profile = Read(*View->Page, TEXT("profile"));
		Row.Table = Table;
		Row.Key = RowKey(Key);
		const FString Namespace = Read(*Spec, TEXT("namespace"));
		const FString Identity = Token(Row) + TEXT("/") + Column;
		const FText Preview = FText::ChangeKey(Namespace, Identity, FText::FromString(Value));
		Box->AddSlot().AutoHeight()[Message(Namespace + TEXT("  /  ") + Identity)];
		Box->AddSlot().AutoHeight()[SNew(STextBlock).Text(Preview).AutoWrapText(true)];
		Box->AddSlot().AutoHeight()[SNew(SMultiLineEditableTextBox).Text(FText::FromString(Value))
			.OnTextCommitted_Lambda([Apply, Value, bNull](const FText& Text, ETextCommit::Type Reason)
			{
				const FString New = EditedText(Text, Value);
				if (Reason != ETextCommit::OnCleared && (bNull || !Exact(New, Value))) Apply(MakeCell(New));
			})];
		if (bOptional && !bNull)
			Box->AddSlot().AutoHeight()[SNew(SButton).Text(FText::FromString(TEXT("Clear to NULL")))
				.OnClicked_Lambda([Apply] { Apply(MakeCell({}, true)); return FReply::Handled(); })];
		return Box;
	}

	if (!BoundClass(*Spec)) return Message(TEXT("Unknown Unreal class in column metadata."));
	if (!bNull) Box->AddSlot().AutoHeight()[Message(HoldsPath(*Spec, Value) ? Value : TEXT("Missing or incompatible — ") + Value)];
	Box->AddSlot().AutoHeight()[PathPicker(*Spec, bNull ? FString() : Value, bOptional,
		[Apply](const TOptional<FString>& Path) { Apply(Path ? MakeCell(*Path) : MakeCell({}, true)); })];
	return Box;
}
