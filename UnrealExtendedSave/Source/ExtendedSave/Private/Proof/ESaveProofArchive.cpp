// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveProofArchive.h"

#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/UnrealType.h"

namespace ESaveProofPrivate
{
	/** How a reference is written. The numbers are in the files. */
	enum class EReference : uint8
	{
		None = 0,
		/** A saved actor or object: its id. */
		Saved = 1,
		/** A component of a saved actor: the actor's id and the component's name. */
		Component = 2,
		/** An object that lives inside a saved one: its class, its name and its own variables. */
		Inner = 3,
		/** The same object again: the place of its record in these bytes. */
		InnerElsewhere = 4,
		/** An asset or a class: its path. */
		Path = 5
	};
}

// FESaveProofContext

void FESaveProofContext::Add(UObject& Object, const FName Id)
{
	Objects.Add(Id, &Object);
	Ids.Add(FObjectKey(&Object), Id);
}

FName FESaveProofContext::FindId(const UObject* Object) const
{
	const FName* Id = Object ? Ids.Find(FObjectKey(Object)) : nullptr;
	return Id ? *Id : FName();
}

UObject* FESaveProofContext::FindObject(const FName Id) const
{
	const TWeakObjectPtr<UObject>* Object = Objects.Find(Id);
	return Object ? Object->Get() : nullptr;
}

bool FESaveProofContext::HasMarks(const UStruct* Struct)
{
	if (!Struct)
	{
		return false;
	}
	if (const bool* Known = MarkedStructs.Find(Struct))
	{
		return *Known;
	}
	bool bMarks = HasMarks(Struct->GetSuperStruct());
	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		bMarks |= It->GetOwnerStruct() == Struct && It->HasAnyPropertyFlags(CPF_SaveGame);
	}
	return MarkedStructs.Add(Struct, bMarks);
}

bool FESaveProofContext::IsTakenWhole(const UStruct* Struct)
{
	static const FName CoreTypes = TEXT("/Script/CoreUObject");
	static const FName EngineTypes = TEXT("/Script/Engine");
	if (!Struct || !Struct->IsA<UScriptStruct>())
	{
		return false;
	}
	const FName Package = Struct->GetOutermost()->GetFName();
	return Package == CoreTypes || Package == EngineTypes || !HasMarks(Struct);
}

// FESaveProofOrigin

FESaveProofOrigin FESaveProofOrigin::Current()
{
	TArray<uint8> Unused;
	const FMemoryWriter Writer(Unused);

	FESaveProofOrigin Origin;
	Origin.Package = Writer.UEVer();
	Origin.Engine = FEngineVersion::Current();
	Origin.Custom = FCurrentCustomVersions::GetAll();
	return Origin;
}

void FESaveProofOrigin::Serialize(FArchive& Ar)
{
	Ar << Package.FileVersionUE4;
	Ar << Package.FileVersionUE5;
	Ar << Engine;
	Custom.Serialize(Ar);
}

void FESaveProofOrigin::ApplyTo(FArchive& Reader) const
{
	Reader.SetUEVer(Package);
	Reader.SetEngineVer(Engine);
	Reader.SetCustomVersions(Custom);
}

// FESaveProofMarks

FESaveProofMarks::~FESaveProofMarks()
{
	for (FProperty* Property : Added)
	{
		Property->ClearPropertyFlags(CPF_SaveGame);
	}
}

void FESaveProofMarks::Visit(const UStruct* Struct, const bool bWhole, FESaveProofContext& Context)
{
	if (!Struct || Seen.Contains(Struct))
	{
		return;
	}
	Seen.Add(Struct);

	// Asked first: the marks below would change the answer.
	const bool bEverything = Context.IsTakenWhole(Struct) || bWhole;
	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		FProperty* Property = *It;
		if (bEverything && !Property->HasAnyPropertyFlags(CPF_SaveGame | CPF_Transient))
		{
			Property->SetPropertyFlags(CPF_SaveGame);
			Added.Add(Property);
		}
		VisitValue(Property, bWhole, Context);
	}
}

void FESaveProofMarks::VisitValue(const FProperty* Property, const bool bWhole, FESaveProofContext& Context)
{
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
	{
		Visit(StructProperty->Struct, bWhole, Context);
	}
	else if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
	{
		VisitValue(ArrayProperty->Inner, bWhole, Context);
	}
	else if (const FSetProperty* SetProperty = CastField<FSetProperty>(Property))
	{
		VisitValue(SetProperty->ElementProp, bWhole, Context);
	}
	else if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
	{
		VisitValue(MapProperty->KeyProp, bWhole, Context);
		VisitValue(MapProperty->ValueProp, bWhole, Context);
	}
}

// FESaveProofArchive

FESaveProofArchive::FESaveProofArchive(FArchive& InInnerArchive, const FESaveProofRules& InRules, FESaveProofContext& InContext)
	: FObjectAndNameAsStringProxyArchive(InInnerArchive, true)
	, Rules(InRules)
	, Context(InContext)
{
	ArIsSaveGame = Rules.Filter != EESaveProofFilter::Own;
	// Without defaults to compare with, Unreal compares with zero and leaves out what equals it.
	ArNoDelta = Rules.bWriteZeros;
}

void FESaveProofArchive::SerializeValues(UObject& Object)
{
	UClass* Class = Object.GetClass();
	if (Rules.Filter == EESaveProofFilter::Marked)
	{
		Marks.Visit(Class, Rules.bWhole, Context);
	}

	const TGuardValue<const FProperty*> EmptiedGuard(Emptied, nullptr);
	Open.Push(&Object);
	// Not the object's own Serialize: components of the engine write more there than their variables.
	Class->SerializeTaggedProperties(*this, reinterpret_cast<uint8*>(&Object), Class, nullptr);
	Open.Pop();
	CloseGate();
}

bool FESaveProofArchive::Takes(const FProperty* Property, const UStruct* In) const
{
	if (Property->HasAnyPropertyFlags(CPF_SaveGame))
	{
		return true;
	}
	if (Property->HasAnyPropertyFlags(CPF_Transient))
	{
		return false;
	}
	if (Rules.bWhole)
	{
		return true;
	}
	const UStruct* Owner = Property->GetOwnerStruct();
	const UStruct* Struct = In && In->IsChildOf(Owner) ? In : Owner;
	return Context.IsTakenWhole(Struct);
}

bool FESaveProofArchive::ShouldSkipProperty(const FProperty* InProperty) const
{
	if (Rules.Filter == EESaveProofFilter::Unreal)
	{
		return false;
	}
	if (!Takes(InProperty, OpenStructs.IsEmpty() ? nullptr : OpenStructs.Last()))
	{
		return true;
	}
	// Unreal asks this and, right behind it, its own flags. What the archive takes has to get past both.
	const_cast<FESaveProofArchive*>(this)->OpenGate(InProperty);
	return false;
}

void FESaveProofArchive::OpenGate(const FProperty* Property)
{
	if (Rules.Filter == EESaveProofFilter::Switched && !Property->HasAnyPropertyFlags(CPF_SaveGame))
	{
		ArIsSaveGame = false;
		bGateOpen = true;
	}
	if (Rules.bTakeTransient && Property->HasAnyPropertyFlags(CPF_Transient))
	{
		SetIsPersistent(false);
		bGateOpen = true;
	}
}

void FESaveProofArchive::CloseGate()
{
	if (bGateOpen)
	{
		bGateOpen = false;
		ArIsSaveGame = Rules.Filter != EESaveProofFilter::Own;
		SetIsPersistent(true);
	}
}

void FESaveProofArchive::PushSerializedProperty(FProperty* InProperty, const bool bIsEditorOnlyProperty)
{
	CloseGate();

	const UStruct* Struct = nullptr;
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(InProperty))
	{
		Struct = StructProperty->Struct;
	}
	OpenStructs.Push(Struct);

	// A variable of the object itself, about to be read. The elements of a fixed array come one by one, right
	// after each other: all of them are emptied with the first.
	if (IsLoading() && Rules.bEmptyFirst && InProperty != Emptied && InProperty->GetOwner<UClass>())
	{
		Emptied = InProperty;
		for (int32 Index = 0; Index < InProperty->ArrayDim; ++Index)
		{
			EmptyMapsAndSets(InProperty, InProperty->ContainerPtrToValuePtr<void>(Open.Last(), Index));
		}
	}

	FObjectAndNameAsStringProxyArchive::PushSerializedProperty(InProperty, bIsEditorOnlyProperty);
	if (Rules.bKnowPlace)
	{
		// The line above only tells the archive behind this one. Before Unreal says what the entries of a list are,
		// it asks this one whether it is at that list.
		FArchive::PushSerializedProperty(InProperty, bIsEditorOnlyProperty);
	}
}

void FESaveProofArchive::PopSerializedProperty(FProperty* InProperty, const bool bIsEditorOnlyProperty)
{
	if (Rules.bKnowPlace)
	{
		FArchive::PopSerializedProperty(InProperty, bIsEditorOnlyProperty);
	}
	FObjectAndNameAsStringProxyArchive::PopSerializedProperty(InProperty, bIsEditorOnlyProperty);
	OpenStructs.Pop();
}

void FESaveProofArchive::EmptyMapsAndSets(const FProperty* Property, void* Value) const
{
	if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
	{
		FScriptMapHelper Helper(MapProperty, Value);
		Helper.EmptyValues();
	}
	else if (const FSetProperty* SetProperty = CastField<FSetProperty>(Property))
	{
		FScriptSetHelper Helper(SetProperty, Value);
		Helper.EmptyElements();
	}
	else if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
	{
		for (TFieldIterator<FProperty> It(StructProperty->Struct); It; ++It)
		{
			for (int32 Index = 0; Index < It->ArrayDim && Takes(*It, StructProperty->Struct); ++Index)
			{
				EmptyMapsAndSets(*It, It->ContainerPtrToValuePtr<void>(Value, Index));
			}
		}
	}
}

void FESaveProofArchive::Serialize(void* Data, const int64 Size)
{
	CloseGate();
	FObjectAndNameAsStringProxyArchive::Serialize(Data, Size);
}

FArchive& FESaveProofArchive::operator<<(FName& Value)
{
	CloseGate();
	return FNameAsStringProxyArchive::operator<<(Value);
}

FArchive& FESaveProofArchive::operator<<(UObject*& Object)
{
	if (IsLoading())
	{
		Object = ReadReference();
	}
	else
	{
		WriteReference(Object);
	}

	// An instanced struct names its type this way, right before its fields.
	const UScriptStruct* Struct = Rules.Filter == EESaveProofFilter::Marked ? Cast<UScriptStruct>(Object) : nullptr;
	Marks.Visit(Struct, Rules.bWhole, Context);
	return *this;
}

FArchive& FESaveProofArchive::operator<<(FObjectPtr& Object)
{
	FArchive& Ar = *this;
	UObject* Raw = IsLoading() ? nullptr : Object.Get();
	Ar << Raw;
	if (IsLoading())
	{
		Object = FObjectPtr(Raw);
	}
	return *this;
}

FArchive& FESaveProofArchive::operator<<(FWeakObjectPtr& Object)
{
	FArchive& Ar = *this;
	UObject* Raw = IsLoading() ? nullptr : Object.Get();
	Ar << Raw;
	if (IsLoading())
	{
		Object = Raw;
	}
	return *this;
}

void FESaveProofArchive::WriteReference(UObject* Object)
{
	using namespace ESaveProofPrivate;
	FArchive& Ar = *this;

	uint8 Kind = static_cast<uint8>(EReference::None);
	if (!IsValid(Object))
	{
		Ar << Kind;
		return;
	}

	FName Id = Context.FindId(Object);
	if (!Id.IsNone())
	{
		Kind = static_cast<uint8>(EReference::Saved);
		Ar << Kind << Id;
		return;
	}

	if (const UActorComponent* Component = Cast<UActorComponent>(Object))
	{
		FName OwnerId = Context.FindId(Component->GetOwner());
		if (!OwnerId.IsNone())
		{
			Kind = static_cast<uint8>(EReference::Component);
			FName ComponentName = Component->GetFName();
			Ar << Kind << OwnerId << ComponentName;
			return;
		}
	}
	else if (LivesInSavedObject(*Object))
	{
		WriteInner(*Object);
		return;
	}
	else if (Object->IsAsset() || Object->IsA<UField>())
	{
		Kind = static_cast<uint8>(EReference::Path);
		FString ObjectPath = Object->GetPathName();
		Ar << Kind << ObjectPath;
		return;
	}

	Context.Lost.Add(Object->GetPathName());
	Ar << Kind;
}

UObject* FESaveProofArchive::ReadReference()
{
	using namespace ESaveProofPrivate;
	FArchive& Ar = *this;

	uint8 Kind = 0;
	Ar << Kind;
	switch (static_cast<EReference>(Kind))
	{
	case EReference::None:
		return nullptr;

	case EReference::Saved:
	{
		FName Id;
		Ar << Id;
		return Context.FindObject(Id);
	}

	case EReference::Component:
	{
		FName OwnerId;
		FName ComponentName;
		Ar << OwnerId << ComponentName;
		AActor* Owner = Cast<AActor>(Context.FindObject(OwnerId));
		return Owner ? FindObjectFast<UActorComponent>(Owner, ComponentName) : nullptr;
	}

	case EReference::Inner:
		return ReadInner();

	case EReference::InnerElsewhere:
	{
		int64 Place = 0;
		Ar << Place;
		if (UObject* const* Known = ReadObjects.Find(Place))
		{
			return *Known;
		}
		// Not read yet: the first variable that held the object is gone from the class.
		const int64 Here = Tell();
		if (Place < 0 || Place >= Here)
		{
			SetError();
			return nullptr;
		}
		Seek(Place);
		UObject* Object = ReadInner();
		Seek(Here);
		return Object;
	}

	case EReference::Path:
	{
		FString ObjectPath;
		Ar << ObjectPath;
		FSoftObjectPath SoftPath(ObjectPath);
		SoftPath.FixupCoreRedirects();
		return SoftPath.TryLoad();
	}

	default:
		SetError();
		return nullptr;
	}
}

void FESaveProofArchive::WriteInner(UObject& Object)
{
	using namespace ESaveProofPrivate;
	FArchive& Ar = *this;

	if (const int64* Known = WrittenObjects.Find(&Object))
	{
		uint8 Kind = static_cast<uint8>(EReference::InnerElsewhere);
		int64 Place = *Known;
		Ar << Kind << Place;
		return;
	}

	uint8 Kind = static_cast<uint8>(EReference::Inner);
	Ar << Kind;
	// Known before its variables are written: one of them may lead back to it.
	WrittenObjects.Add(&Object, Tell());

	FString ClassPath = Object.GetClass()->GetPathName();
	FName ObjectName = Object.GetFName();
	Ar << ClassPath << ObjectName;

	// With the size, a build that no longer has the class can go on behind the object.
	const int64 SizeAt = Tell();
	int32 Size = 0;
	Ar << Size;
	const int64 Start = Tell();
	SerializeValues(Object);
	const int64 End = Tell();
	Size = static_cast<int32>(End - Start);
	Seek(SizeAt);
	Ar << Size;
	Seek(End);
}

UObject* FESaveProofArchive::ReadInner()
{
	FArchive& Ar = *this;

	const int64 Place = Tell();
	FString ClassPath;
	FName ObjectName;
	int32 Size = 0;
	Ar << ClassPath << ObjectName << Size;
	const int64 End = Tell() + Size;
	if (IsError() || Size < 0 || End > TotalSize())
	{
		SetError();
		return nullptr;
	}

	FSoftClassPath SoftClass(ClassPath);
	SoftClass.FixupCoreRedirects();
	UClass* Class = SoftClass.TryLoadClass<UObject>();
	UObject* Object = Class ? MakeInner(Class, ObjectName) : nullptr;
	ReadObjects.Add(Place, Object);
	if (Object)
	{
		SerializeValues(*Object);
		if (Tell() != End)
		{
			SetError();
		}
	}
	Seek(End);
	return Object;
}

UObject* FESaveProofArchive::MakeInner(UClass* Class, const FName Name) const
{
	UObject* Outer = Open.Last();
	const UClass* Within = Class->ClassWithin;
	if (Class->HasAnyClassFlags(CLASS_Abstract) || !Outer->IsA(Within))
	{
		return nullptr;
	}
	UObject* Existing = FindObjectFast<UObject>(Outer, Name);
	if (Existing && Existing->HasAnyFlags(RF_DefaultSubObject) && Existing->GetClass() == Class)
	{
		return Existing;
	}
	const FName FreeName = Existing ? FName() : Name;
	return NewObject<UObject>(Outer, Class, FreeName);
}

bool FESaveProofArchive::LivesInSavedObject(const UObject& Object) const
{
	for (UObject* Outer = Object.GetOuter(); Outer; Outer = Outer->GetOuter())
	{
		if (Open.Contains(Outer) || !Context.FindId(Outer).IsNone())
		{
			return true;
		}
	}
	return false;
}

// Functions

TArray<uint8> ESaveProof::Write(UObject& Object, const FESaveProofRules& Rules, FESaveProofContext& Context)
{
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes, true);
	FESaveProofOrigin::Current().Serialize(Writer);

	FESaveProofArchive Ar(Writer, Rules, Context);
	Ar.SerializeValues(Object);
	return Bytes;
}

bool ESaveProof::Read(UObject& Object, const TArray<uint8>& Bytes, const FESaveProofRules& Rules, FESaveProofContext& Context)
{
	FMemoryReader Reader(Bytes, true);
	FESaveProofOrigin Origin;
	Origin.Serialize(Reader);
	Origin.ApplyTo(Reader);

	FESaveProofArchive Ar(Reader, Rules, Context);
	Ar.SerializeValues(Object);
	return !Ar.IsError() && !Reader.IsError() && Reader.Tell() == Reader.TotalSize();
}
