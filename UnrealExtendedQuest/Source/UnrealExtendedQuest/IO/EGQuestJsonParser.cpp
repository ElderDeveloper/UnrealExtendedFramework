// Copyright Csaba Molnar, Daniel Butum. All Rights Reserved.
#include "EGQuestJsonParser.h"
#include "IEGQuestWriter.h"


#include "Logging/LogMacros.h"
#include "UObject/Object.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/UnrealType.h"
#include "UObject/EnumProperty.h"
#include "UObject/TextProperty.h"
#include "UObject/PropertyPortFlags.h"
#include "JsonObjectConverter.h"
#include "JsonObjectWrapper.h"
#include "Internationalization/CulturePointer.h"
#include "Internationalization/Culture.h"
#include "Misc/OutputDevice.h"
#include "Misc/FeedbackContext.h"

#include "UnrealExtendedQuest/NYReflectionHelper.h"
#include "UnrealExtendedQuest/Nodes/EGQuestNode.h"


DEFINE_LOG_CATEGORY(LogQuestJsonParser);

static bool GetTextFromObject(const TSharedRef<FJsonObject>& Obj, FText& TextOut)
{
	// get the prioritized culture name list
	const FCultureRef CurrentCulture = FInternationalization::Get().GetCurrentCulture();
	const TArray<FString> CultureList = CurrentCulture->GetPrioritizedParentCultureNames();

	// try to follow the fall back chain that the engine uses
	FString TextString;
	for (const FString& CultureCode : CultureList)
	{
		if (Obj->TryGetStringField(CultureCode, TextString))
		{
			TextOut = FText::FromString(TextString);
			return true;
		}
	}

	// no luck, is this possibly an unrelated json object?
	return false;
}

static FString GetStringForJsonType(const EJson Type)
{
	switch (Type)
	{
		case EJson::None:
			return TEXT("EJson::None");
		case EJson::Null:
			return TEXT("EJson::Null");
		case EJson::String:
			return TEXT("EJson::String");
		case EJson::Number:
			return TEXT("EJson::Number");
		case EJson::Boolean:
			return TEXT("EJson::Boolean");
		case EJson::Array:
			return TEXT("EJson::Array");
		case EJson::Object:
			return TEXT("EJson::Object");
		default:
			return TEXT("UNKNOWN TYPE, should never happen");
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
void FEGQuestJsonParser::InitializeParser(const FString& FilePath)
{
	if (FFileHelper::LoadFileToString(JsonString, *FilePath))
	{
		FileName = FPaths::GetBaseFilename(FilePath, true);
		bIsValidFile = true;
	}
	else
	{
		UE_LOG(LogQuestJsonParser, Error, TEXT("Failed to load config file %s"), *FilePath);
		bIsValidFile = false;
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
void FEGQuestJsonParser::InitializeParserFromString(const FString& Text)
{
	JsonString = Text;
	bIsValidFile = true;
	FileName = "";
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
void FEGQuestJsonParser::ReadAllProperty( const UStruct* ReferenceClass, void* TargetObject, UObject* InDefaultObjectOuter)
{
	ReadProperties.Reset();
	if (!IsValidFile())
	{
		return;
	}

	DefaultObjectOuter = InDefaultObjectOuter;
	bIsValidFile = JsonObjectStringToUStruct(ReferenceClass, TargetObject);
	if (!bIsValidFile)
	{
		ReadProperties.Reset();
	}
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
bool FEGQuestJsonParser::ConvertScalarJsonValueToProperty(const TSharedPtr<FJsonValue>& JsonValue, FProperty* Property, void* ContainerPtr, void* ValuePtr)
{
	check(Property);
	if (bLogVerbose)
	{
		UE_LOG(LogQuestJsonParser, Verbose, TEXT("ConvertScalarJsonValueToProperty, Property = `%s`"), *Property->GetPathName());
	}
	if (ValuePtr == nullptr)
	{
		// Nothing else to do
		return true;
	}

	// Do not let the JSON accessors coerce malformed input to zero. In a quest,
	// zero is also the first valid edge destination.
	const auto ReadInteger = [&JsonValue](int64& Out)
	{
		if (JsonValue->Type == EJson::String)
		{
			// Map keys are always strings. Preserve their full integer precision.
			const FString Text = JsonValue->AsString();
			TCHAR* End = nullptr;
			Out = FCString::Strtoi64(*Text, &End, 10);
			return End && End != *Text && *End == 0;
		}
		if (JsonValue->Type != EJson::Number)
		{
			return false;
		}
		const double Number = JsonValue->AsNumber();
		if (!FMath::IsFinite(Number) || Number < static_cast<double>(MIN_int64) || Number >= -static_cast<double>(MIN_int64))
		{
			return false;
		}
		Out = static_cast<int64>(Number);
		return static_cast<double>(Out) == Number;
	};

	// Enum
	if (auto* EnumProperty = FNYReflectionHelper::CastProperty<FEnumProperty>(Property))
	{
		if (JsonValue->Type == EJson::String)
		{
			// see if we were passed a string for the enum
			const UEnum* Enum = EnumProperty->GetEnum();
			check(Enum);
			const FString StrValue = JsonValue->AsString();
			if (StrValue.Len() >= NAME_SIZE)
			{
				return false;
			}
			const int64 IntValue = Enum->GetValueByName(FName(*StrValue));
			if (IntValue == INDEX_NONE)
			{
				UE_LOG(LogQuestJsonParser,
					   Error,
					   TEXT("ConvertScalarJsonValueToProperty - Unable import enum `%s` from string value `%s` for property `%s`"),
					   *Enum->CppType, *StrValue, *Property->GetNameCPP());
				return false;
			}
			EnumProperty->GetUnderlyingProperty()->SetIntPropertyValue(ValuePtr, IntValue);
		}
		else
		{
			int64 Number;
			if (!ReadInteger(Number) || !EnumProperty->GetEnum()->IsValidEnumValue(Number))
			{
				return false;
			}
			EnumProperty->GetUnderlyingProperty()->SetIntPropertyValue(ValuePtr, Number);
		}

		return true;
	}

	// Numeric, int, float, possible enum
	if (auto* NumericProperty = FNYReflectionHelper::CastProperty<FNumericProperty>(Property))
	{
		if (NumericProperty->IsEnum() && JsonValue->Type == EJson::String)
		{
			// see if we were passed a string for the enum
			const UEnum* Enum = NumericProperty->GetIntPropertyEnum();
			check(Enum); // should be assured by IsEnum()
			const FString StrValue = JsonValue->AsString();
			if (StrValue.Len() >= NAME_SIZE)
			{
				return false;
			}
			const int64 IntValue = Enum->GetValueByName(FName(*StrValue));
			if (IntValue == INDEX_NONE)
			{
				UE_LOG(
					LogQuestJsonParser,
					Error,
					TEXT("ConvertScalarJsonValueToProperty - Unable import enum %s from string value %s for property %s"),
					*Enum->CppType, *StrValue, *Property->GetNameCPP()
				);
				return false;
			}
			NumericProperty->SetIntPropertyValue(ValuePtr, IntValue);
		}
		else if (NumericProperty->IsInteger())
		{
			int64 Number;
			if (!ReadInteger(Number) || (Property->IsA<FIntProperty>() && (Number < MIN_int32 || Number > MAX_int32)))
			{
				return false;
			}
			NumericProperty->SetIntPropertyValue(ValuePtr, Number);
		}
		else if (NumericProperty->IsFloatingPoint())
		{
			if (JsonValue->Type != EJson::Number || !FMath::IsFinite(JsonValue->AsNumber()))
			{
				return false;
			}
			NumericProperty->SetFloatingPointPropertyValue(ValuePtr, JsonValue->AsNumber());
		}
		else
		{
			UE_LOG(
				LogQuestJsonParser,
				Error,
				TEXT("ConvertScalarJsonValueToProperty - Unable to set numeric property type %s for property %s"),
				*Property->GetClass()->GetName(), *Property->GetNameCPP()
			);
			return false;
		}

		return true;
	}

	// Bool
	if (auto* BoolProperty = FNYReflectionHelper::CastProperty<FBoolProperty>(Property))
	{
		if (JsonValue->Type != EJson::Boolean)
		{
			return false;
		}
		BoolProperty->SetPropertyValue(ValuePtr, JsonValue->AsBool());
		return true;
	}

	// FString
	if (auto* StringProperty = FNYReflectionHelper::CastProperty<FStrProperty>(Property))
	{
		if (JsonValue->Type != EJson::String)
		{
			return false;
		}
		FString String = JsonValue->AsString();
		StringProperty->SetPropertyValue(ValuePtr, String);
		return true;
	}

	// FName
	if (auto* NameProperty = FNYReflectionHelper::CastProperty<FNameProperty>(Property))
	{
		if (JsonValue->Type != EJson::String || JsonValue->AsString().Len() >= NAME_SIZE)
		{
			return false;
		}
		const FName StringFName = FName(*JsonValue->AsString());
		NameProperty->SetPropertyValue(ValuePtr, StringFName);
		return true;
	}

	// FText
	if (auto* TextProperty = FNYReflectionHelper::CastProperty<FTextProperty>(Property))
	{
		if (JsonValue->Type == EJson::String)
		{
			// assume this string is already localized, so import as invariant
			const FString String = JsonValue->AsString();
			TextProperty->SetPropertyValue(ValuePtr, FText::FromString(String));
		}
		else if (JsonValue->Type == EJson::Object)
		{
			const TSharedPtr<FJsonObject> Obj = JsonValue->AsObject();
			check(Obj.IsValid()); // should not fail if Type == EJson::Object

			// import the subvalue as a culture invariant string
			FText Text;
			if (!GetTextFromObject(Obj.ToSharedRef(), Text))
			{
				UE_LOG(
					LogQuestJsonParser,
					Error,
					TEXT("ConvertScalarJsonValueToProperty - Attempted to import FText from JSON object with invalid keys for property %s"),
					*Property->GetNameCPP()
				);
				return false;
			}
			TextProperty->SetPropertyValue(ValuePtr, Text);
		}
		else
		{
			UE_LOG(
				LogQuestJsonParser,
				Error,
				TEXT("ConvertScalarJsonValueToProperty - Attempted to import FText from JSON that was neither string nor object for property %s"),
				*Property->GetNameCPP()
			);
			return false;
		}

		return true;
	}

	// TArray
	if (auto* ArrayProperty = FNYReflectionHelper::CastProperty<FArrayProperty>(Property))
	{
		if (JsonValue->Type == EJson::Array)
		{
			const TArray<TSharedPtr<FJsonValue>> ArrayValue = JsonValue->AsArray();
			const int32 ArrayNum = ArrayValue.Num();

			// make the output array size match
			FScriptArrayHelper Helper(ArrayProperty, ValuePtr);
			Helper.EmptyValues();
			Helper.Resize(ArrayNum);

			// set the property values
			bool bReturnStatus = true;
			for (int32 Index = 0; Index < ArrayNum; Index++)
			{
				const TSharedPtr<FJsonValue>& ArrayValueItem = ArrayValue[Index];
				if (ArrayValueItem.IsValid())
				{
					if (!JsonValueToProperty(ArrayValueItem, ArrayProperty->Inner, ContainerPtr, Helper.GetRawPtr(Index)))
					{
						bReturnStatus = false;
						UE_LOG(
							LogQuestJsonParser,
							Error,
							TEXT("ConvertScalarJsonValueToProperty - Unable to deserialize array element [%d] for property %s"),
							Index, *Property->GetNameCPP()
						);
					}
				}
			}

			return bReturnStatus;
		}

		UE_LOG(LogQuestJsonParser,
			   Error,
			   TEXT("ConvertScalarJsonValueToProperty - Attempted to import TArray from non-array JSON key for property %s"),
			   *Property->GetNameCPP());
		return false;
	}

	// Set
	if (auto* SetProperty = FNYReflectionHelper::CastProperty<FSetProperty>(Property))
	{
		if (JsonValue->Type == EJson::Array)
		{
			const TArray<TSharedPtr<FJsonValue>> ArrayValue = JsonValue->AsArray();
			const int32 ArrayNum = ArrayValue.Num();

			FScriptSetHelper Helper(SetProperty, ValuePtr);
			Helper.EmptyElements();

			// set the property values
			bool bReturnStatus = true;
			for (int32 Index = 0; Index < ArrayNum; ++Index)
			{
				const TSharedPtr<FJsonValue>& ArrayValueItem = ArrayValue[Index];
				if (ArrayValueItem.IsValid())
				{
					const int32 NewIndex = Helper.AddDefaultValue_Invalid_NeedsRehash();
					if (!JsonValueToProperty(ArrayValueItem, SetProperty->ElementProp, ContainerPtr, Helper.GetElementPtr(NewIndex)))
					{
						bReturnStatus = false;
						UE_LOG(
							LogQuestJsonParser,
							Error,
							TEXT("ConvertScalarJsonValueToProperty - Unable to deserialize set element [%d] for property %s"),
							Index,
							*Property->GetNameCPP()
						);
					}
				}
			}

			Helper.Rehash();
			return bReturnStatus;
		}

		UE_LOG(
			LogQuestJsonParser,
			Error,
			TEXT("ConvertScalarJsonValueToProperty - Attempted to import TSet from non-array (JsonValue->Type = `%s`) JSON key for property %s"),
			*GetStringForJsonType(JsonValue->Type), *Property->GetNameCPP()
		);
		return false;
	}

	// TMap
	if (auto* MapProperty = FNYReflectionHelper::CastProperty<FMapProperty>(Property))
	{
		if (JsonValue->Type == EJson::Object)
		{
			const TSharedPtr<FJsonObject> ObjectValue = JsonValue->AsObject();
			FScriptMapHelper Helper(MapProperty, ValuePtr);
			Helper.EmptyValues();

			// set the property values
			for (const auto& Entry : ObjectValue->Values)
			{
				if (Entry.Value.IsValid())
				{
					const int32 NewIndex = Helper.AddDefaultValue_Invalid_NeedsRehash();

					// NOTE if key is a FStructProperty no need to Import the text item here as it will do that below in UStruct
					// Add key
					// UE 5.8: map keys are UE::FSharedString; FJsonValueString wants an FString.
					const TSharedPtr<FJsonValueString> KeyAsString = MakeShared<FJsonValueString>(FString(Entry.Key.Len(), *Entry.Key));
					const bool bKeySuccess = JsonValueToProperty(KeyAsString, Helper.GetKeyProperty(), ContainerPtr, Helper.GetKeyPtr(NewIndex));

					// Add value
					const bool bValueSuccess = JsonValueToProperty(Entry.Value, Helper.GetValueProperty(), ContainerPtr, Helper.GetValuePtr(NewIndex));

					if (!bKeySuccess || !bValueSuccess)
					{
						// Entries are not hashed yet. Discard the incomplete map as a unit.
						Helper.EmptyValues();
						UE_LOG(
							LogQuestJsonParser,
							Error,
							TEXT("ConvertScalarJsonValueToProperty - Unable to deserialize map element [key: %s] for property %s"),
							*Entry.Key, *Property->GetNameCPP()
						);
						return false;
					}
				}
			}

			Helper.Rehash();
			return true;
		}

		UE_LOG(LogQuestJsonParser,
			   Error,
			   TEXT("ConvertScalarJsonValueToProperty - Attempted to import TMap from non-object JSON key for property %s"),
			   *Property->GetNameCPP());
		return false;
	}

	// UStruct
	if (auto* StructProperty = FNYReflectionHelper::CastProperty<FStructProperty>(Property))
	{
		static const FName NAME_JSON_DateTime(TEXT("DateTime"));
		static const FName NAME_JSON_Color(TEXT("Color"));
		static const FName NAME_JSON_LinearColor(TEXT("LinearColor"));

		// Default struct export
		if (JsonValue->Type == EJson::Object)
		{
			const TSharedPtr<FJsonObject> Obj = JsonValue->AsObject();
			check(Obj.IsValid()); // should not fail if Type == EJson::Object
			if (!JsonObjectToUStruct(Obj.ToSharedRef(), StructProperty->Struct, ValuePtr))
			{
				UE_LOG(
					LogQuestJsonParser,
					Error,
					TEXT("ConvertScalarJsonValueToProperty - JsonObjectToUStruct failed for property %s"),
					*Property->GetNameCPP()
				);
				return false;
			}
		}

		// Handle some structs that are exported to string in a special way
		else if (JsonValue->Type == EJson::String && StructProperty->Struct->GetFName() == NAME_JSON_LinearColor)
		{
			const FString ColorString = JsonValue->AsString();
			const FColor IntermediateColor = FColor::FromHex(ColorString);
			FLinearColor& ColorOut = *static_cast<FLinearColor*>(ValuePtr);
			ColorOut = IntermediateColor;
		}
		else if (JsonValue->Type == EJson::String && StructProperty->Struct->GetFName() == NAME_JSON_Color)
		{
			const FString ColorString = JsonValue->AsString();
			FColor& ColorOut = *static_cast<FColor*>(ValuePtr);
			ColorOut = FColor::FromHex(ColorString);
		}
		else if (JsonValue->Type == EJson::String && StructProperty->Struct->GetFName() == NAME_JSON_DateTime)
		{
			const FString DateString = JsonValue->AsString();
			FDateTime& DateTimeOut = *static_cast<FDateTime*>(ValuePtr);
			if (DateString == TEXT("min"))
			{
				// min representable value for our date struct. Actual date may vary by platform (this is used for sorting)
				DateTimeOut = FDateTime::MinValue();
			}
			else if (DateString == TEXT("max"))
			{
				// max representable value for our date struct. Actual date may vary by platform (this is used for sorting)
				DateTimeOut = FDateTime::MaxValue();
			}
			else if (DateString == TEXT("now"))
			{
				// this value's not really meaningful from json serialization (since we don't know timezone) but handle it anyway since we're handling the other keywords
				DateTimeOut = FDateTime::UtcNow();
			}
			else if (FDateTime::ParseIso8601(*DateString, DateTimeOut))
			{
				// ok
			}
			else if (FDateTime::Parse(DateString, DateTimeOut))
			{
				// ok
			}
			else
			{
				UE_LOG(
					LogQuestJsonParser,
					Warning,
					TEXT("ConvertScalarJsonValueToProperty - Unable to import FDateTime for property %s"),
					*Property->GetNameCPP()
				);
				return false;
			}
		}
		else if (JsonValue->Type == EJson::String &&
				 StructProperty->Struct->GetCppStructOps() &&
				 StructProperty->Struct->GetCppStructOps()->HasImportTextItem())
		{
			// Import as simple native string
			UScriptStruct::ICppStructOps* TheCppStructOps = StructProperty->Struct->GetCppStructOps();

			const FString ImportTextString = JsonValue->AsString();
			const TCHAR* ImportTextPtr = *ImportTextString;
			if (!TheCppStructOps->ImportTextItem(ImportTextPtr, ValuePtr, PPF_None, nullptr, static_cast<FOutputDevice*>(GWarn)))
			{
				// Fall back to trying the tagged property approach if custom ImportTextItem couldn't get it done
				return Property->ImportText_Direct(ImportTextPtr, ValuePtr, nullptr, PPF_None) != nullptr;
			}
		}
		else if (JsonValue->Type == EJson::String)
		{
			// Import as simple string
			// UTextBuffer* ImportErrors = NewObject<UTextBuffer>();
			const FString ImportTextString = JsonValue->AsString();
			const TCHAR* ImportTextPtr = *ImportTextString;
			return Property->ImportText_Direct(ImportTextPtr, ValuePtr, nullptr, PPF_None) != nullptr;
		}
		else
		{
			UE_LOG(
				LogQuestJsonParser,
				Error,
				TEXT("ConvertScalarJsonValueToProperty - Attempted to import UStruct from non-object JSON key for property %s"),
				*Property->GetNameCPP()
			);
			return false;
		}

		return true;
	}

	// UObject
	if (auto* ObjectProperty = FNYReflectionHelper::CastProperty<FObjectProperty>(Property))
	{
		// ValuePtr is always the property's value storage, including array/map elements.
		// Use FObjectProperty accessors so raw pointers and TObjectPtr fields are both handled correctly.
		if (ValuePtr == nullptr)
		{
			UE_LOG(
				LogQuestJsonParser,
				Error,
				TEXT("PropertyName = `%s` is a FObjectProperty but has null value storage"),
				*Property->GetNameCPP()
			);
			return false;
		}

		ObjectProperty->SetObjectPropertyValue(ValuePtr, nullptr);

		// Nothing else to do
		if (JsonValue->IsNull())
		{
			return true;
		}
		UClass* ObjectClass = ObjectProperty->PropertyClass;

		// Special case, load by reference, See CanSaveAsReference
		// Handle some objects that are exported to string in a special way. Similar to the UStruct above.
		if (JsonValue->Type == EJson::String)
		{
			const FString Path = JsonValue->AsString();
			if (!Path.TrimStartAndEnd().IsEmpty()) // null reference?
			{
				if (ObjectClass->IsChildOf(UEGQuestNode::StaticClass()))
				{
					return false;
				}
				UObject* Referenced = StaticLoadObject(ObjectClass, nullptr, *Path);
				if (!IsValid(Referenced) || !Referenced->IsA(ObjectClass))
				{
					return false;
				}
				if (const auto* ClassProperty = CastField<FClassProperty>(Property))
				{
					const UClass* Class = Cast<UClass>(Referenced);
					if (!Class || !Class->IsChildOf(ClassProperty->MetaClass))
					{
						return false;
					}
				}
				ObjectProperty->SetObjectPropertyValue(ValuePtr, Referenced);
			}
			return true;
		}

		// Load the Normal JSON object
		// Must have the type inside the Json Object
		if (JsonValue->Type != EJson::Object)
		{
			return false;
		}
		const TSharedPtr<FJsonObject> JsonObject = JsonValue->AsObject();
		check(JsonObject.IsValid()); // should not fail if Type == EJson::Object

		const FString SpecialKeyType = TEXT("__type__");
		if (!JsonObject->HasField(SpecialKeyType))
		{
			UE_LOG(
				LogQuestJsonParser,
				Error,
				TEXT("ConvertScalarJsonValueToProperty - PropertyName = `%s` JSON does not have the __type__ special property."),
				*Property->GetNameCPP()
			);
			return false;
		}

		//  Create the new Object
		FString JsonObjectType;
		const bool bExists = JsonObject->TryGetStringField(SpecialKeyType, JsonObjectType);
		if (!bExists)
		{
			UE_LOG(
				LogQuestJsonParser,
				Error,
				TEXT("ConvertScalarJsonValueToProperty - Trying to load by string reference. Can't find key = `%s` for FObjectProperty = `%s`. Ignored"),
				*SpecialKeyType, *Property->GetNameCPP()
			);
			return false;
		}

		const UClass* ChildClass = GetChildClassFromName(ObjectClass, JsonObjectType);
		if (ChildClass == nullptr || Property->IsA<FClassProperty>() ||
			(ChildClass->ClassWithin != UObject::StaticClass() && (!DefaultObjectOuter || !DefaultObjectOuter->IsA(ChildClass->ClassWithin))))
		{
			UE_LOG(
				LogQuestJsonParser,
				Error,
				TEXT("ConvertScalarJsonValueToProperty - Trying to load by string reference. Could not find class `%s` for FObjectProperty = `%s`. Ignored."),
				*JsonObjectType, *Property->GetNameCPP()
			);
			return false;
		}
		UObject* NewObjectValue = CreateNewUObject(ChildClass, DefaultObjectOuter);
		ObjectProperty->SetObjectPropertyValue(ValuePtr, NewObjectValue);

		// Something is wrong
		if (NewObjectValue == nullptr || !NewObjectValue->IsValidLowLevelFast())
		{
			UE_LOG(
				LogQuestJsonParser,
				Error,
				TEXT("JsonValueToProperty - PropertyName = `%s` Is a FObjectProperty but could not build any valid UObject"),
				*Property->GetNameCPP()
			);
			return false;
		}

		// Nested instances are owned by their containing object, such as an objective's tracker.
		const TGuardValue<UObject*> OuterGuard(DefaultObjectOuter, NewObjectValue);
		if (!JsonObjectToUStruct(JsonObject.ToSharedRef(), ObjectClass, NewObjectValue))
		{
			UE_LOG(
				LogQuestJsonParser,
				Error,
				TEXT("JsonValueToProperty - JsonObjectToUStruct failed for property %s"),
				*Property->GetNameCPP()
			);
			return false;
		}

		return true;
	}

	// Default to expect a string for everything else
	if (JsonValue->Type != EJson::String)
	{
		return false;
	}
	const FString Buffer = JsonValue->AsString();

	if (Property->ImportText_Direct(*Buffer, ValuePtr, nullptr, PPF_None) == nullptr)
	{
		UE_LOG(
			LogQuestJsonParser,
			Error,
			TEXT("JsonValueToProperty - Unable import property type %s from string value for property %s"),
			*Property->GetClass()->GetName(), *Property->GetNameCPP()
		);
		return false;
	}
	return true;
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
bool FEGQuestJsonParser::JsonValueToProperty(const TSharedPtr<FJsonValue>& JsonValue, FProperty* Property, void* ContainerPtr, void* ValuePtr)
{
	check(Property);
	if (bLogVerbose)
	{
		UE_LOG(LogQuestJsonParser, Verbose, TEXT("JsonValueToProperty, Property = `%s`"), *Property->GetPathName());
	}
	if (!JsonValue.IsValid())
	{
		UE_LOG(LogQuestJsonParser, Error, TEXT("JsonValueToProperty - Invalid value JSON key"));
		return false;
	}

	const bool bArrayProperty = Property->IsA<FArrayProperty>();
	const bool bSetProperty = Property->IsA<FSetProperty>();
	const bool bJsonArray = JsonValue->Type == EJson::Array;

	// Scalar only one property
	if (!bJsonArray)
	{
		if (bArrayProperty)
		{
			UE_LOG(
				LogQuestJsonParser,
				Error,
				TEXT("JsonValueToProperty - Attempted to import TArray from non-array JSON type = `%s`"),
				*GetStringForJsonType(JsonValue->Type)
			);
			return false;
		}
		if (bSetProperty)
		{
			UE_LOG(
				LogQuestJsonParser,
				Error,
				TEXT("JsonValueToProperty - Attempted to import TSet from non-array JSON type = `%s`"),
				*GetStringForJsonType(JsonValue->Type)
			);
			return false;
		}

		if (Property->ArrayDim != 1)
		{
			UE_LOG(LogQuestJsonParser, Warning, TEXT("[Property->ArrayDim != 1] Ignoring excess properties when deserializing %s"), *Property->GetNameCPP());
		}

		return ConvertScalarJsonValueToProperty(JsonValue, Property, ContainerPtr, ValuePtr);
	}

	// In practice, the ArrayDim == 1 check ought to be redundant, since nested arrays of UPropertys are not supported
	if ((bArrayProperty || bSetProperty) && Property->ArrayDim == 1)
	{
		// Read into TArray/TSet
		return ConvertScalarJsonValueToProperty(JsonValue, Property, ContainerPtr, ValuePtr);
	}

	if (Property->ArrayDim == 1)
	{
		return false;
	}

	// Array
	// We're deserializing a JSON array
	const auto& ArrayValue = JsonValue->AsArray();
	if (Property->ArrayDim < ArrayValue.Num())
	{
		UE_LOG(LogQuestJsonParser, Warning, TEXT("[Property->ArrayDim < ArrayValue.Num()] Ignoring excess properties when deserializing %s"), *Property->GetNameCPP());
	}

	// Read into Array/Set
	const int32 ItemsToRead = FMath::Clamp(ArrayValue.Num(), 0, Property->ArrayDim);
	auto* ValueIntPtr = static_cast<uint8*>(ValuePtr);
	bool bReturnStatus = true;
	for (int32 Index = 0; Index < ItemsToRead; ++Index)
	{
		// ValuePtr + Index * Property->ElementSize is literally FScriptArrayHelper::GetRawPtr
		const int32 ElementSize = Property->GetElementSize();

		bReturnStatus &= ConvertScalarJsonValueToProperty(ArrayValue[Index], Property, ContainerPtr, ValueIntPtr + Index * ElementSize);
	}
	return bReturnStatus;
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
bool FEGQuestJsonParser::JsonAttributesToUStruct(const TMap<FString, TSharedPtr<FJsonValue>>& JsonAttributes,
											const UStruct* StructDefinition, void* ContainerPtr, TArray<FProperty*>* OutProperties)
{
	check(StructDefinition);
	check(ContainerPtr);
	if (bLogVerbose)
	{
		UE_LOG(LogQuestJsonParser, Verbose, TEXT("JsonAttributesToUStruct, StructDefinition = `%s`"), *StructDefinition->GetPathName());
	}

	// Json Wrapper, already have an Object
	if (StructDefinition == FJsonObjectWrapper::StaticStruct())
	{
		// Just copy it into the object
		FJsonObjectWrapper* ProxyObject = (FJsonObjectWrapper *)ContainerPtr;
		ProxyObject->JsonObject = MakeShared<FJsonObject>();
		// UE 5.8: FJsonObject::Values keys are UE::FSharedString; copy per field.
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : JsonAttributes)
		{
			ProxyObject->JsonObject->SetField(Pair.Key, Pair.Value);
		}
		return true;
	}

	// Handle UObject inheritance (children of class)
	if (StructDefinition->IsA<UClass>())
	{
		// Structure points to the child
		const UObject* UnrealObject = static_cast<const UObject*>(ContainerPtr);
		if (!UnrealObject->IsValidLowLevelFast())
		{
			UE_LOG(
				LogQuestJsonParser,
				Error,
				TEXT("JsonAttributesToUStruct: StructDefinition = `%s` is a UClass and expected ContainerPtr to be an UObject. Memory corruption?"),
				*StructDefinition->GetPathName()
			);
			return false;
		}
		StructDefinition = UnrealObject->GetClass();
	}
	if (!StructDefinition->IsValidLowLevelFast())
	{
		UE_LOG(
			LogQuestJsonParser,
			Error,
			TEXT("JsonAttributesToUStruct: StructDefinition = `%s` is a UClass and expected ContainerPtr.Class to be valid. Memory corruption?"),
			*StructDefinition->GetPathName()
		);
		return false;
	}

	// iterate over the struct properties
	for (TFieldIterator<FProperty> PropIt(StructDefinition); PropIt; ++PropIt)
	{
		auto* Property = *PropIt;
		if (!ensure(Property))
			continue;

		const FString PropertyName = Property->GetName();

		// Check to see if we should ignore this property
		if (CheckFlags != 0 && !Property->HasAnyPropertyFlags(CheckFlags))
		{
			continue;
		}
		if (IEGQuestWriter::CanSkipProperty(Property))
		{
			continue;
		}

		// Find a JSON value matching this property name
		TSharedPtr<FJsonValue> JsonValue;
		for (auto& Elem : JsonAttributes)
		{
			// use case insensitive search since FName may change case strangely on us
			// TODO does this break on struct/classes with properties of similar name?
			if (PropertyName.Equals(Elem.Key, ESearchCase::IgnoreCase))
			{
				if (JsonValue.IsValid())
				{
					return false; // Ambiguous spelling of one reflected property.
				}
				JsonValue = Elem.Value;
			}
		}
		if (!JsonValue.IsValid())
		{
			// we allow values to not be found since this mirrors the typical UObject mantra that all the fields are optional when deserializing
			continue;
		}

		// Always pass direct value storage. This also keeps object elements inside
		// arrays/maps aligned with top-level object properties.
		void* ValuePtr = Property->ContainerPtrToValuePtr<void>(ContainerPtr, 0);

		// Convert the JsonValue to the Property
		if (!JsonValueToProperty(JsonValue, Property, ContainerPtr, ValuePtr))
		{
			UE_LOG(
				LogQuestJsonParser,
				Error,
				TEXT("JsonObjectToUStruct - Unable to parse %s.%s from JSON"),
				*StructDefinition->GetName(), *PropertyName
			);
			return false;
		}
		if (OutProperties)
		{
			OutProperties->Add(Property);
		}
	}

	return true;
}

////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
bool FEGQuestJsonParser::JsonObjectStringToUStruct(const UStruct* StructDefinition, void* ContainerPtr)
{
	TSharedPtr<FJsonObject> JsonObject;
	TSharedRef<TJsonReader<>> JsonReader = TJsonReaderFactory<>::Create(JsonString);
	if (!FJsonSerializer::Deserialize(JsonReader, JsonObject) || !JsonObject.IsValid())
	{
		UE_LOG(LogQuestJsonParser, Error, TEXT("Unable to parse JSON for %s"), *StructDefinition->GetName());
		return false;
	}
	if (!JsonObjectToUStruct(JsonObject.ToSharedRef(), StructDefinition, ContainerPtr, &ReadProperties))
	{
		UE_LOG(LogQuestJsonParser, Error, TEXT("Unable to deserialize JSON for %s"), *StructDefinition->GetName());
		return false;
	}
	return true;
}
