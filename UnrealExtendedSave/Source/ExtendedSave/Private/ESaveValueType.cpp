// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveValueType.h"

#include "Engine/BlueprintGeneratedClass.h"
#include "ESaveObject.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/EnumProperty.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"

namespace ESaveValuesPrivate
{
	struct FWord
	{
		const TCHAR* Text;
		FESaveValueType::EKind Kind;
		int32 Size;
	};

	constexpr FWord Words[] =
	{
		{ TEXT("bool"), FESaveValueType::EKind::Bool, 1 },
		{ TEXT("i8"), FESaveValueType::EKind::Signed, 1 },
		{ TEXT("i16"), FESaveValueType::EKind::Signed, 2 },
		{ TEXT("i32"), FESaveValueType::EKind::Signed, 4 },
		{ TEXT("i64"), FESaveValueType::EKind::Signed, 8 },
		{ TEXT("u8"), FESaveValueType::EKind::Unsigned, 1 },
		{ TEXT("u16"), FESaveValueType::EKind::Unsigned, 2 },
		{ TEXT("u32"), FESaveValueType::EKind::Unsigned, 4 },
		{ TEXT("u64"), FESaveValueType::EKind::Unsigned, 8 },
		{ TEXT("f32"), FESaveValueType::EKind::Real, 4 },
		{ TEXT("f64"), FESaveValueType::EKind::Real, 8 },
		{ TEXT("string"), FESaveValueType::EKind::String, 0 },
		{ TEXT("name"), FESaveValueType::EKind::Name, 0 },
		{ TEXT("text"), FESaveValueType::EKind::Text, 0 },
		{ TEXT("enum"), FESaveValueType::EKind::Enum, 0 },
		{ TEXT("object"), FESaveValueType::EKind::Object, 0 },
		{ TEXT("path"), FESaveValueType::EKind::Path, 0 },
		{ TEXT("struct"), FESaveValueType::EKind::Struct, 0 },
		{ TEXT("native"), FESaveValueType::EKind::Native, 0 },
		{ TEXT("instanced"), FESaveValueType::EKind::Instanced, 0 },
		{ TEXT("list"), FESaveValueType::EKind::List, 0 },
		{ TEXT("map"), FESaveValueType::EKind::Map, 0 },
		{ TEXT("exported"), FESaveValueType::EKind::Exported, 0 },
		{ TEXT("other"), FESaveValueType::EKind::Other, 0 }
	};

	/** The type at place At of Text, which moves behind it. */
	FESaveValueType ParseType(const FString& Text, int32& At, const int32 Depth)
	{
		if (Depth >= 32)
		{
			return FESaveValueType();
		}
		const int32 Start = At;
		while (At < Text.Len() && FChar::IsAlnum(Text[At]))
		{
			++At;
		}
		const FString Found = Text.Mid(Start, At - Start);

		FESaveValueType Type;
		for (const FWord& Word : Words)
		{
			if (Found == Word.Text)
			{
				Type.Kind = Word.Kind;
				Type.Size = Word.Size;
			}
		}

		if (At < Text.Len() && Text[At] == TEXT('('))
		{
			do
			{
				++At;  // the parenthesis, or a comma
				if (Type.Inner.Num() >= 2)
				{
					return FESaveValueType();
				}
				Type.Inner.Add(ParseType(Text, At, Depth + 1));
				if (Type.Inner.Last().Kind == FESaveValueType::EKind::Unknown)
				{
					return FESaveValueType();
				}
			}
			while (At < Text.Len() && Text[At] == TEXT(','));
			if (At >= Text.Len() || Text[At] != TEXT(')'))
			{
				return FESaveValueType();
			}
			++At;
		}
		else if (At < Text.Len() && Text[At] == TEXT(' '))
		{
			// Up to the end of this type. A folder may have parentheses in its name.
			const int32 PathStart = ++At;
			for (int32 Open = 0; At < Text.Len() && Text[At] != TEXT(',') && (Text[At] != TEXT(')') || Open > 0); ++At)
			{
				Open += Text[At] == TEXT('(') ? 1 : Text[At] == TEXT(')') ? -1 : 0;
			}
			Type.Path = Text.Mid(PathStart, At - PathStart);
		}

		const int32 Expected = Type.Kind == FESaveValueType::EKind::List ? 1 : Type.Kind == FESaveValueType::EKind::Map ? 2 : 0;
		if (Type.Inner.Num() != Expected)
		{
			Type = FESaveValueType();
		}
		return Type;
	}

	/** Behind the name of a variable made in Blueprint: # and an id of this many digits. */
	constexpr int32 IdDigits = 32;

	/** The end of a name like Health_5_0123456789ABCDEF0123456789ABCDEF, which a Blueprint struct gives its variables; empty for others. */
	FString GetIdInName(const FString& Name)
	{
		const FString End = Name.Right(IdDigits + 1);
		if (End.Len() != IdDigits + 1 || End[0] != TEXT('_'))
		{
			return FString();
		}
		for (int32 Index = 1; Index < End.Len(); ++Index)
		{
			if (!FChar::IsHexDigit(End[Index]))
			{
				return FString();
			}
		}
		return End;
	}

	bool IsSaved(const FProperty* Property, const bool bWhole)
	{
		// Events are bound again by the game, and what only the editor has is not there in a packaged game.
		if (Property->HasAnyPropertyFlags(CPF_EditorOnly | CPF_SkipSerialization) || Property->IsA<FDelegateProperty>() || Property->IsA<FMulticastDelegateProperty>())
		{
			return false;
		}
		// The version of a save object says what its class expects today, not what is in a save.
		return Property->HasAnyPropertyFlags(CPF_SaveGame) || (bWhole && !Property->HasAnyPropertyFlags(CPF_Transient) && Property->GetOwnerClass() != UESaveObject::StaticClass());
	}

	FString GetSavedName(const FProperty* Property)
	{
		const UBlueprintGeneratedClass* Blueprint = Cast<UBlueprintGeneratedClass>(Property->GetOwnerClass());
		const FGuid Id = Blueprint ? Blueprint->FindBlueprintPropertyGuidFromName(Property->GetFName()) : FGuid();
		return Id.IsValid() ? Property->GetName() + TEXT("#") + Id.ToString(EGuidFormats::Digits) : Property->GetName();
	}
}

// Types

FESaveValueType FESaveValueType::Parse(const FString& Text)
{
	int32 At = 0;
	FESaveValueType Type = ESaveValuesPrivate::ParseType(Text, At, 0);
	return At == Text.Len() ? MoveTemp(Type) : FESaveValueType();
}

bool ESaveValues::IsSigned(const FNumericProperty* Property)
{
	return Property->IsA<FInt8Property>() || Property->IsA<FInt16Property>() || Property->IsA<FIntProperty>() || Property->IsA<FInt64Property>();
}

FESaveValueType ESaveValues::GetNumberType(const FProperty* Property)
{
	FESaveValueType Type;
	const FNumericProperty* Number = CastField<FNumericProperty>(Property);
	if (Number && !Number->GetIntPropertyEnum())
	{
		Type.Kind = Number->IsFloatingPoint() ? FESaveValueType::EKind::Real : IsSigned(Number) ? FESaveValueType::EKind::Signed : FESaveValueType::EKind::Unsigned;
		Type.Size = static_cast<int32>(Number->GetElementSize());
	}
	return Type;
}

bool ESaveValues::IsPlain(const FProperty* Property)
{
	return Property->IsA<FNumericProperty>() || Property->IsA<FBoolProperty>() || Property->IsA<FEnumProperty>()
		|| Property->IsA<FStrProperty>() || Property->IsA<FNameProperty>() || Property->IsA<FTextProperty>();
}

bool ESaveValues::IsReference(const FProperty* Property)
{
	return (Property->IsA<FObjectPropertyBase>() && !Property->IsA<FSoftObjectProperty>()) || Property->IsA<FInterfaceProperty>();
}

bool ESaveValues::IsPathStruct(const UScriptStruct* Struct)
{
	return Struct == TBaseStructure<FSoftObjectPath>::Get() || Struct == TBaseStructure<FSoftClassPath>::Get();
}

bool ESaveValues::IsInstancedStruct(const UScriptStruct* Struct)
{
	return Struct == FInstancedStruct::StaticStruct();
}

bool ESaveValues::IsOfUnreal(const UStruct* Struct)
{
	static const FName Packages[] = { FName(TEXT("/Script/CoreUObject")), FName(TEXT("/Script/Engine")), FName(TEXT("/Script/UMG")) };
	const FName Package = Struct->GetOutermost()->GetFName();
	return Package == Packages[0] || Package == Packages[1] || Package == Packages[2];
}

bool ESaveValues::IsClassOfUnreal(const UClass* Class)
{
	const UClass* Native = Class;
	while (Native && !Native->HasAnyClassFlags(CLASS_Native))
	{
		Native = Native->GetSuperClass();
	}
	// A Blueprint made straight from Object is the game's own.
	return Native && Native != UObject::StaticClass() && IsOfUnreal(Native);
}

// Layouts

const TArray<FESaveVariable>& FESaveLayouts::Get(const UStruct* Struct, const bool bWhole)
{
	TMap<const UStruct*, TUniquePtr<TArray<FESaveVariable>>>& Known = bWhole ? Whole : Marked;
	if (const TUniquePtr<TArray<FESaveVariable>>* Found = Known.Find(Struct))
	{
		return **Found;
	}

	TUniquePtr<TArray<FESaveVariable>> Variables = MakeUnique<TArray<FESaveVariable>>();
	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		const FProperty* Property = *It;
		if (ESaveValuesPrivate::IsSaved(Property, bWhole))
		{
			FESaveVariable& Variable = Variables->AddDefaulted_GetRef();
			Variable.Property = Property;
			Variable.Name = ESaveValuesPrivate::GetSavedName(Property);
			Variable.Type = Property->ArrayDim > 1 ? FString::Printf(TEXT("list(%s)"), *Describe(Property)) : Describe(Property);
			Variable.Number = Names ? Names->Add(Variable.Name, Variable.Type) : FESaveNames::GetNumber(Variable.Name, Variable.Type);
			Variable.bReadOnly = Property->HasAnyPropertyFlags(CPF_Deprecated);
		}
	}
	return *Known.Add(Struct, MoveTemp(Variables));
}

bool FESaveLayouts::IsTakenWhole(const UScriptStruct* Struct)
{
	if (const bool* Known = TakenWhole.Find(Struct))
	{
		return *Known;
	}
	return TakenWhole.Add(Struct, ESaveValues::IsOfUnreal(Struct) || !HasMarks(Struct));
}

bool FESaveLayouts::HasMarks(const UStruct* Struct)
{
	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		if (It->HasAnyPropertyFlags(CPF_SaveGame))
		{
			return true;
		}
	}
	return false;
}

FString FESaveLayouts::Describe(const FProperty* Property)
{
	if (Property->IsA<FBoolProperty>())
	{
		return TEXT("bool");
	}
	const FESaveValueType Number = ESaveValues::GetNumberType(Property);
	if (Number.IsNumber())
	{
		const TCHAR* Kind = Number.Kind == FESaveValueType::EKind::Real ? TEXT("f") : Number.Kind == FESaveValueType::EKind::Signed ? TEXT("i") : TEXT("u");
		return FString::Printf(TEXT("%s%d"), Kind, Number.Size * 8);
	}
	if (Property->IsA<FEnumProperty>() || Property->IsA<FNumericProperty>())
	{
		return TEXT("enum");
	}
	if (Property->IsA<FStrProperty>())
	{
		return TEXT("string");
	}
	if (Property->IsA<FNameProperty>())
	{
		return TEXT("name");
	}
	if (Property->IsA<FTextProperty>())
	{
		return TEXT("text");
	}
	if (Property->IsA<FSoftObjectProperty>())
	{
		return TEXT("path");
	}
	if (ESaveValues::IsReference(Property))
	{
		return TEXT("object");
	}
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
	{
		return Describe(StructProperty->Struct);
	}
	if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
	{
		return FString::Printf(TEXT("list(%s)"), *Describe(ArrayProperty->Inner));
	}
	if (const FSetProperty* SetProperty = CastField<FSetProperty>(Property))
	{
		return FString::Printf(TEXT("list(%s)"), *Describe(SetProperty->ElementProp));
	}
	if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
	{
		return FString::Printf(TEXT("map(%s,%s)"), *Describe(MapProperty->KeyProp), *Describe(MapProperty->ValueProp));
	}
	return TEXT("other ") + Property->GetClass()->GetName();
}

FString FESaveLayouts::Describe(const UScriptStruct* Struct)
{
	if (ESaveValues::IsPathStruct(Struct))
	{
		return TEXT("path");
	}
	if (ESaveValues::IsInstancedStruct(Struct))
	{
		return TEXT("instanced");
	}
	const bool bNative = (Struct->StructFlags & STRUCT_SerializeNative) != 0;
	return FString::Printf(TEXT("%s %s"), bNative ? TEXT("native") : TEXT("struct"), *Struct->GetPathName());
}

FString FESaveLayouts::GetPlainName(const FString& SavedName)
{
	const int32 Length = SavedName.Len() - ESaveValuesPrivate::IdDigits - 1;
	return Length > 0 && SavedName[Length] == TEXT('#') ? SavedName.Left(Length) : SavedName;
}

FName FESaveLayouts::FindNewName(const UStruct* Struct, const FString& SavedName)
{
	const FString PlainName = GetPlainName(SavedName);

	// In C++, the core redirects in the game's settings.
	const FName OldName(*PlainName);
	for (const UStruct* Owner = Struct; Owner; Owner = Owner->GetSuperStruct())
	{
		const FName NewName = FProperty::FindRedirectedPropertyName(Owner, OldName);
		if (!NewName.IsNone())
		{
			return NewName;
		}
	}

	// In a Blueprint, the id behind the name.
	FGuid Id;
	if (PlainName.Len() < SavedName.Len() && FGuid::Parse(SavedName.RightChop(PlainName.Len() + 1), Id))
	{
		for (const UStruct* Owner = Struct; Owner; Owner = Owner->GetSuperStruct())
		{
			const UBlueprintGeneratedClass* Blueprint = Cast<UBlueprintGeneratedClass>(Owner);
			const FName NewName = Blueprint ? Blueprint->FindBlueprintPropertyNameFromGuid(Id) : FName();
			if (!NewName.IsNone())
			{
				return NewName;
			}
		}
		return FName();
	}

	// In a struct made in the editor, the id in the name.
	const FString IdInName = ESaveValuesPrivate::GetIdInName(PlainName);
	if (!IdInName.IsEmpty())
	{
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			if (It->GetName().EndsWith(IdInName))
			{
				return It->GetFName();
			}
		}
	}
	return FName();
}
