// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveWriter.h"

#include "Components/ActorComponent.h"
#include "Engine/World.h"
#include "ESaveableInterface.h"
#include "ESaveValueArchive.h"
#include "ESaveValueList.h"
#include "GameFramework/Actor.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/StructuredArchiveAdapters.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/EnumProperty.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"

namespace ESaveWriterPrivate
{
	/** Whether Object can be found again by its path: an asset, or something inside one. */
	bool IsPartOfAsset(const UObject& Object)
	{
		const UPackage* Package = Object.GetPackage();
		return Package != GetTransientPackage() && !Package->HasAnyFlags(RF_Transient) && !Object.IsA<UWorld>() && !Object.GetTypedOuter<UWorld>();
	}

	FString GetPath(const FSoftObjectPath& Path)
	{
		// While playing in the editor a level has another name, which means nothing in the next session.
		return UWorld::RemovePIEPrefix(Path.ToString());
	}
}

/** Writes the values of one object or struct. */
class FESaveWriter::FValues
{
public:
	FValues(FESaveWriter& InWriter, TArray<uint8>& OutBytes)
		: Writer(InWriter)
		, Memory(OutBytes, /*bIsPersistent*/ true)
		, Archive(Memory, [this](UObject*& Object) { WriteReference(Object); })
		, Ar(Archive)
	{
	}

	void WriteVariables(const UStruct* Struct, const void* Container, const bool bWhole, const UObject* Object = nullptr)
	{
		for (const FESaveVariable& Variable : Writer.Layouts.Get(Struct, bWhole))
		{
			if (Variable.bReadOnly)
			{
				continue;
			}
			if (Object)
			{
				Writer.CurrentObject = Object;
				Writer.CurrentVariable = &Variable;
			}
			uint64 Number = Variable.Number;
			Ar << Number;
			const FSized Sized(Ar);
			if (Variable.Property->ArrayDim > 1)
			{
				int32 Count = Variable.Property->ArrayDim;
				Ar << Count;
			}
			for (int32 Index = 0; Index < Variable.Property->ArrayDim; ++Index)
			{
				WriteValue(Variable.Property, Variable.Property->ContainerPtrToValuePtr<void>(Container, Index), bWhole);
			}
		}
		uint64 End = 0;
		Ar << End;
	}

private:
	/** Writes the size of what is written while it exists in front of it. */
	struct FSized
	{
		explicit FSized(FArchive& InAr)
			: SizedAr(InAr)
			, SizeAt(InAr.Tell())
		{
			int32 Size = 0;
			SizedAr << Size;
		}

		~FSized()
		{
			const int64 End = SizedAr.Tell();
			int32 Size = static_cast<int32>(End - SizeAt - static_cast<int64>(sizeof(int32)));
			SizedAr.Seek(SizeAt);
			SizedAr << Size;
			SizedAr.Seek(End);
		}

		FSized(const FSized&) = delete;
		FSized& operator=(const FSized&) = delete;

	private:
		FArchive& SizedAr;
		int64 SizeAt;
	};

	void WriteText(FString Text)
	{
		Ar << Text;
	}

	/** Sparse collections cannot be written in bulk, but their numeric type is constant. */
	void WriteElement(const FProperty* Property, const void* Value, const bool bWhole, const int32 NumberSize)
	{
		if (NumberSize > 0)
		{
			Ar.Serialize(const_cast<void*>(Value), NumberSize);
		}
		else
		{
			WriteValue(Property, Value, bWhole);
		}
	}

	void WriteValue(const FProperty* Property, const void* Value, const bool bWhole)
	{
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			WriteStruct(StructProperty->Struct, Value, bWhole);
		}
		else if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
		{
			FScriptArrayHelper Helper(ArrayProperty, Value);
			int32 Count = Helper.Num();
			Ar << Count;
			const FESaveValueType Number = ESaveValues::GetNumberType(ArrayProperty->Inner);
			if (Count > 0 && Number.IsNumber())
			{
				Ar.Serialize(Helper.GetRawPtr(0), static_cast<int64>(Count) * Number.Size);
				return;
			}
			for (int32 Index = 0; Index < Count; ++Index)
			{
				WriteValue(ArrayProperty->Inner, Helper.GetRawPtr(Index), bWhole);
			}
		}
		else if (const FSetProperty* SetProperty = CastField<FSetProperty>(Property))
		{
			FScriptSetHelper Helper(SetProperty, Value);
			int32 Count = Helper.Num();
			Ar << Count;
			const int32 ElementBytes = ESaveValues::GetNumberType(SetProperty->ElementProp).Size;
			for (int32 Index = 0; Index < Helper.GetMaxIndex(); ++Index)
			{
				if (Helper.IsValidIndex(Index))
				{
					WriteElement(SetProperty->ElementProp, Helper.GetElementPtr(Index), bWhole, ElementBytes);
				}
			}
		}
		else if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
		{
			FScriptMapHelper Helper(MapProperty, Value);
			int32 Count = Helper.Num();
			Ar << Count;
			const int32 KeyBytes = ESaveValues::GetNumberType(MapProperty->KeyProp).Size;
			const int32 ValueBytes = ESaveValues::GetNumberType(MapProperty->ValueProp).Size;
			for (int32 Index = 0; Index < Helper.GetMaxIndex(); ++Index)
			{
				if (Helper.IsValidIndex(Index))
				{
					WriteElement(MapProperty->KeyProp, Helper.GetKeyPtr(Index), bWhole, KeyBytes);
					WriteElement(MapProperty->ValueProp, Helper.GetValuePtr(Index), bWhole, ValueBytes);
				}
			}
		}
		else if (const FSoftObjectProperty* SoftProperty = CastField<FSoftObjectProperty>(Property))
		{
			WriteText(ESaveWriterPrivate::GetPath(SoftProperty->GetPropertyValue(Value).ToSoftObjectPath()));
		}
		else if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property))
		{
			WriteReference(ObjectProperty->GetObjectPropertyValue(Value));
		}
		else if (const FInterfaceProperty* InterfaceProperty = CastField<FInterfaceProperty>(Property))
		{
			WriteReference(InterfaceProperty->GetPropertyValue(Value).GetObject());
		}
		else if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(Property))
		{
			uint8 Flag = BoolProperty->GetPropertyValue(Value) ? 1 : 0;
			Ar << Flag;
		}
		else if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
		{
			WriteEnum(EnumProperty->GetEnum(), EnumProperty->GetUnderlyingProperty()->GetSignedIntPropertyValue(Value));
		}
		else if (const FNumericProperty* NumericProperty = CastField<FNumericProperty>(Property))
		{
			if (const UEnum* Enum = NumericProperty->GetIntPropertyEnum())
			{
				WriteEnum(Enum, NumericProperty->GetSignedIntPropertyValue(Value));
			}
			else
			{
				Ar.Serialize(const_cast<void*>(Value), NumericProperty->GetElementSize());
			}
		}
		else if (const FStrProperty* StringProperty = CastField<FStrProperty>(Property))
		{
			WriteText(StringProperty->GetPropertyValue(Value));
		}
		else if (const FNameProperty* NameProperty = CastField<FNameProperty>(Property))
		{
			FName Name = NameProperty->GetPropertyValue(Value);
			Ar << Name;
		}
		else if (const FTextProperty* TextProperty = CastField<FTextProperty>(Property))
		{
			FText Text = TextProperty->GetPropertyValue(Value);
			Ar << Text;
		}
		else
		{
			const FSized Sized(Ar);
			FStructuredArchiveFromArchive Structured(Ar);
			Property->SerializeItem(Structured.GetSlot(), const_cast<void*>(Value), nullptr);
		}
	}

	void WriteEnum(const UEnum* Enum, const int64 Number)
	{
		const int32 Index = Enum ? Enum->GetIndexByValue(Number) : INDEX_NONE;
		const FString Name = Index == INDEX_NONE ? FString() : Enum->GetNameStringByIndex(Index);
		// Several flags in one value have no name of their own, or that of the entry Unreal adds behind the last one.
		WriteText(Name.IsEmpty() || Name.EndsWith(TEXT("_MAX")) ? FString::Printf(TEXT("#%lld"), Number) : Name);
	}

	void WriteStruct(UScriptStruct* Struct, const void* Value, const bool bWhole)
	{
		if (ESaveValues::IsPathStruct(Struct))
		{
			WriteText(ESaveWriterPrivate::GetPath(*static_cast<const FSoftObjectPath*>(Value)));
		}
		else if (ESaveValues::IsInstancedStruct(Struct))
		{
			const FInstancedStruct& Instanced = *static_cast<const FInstancedStruct*>(Value);
			UScriptStruct* InnerStruct = const_cast<UScriptStruct*>(Instanced.GetScriptStruct());
			uint64 Type = InnerStruct ? Writer.Names.Add(FString(), FESaveLayouts::Describe(InnerStruct)) : 0;
			Ar << Type;
			if (InnerStruct)
			{
				const FSized Sized(Ar);
				WriteStruct(InnerStruct, Instanced.GetMemory(), bWhole);
			}
		}
		else if ((Struct->StructFlags & STRUCT_SerializeNative) != 0)
		{
			const FSized Sized(Ar);
			Struct->SerializeItem(Ar, const_cast<void*>(Value), nullptr);
		}
		else
		{
			WriteVariables(Struct, Value, bWhole || Writer.Layouts.IsTakenWhole(Struct));
		}
	}

	void WriteReference(UObject* Object)
	{
		FTarget Target = IsValid(Object) ? Writer.FindTarget(*Object) : FTarget();
		uint8 Kind = static_cast<uint8>(Target.Kind);
		Ar << Kind;
		switch (Target.Kind)
		{
		case EESaveReferenceKind::Saved:
			Ar << Target.Id;
			break;
		case EESaveReferenceKind::Component:
			Ar << Target.Id << Target.Component;
			break;
		case EESaveReferenceKind::Inner:
			Ar << Target.Inner;
			break;
		case EESaveReferenceKind::Path:
			Ar << Target.Path;
			break;
		default:
			break;
		}
	}

	FESaveWriter& Writer;
	FMemoryWriter Memory;
	FESaveValueArchive Archive;
	/** The archive as what it is based on: only there are all of Unreal's operators in sight. */
	FArchive& Ar;
};

FESaveWriter::FESaveWriter(IESaveDirectory& InDirectory, FESaveNames& InNames, const bool bInTells)
	: Directory(InDirectory)
	, Names(InNames)
	, Layouts(&InNames)
	, bTells(bInTells)
{
}

void FESaveWriter::Write(UObject& Object, TConstArrayView<UActorComponent*> Components, const bool bWhole, FESaveRecord& OutRecord)
{
	Subject = &Object;
	Record = &OutRecord;
	bTakesAll = bWhole;
	InnerObjects.Reset();
	InnerIndexes.Reset();
	OutRecord.Inner.Reset();
	OutRecord.Components.Reset();

	OutRecord.Values = WriteObject(Object);
	for (UActorComponent* Component : Components)
	{
		if (!IsValid(Component))
		{
			continue;
		}
		FESaveComponentRecord& ComponentRecord = OutRecord.Components.AddDefaulted_GetRef();
		ComponentRecord.Name = Component->GetFName();
		ComponentRecord.Values = WriteObject(*Component);
	}
	// Each of these can lead to more, which are added behind it.
	for (int32 Index = 0; Index < InnerObjects.Num(); ++Index)
	{
		UObject* Inner = InnerObjects[Index];
		if (bTells && IsValid(Inner) && Inner->GetClass()->ImplementsInterface(UESaveable::StaticClass()))
		{
			IESaveable::Execute_OnBeforeSave(Inner);
		}
		if (!IsValid(Inner))
		{
			// Keep the index valid for references that were written before the callback.
			OutRecord.Inner[Index].Class.Reset();
			continue;
		}
		TArray<uint8> Values = WriteObject(*Inner);
		OutRecord.Inner[Index].Values = MoveTemp(Values);
	}

	Subject = nullptr;
	Record = nullptr;
	CurrentObject = nullptr;
	CurrentVariable = nullptr;
}

TArray<uint8> FESaveWriter::WriteObject(UObject& Object)
{
	TArray<uint8> Values;
	FValues(*this, Values).WriteVariables(Object.GetClass(), &Object, bTakesAll, &Object);
	return Values;
}

bool FESaveWriter::WriteOver(const UScriptStruct* Struct, const void* Value, TArray<uint8>& Values)
{
	bUnsupportedReference = false;
	TArray<uint8> Written;
	FValues(*this, Written).WriteVariables(Struct, Value, /*bWhole*/ true);
	if (bUnsupportedReference)
	{
		return false;
	}
	return ESaveValueList::Merge(Names, Values, MoveTemp(Written));
}

void FESaveWriter::Report(const FString& Problem) const
{
	Directory.Report(CurrentObject && CurrentVariable
		? FString::Printf(TEXT("%s.%s"), *CurrentObject->GetClass()->GetName(), *CurrentVariable->Property->GetName())
		: FString(TEXT("A saved struct")), Problem);
}

FESaveWriter::FTarget FESaveWriter::FindTarget(UObject& Object)
{
	using namespace ESaveWriterPrivate;

	FTarget Target;
	if (&Object == Subject)
	{
		Target.Kind = EESaveReferenceKind::Saved;
		return Target;
	}
	if (Object.IsA<UField>() || Object.IsTemplate() || IsPartOfAsset(Object))
	{
		Target.Kind = EESaveReferenceKind::Path;
		Target.Path = GetPath(FSoftObjectPath(&Object));
		return Target;
	}

	// A migration writes individual fields, without a directory or a record to own inner objects.
	// Reject the update as a whole instead of writing a null reference over an existing one.
	if (!Record)
	{
		bUnsupportedReference = true;
		return Target;
	}

	const UActorComponent* Component = Cast<UActorComponent>(&Object);
	if (const AActor* Actor = Component ? Component->GetOwner() : Cast<AActor>(&Object))
	{
		Target.Id = Actor == Subject ? FName() : Directory.GetId(*Actor);
		if (Actor != Subject && Target.Id.IsNone())
		{
			Report(FString::Printf(TEXT("points to %s, which a load could not find again. Give that actor a Saveable component."), *Actor->GetName()));
			return Target;
		}
		Target.Kind = Component ? EESaveReferenceKind::Component : EESaveReferenceKind::Saved;
		Target.Component = Component ? Component->GetFName() : FName();
		return Target;
	}

	Target.Id = Directory.GetId(Object);
	if (!Target.Id.IsNone())
	{
		Target.Kind = EESaveReferenceKind::Saved;
		return Target;
	}

	Target.Inner = FindOrAddInner(Object);
	if (Target.Inner != INDEX_NONE)
	{
		Target.Kind = EESaveReferenceKind::Inner;
		return Target;
	}

	Target.Kind = ESaveValues::IsClassOfUnreal(Object.GetClass()) ? EESaveReferenceKind::Kept : EESaveReferenceKind::None;
	Report(FString::Printf(TEXT("points to a %s, which is not saved: %s"), *Object.GetClass()->GetName(), Target.Kind == EESaveReferenceKind::Kept
		? TEXT("the game has to make it again itself.")
		: TEXT("it lives outside of what is saved and its class has no variable marked SaveGame.")));
	return Target;
}

int32 FESaveWriter::FindOrAddInner(UObject& Object)
{
	if (const int32* Known = InnerIndexes.Find(&Object))
	{
		return *Known;
	}

	// The closest thing around it that a load brings back.
	const UObject* Home = nullptr;
	FName HomeId;
	for (const UObject* Outer = Object.GetOuter(); Outer && !Home; Outer = Outer->GetOuter())
	{
		HomeId = Outer == Subject || Outer->IsA<UActorComponent>() ? FName() : Directory.GetId(*Outer);
		Home = Outer == Subject || !HomeId.IsNone() ? Outer : nullptr;
	}

	const bool bHasState = bTakesAll || Layouts.Get(Object.GetClass(), false).Num() > 0;
	if (Home)
	{
		// Without anything to save it is still there, and its class may be all that matters.
		if (!bHasState && ESaveValues::IsClassOfUnreal(Object.GetClass()))
		{
			return INDEX_NONE;
		}
	}
	else if (!bHasState || (bTakesAll && !Object.GetOuter()->IsA<UPackage>() && !FESaveLayouts::HasMarks(Object.GetClass())))
	{
		// It belongs to something else in the game, such as a subsystem or a widget.
		return INDEX_NONE;
	}

	FESaveInnerObject& Inner = Record->Inner.AddDefaulted_GetRef();
	Inner.Class = FSoftClassPath(Object.GetClass());
	Inner.Path = Home ? Object.GetPathName(Home) : Object.GetName();
	Inner.Owner = HomeId;
	InnerObjects.Add(&Object);
	return InnerIndexes.Add(&Object, InnerObjects.Num() - 1);
}
