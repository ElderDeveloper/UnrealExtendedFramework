// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveReader.h"

#include "Components/ActorComponent.h"
#include "ESaveFile.h"
#include "ESaveGameData.h"
#include "ESaveValueArchive.h"
#include "GameFramework/Actor.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/StructuredArchiveAdapters.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/EnumProperty.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"

namespace ESaveReaderPrivate
{
	UActorComponent* FindComponent(const UObject* Actor, const FName Name)
	{
		const TInlineComponentArray<UActorComponent*> Components(Cast<AActor>(Actor));
		UActorComponent* const* Found = Components.FindByPredicate([Name](const UActorComponent* Component) { return Component && Component->GetFName() == Name; });
		return Found ? *Found : nullptr;
	}

	template <typename T>
	T ReadNumber(FArchive& Ar)
	{
		T Number = 0;
		Ar.Serialize(&Number, sizeof(T));
		return Number;
	}

	/** Path, or what it is called today. */
	FSoftObjectPath FollowRedirects(const FString& Path)
	{
		FSoftObjectPath SoftPath;
		if (!Path.IsEmpty())
		{
			SoftPath = FSoftObjectPath(Path);
			SoftPath.FixupCoreRedirects();
		}
		return SoftPath;
	}

	UObject* LoadPath(const FString& Path)
	{
		return Path.IsEmpty() ? nullptr : FollowRedirects(Path).TryLoad();
	}

	int32 CountDots(const FString& Path)
	{
		int32 Dots = 0;
		for (const TCHAR Character : Path)
		{
			Dots += Character == TEXT('.') ? 1 : 0;
		}
		return Dots;
	}
}

/** Reads the values of one object or struct. */
class FESaveReader::FValues
{
public:
	/** Subject and Holder are null when there is only a struct. */
	FValues(FESaveReader& InReader, const FSubject* InSubject, const TArray<uint8>& InValues, UObject* InHolder, const int32 Build)
		: Reader(InReader)
		, Subject(InSubject)
		, Values(InValues)
		, Holder(InHolder)
		, Memory(InValues)
		, Archive(FESaveBuild::Prepare(Memory, InReader.FindBuild(Build)), [this](UObject*& Object)
		{
			bool bKept = false;
			Object = ReadReference(bKept);
		})
		, Ar(Archive)
	{
	}

	bool IsComplete() const { return !Ar.IsError() && NumDamaged == 0 && Ar.Tell() == Ar.TotalSize(); }

	/** Object is set for the variables of the object itself, not for those of a struct in it. */
	void ReadVariables(const UStruct* Struct, void* Container, const bool bWhole, UObject* Object = nullptr)
	{
		FLayout& Layout = Reader.GetLayout(Struct, bWhole);
		int32 Next = 0;
		while (true)
		{
			const int64 Start = Ar.Tell();
			FHead Head;
			if (!ReadHead(Head))
			{
				return;
			}
			if (const FESaveVariable* Variable = FindVariable(Struct, Layout, Head, Next))
			{
				const FESaveValueLimit Limit(Memory, Head.End);
				const int32 MissingBefore = NumMissing;
				Problem.Reset();
				if (!ReadVariable(*Variable, Container, Head.Saved->Type, bWhole) && Problem.IsEmpty())
				{
					Problem = FString::Printf(TEXT("was saved as %s and is %s today; it keeps its current value."), *Head.Saved->TypeText, *Variable->Type);
				}
				if (!Problem.IsEmpty())
				{
					Reader.Directory.Report(FString::Printf(TEXT("%s.%s"), *Struct->GetName(), *Variable->Property->GetName()), Problem);
					Problem.Reset();
				}
				if (Object && Subject && NumMissing != MissingBefore)
				{
					FMissing& Entry = Reader.Missing.AddDefaulted_GetRef();
					Entry.Subject = Subject;
					Entry.Values = &Values;
					Entry.Holder = Object;
					Entry.Start = Start;
				}
			}
			Ar.Seek(Head.End);
		}
	}

	/** Reads one variable of the object again. */
	void ReadVariableAt(const int64 Start, const bool bWhole)
	{
		Ar.Seek(Start);
		FHead Head;
		int32 Next = 0;
		const FESaveVariable* Variable = ReadHead(Head) ? FindVariable(Holder->GetClass(), Reader.GetLayout(Holder->GetClass(), bWhole), Head, Next) : nullptr;
		if (Variable)
		{
			const FESaveValueLimit Limit(Memory, Head.End);
			ReadVariable(*Variable, Holder, Head.Saved->Type, bWhole);
		}
	}

private:
	struct FHead
	{
		uint64 Number = 0;
		const FSavedVariable* Saved = nullptr;
		int64 End = 0;
	};

	/** A plain value on its way from one type to another. */
	struct FPlain
	{
		enum class EKind : uint8 { Whole, Unsigned, Real, Text };
		EKind Kind = EKind::Whole;
		int64 Whole = 0;
		uint64 Unsigned = 0;
		double Real = 0.0;
		FString String;
		/** Set for what was saved as a text, with its key for other languages. */
		TOptional<FText> Text;

		/** Text exported by GetSavedVariable can be an exact integer or a real in scientific notation. */
		bool ParseNumber(const FString& Input)
		{
			int32 At = 0;
			const auto SkipSign = [&Input, &At]()
			{
				if (At < Input.Len() && (Input[At] == TEXT('+') || Input[At] == TEXT('-'))) ++At;
			};
			const auto ReadDigits = [&Input, &At]()
			{
				const int32 Start = At;
				while (At < Input.Len() && Input[At] >= TEXT('0') && Input[At] <= TEXT('9')) ++At;
				return At > Start;
			};
			SkipSign();
			bool bHasDigits = ReadDigits();
			const bool bDecimal = At < Input.Len() && Input[At] == TEXT('.');
			if (bDecimal)
			{
				++At;
				bHasDigits |= ReadDigits();
			}
			if (!bHasDigits) return false;
			const bool bExponent = At < Input.Len() && (Input[At] == TEXT('e') || Input[At] == TEXT('E'));
			if (bExponent)
			{
				++At;
				SkipSign();
				if (!ReadDigits()) return false;
			}
			if (At != Input.Len()) return false;
			if (bDecimal || bExponent)
			{
				Kind = EKind::Real;
				Real = FCString::Atod(*Input);
				return FMath::IsFinite(Real);
			}
			if (Input.StartsWith(TEXT("-")))
			{
				Kind = EKind::Whole;
				Whole = FCString::Strtoi64(*Input, nullptr, 10);
			}
			else
			{
				Kind = EKind::Unsigned;
				Unsigned = FCString::Strtoui64(*Input, nullptr, 10);
			}
			return true;
		}

		int64 GetWhole() const
		{
			if (Kind == EKind::Real)
			{
				if (Real >= static_cast<double>(MAX_int64)) return MAX_int64;
				if (Real <= static_cast<double>(MIN_int64)) return MIN_int64;
				return static_cast<int64>(Real);
			}
			return Kind == EKind::Unsigned ? static_cast<int64>(FMath::Min(Unsigned, static_cast<uint64>(MAX_int64))) : Whole;
		}

		uint64 GetUnsigned() const
		{
			if (Kind == EKind::Real)
			{
				if (Real >= static_cast<double>(MAX_uint64)) return MAX_uint64;
				return Real > 0.0 ? static_cast<uint64>(Real) : 0;
			}
			return Kind == EKind::Unsigned ? Unsigned : Whole > 0 ? static_cast<uint64>(Whole) : 0;
		}

		double GetReal() const
		{
			return Kind == EKind::Unsigned ? static_cast<double>(Unsigned) : Kind == EKind::Whole ? static_cast<double>(Whole) : Real;
		}

		FString GetString() const
		{
			if (Kind == EKind::Unsigned)
			{
				return LexToString(Unsigned);
			}
			return Kind == EKind::Text ? String : Kind == EKind::Whole ? LexToString(Whole) : FString::SanitizeFloat(Real);
		}
	};

	/** Reads a size and, at its end, goes to what is behind it whatever was read. */
	struct FSized
	{
		FSized(FArchive& InAr, FMemoryReader& InMemory)
			: SizedAr(InAr)
		{
			int32 Size = 0;
			SizedAr << Size;
			End = SizedAr.Tell();
			if (SizedAr.IsError() || Size < 0 || Size > SizedAr.TotalSize() - End)
			{
				SizedAr.SetError();
				return;
			}
			End += Size;
			Limit.Emplace(InMemory, End);
		}

		~FSized()
		{
			SizedAr.Seek(End);
		}

		FSized(const FSized&) = delete;
		FSized& operator=(const FSized&) = delete;

	private:
		FArchive& SizedAr;
		int64 End = 0;
		TOptional<FESaveValueLimit> Limit;
	};

	/** False at the end of the variables, or when the bytes are not whole. */
	bool ReadHead(FHead& OutHead)
	{
		Ar << OutHead.Number;
		if (OutHead.Number == 0 && !Ar.IsError())
		{
			return false;
		}
		int32 Size = 0;
		Ar << Size;
		OutHead.Saved = Reader.FindSaved(OutHead.Number);
		OutHead.End = Ar.Tell() + Size;
		if (Ar.IsError() || Size < 0 || OutHead.End > Ar.TotalSize() || !OutHead.Saved)
		{
			++NumDamaged;
			Reader.Directory.Report(Holder ? Holder->GetClass()->GetName() : FString(TEXT("A saved struct")), TEXT("has saved values that are damaged; some of them are not restored."));
			return false;
		}
		return true;
	}

	/** Next is where the last one was found: mostly they come in the order they were written in. */
	static const FESaveVariable* FindVariable(const UStruct* Struct, FLayout& Layout, const FHead& Head, int32& Next)
	{
		const TArray<FESaveVariable>& Variables = *Layout.Variables;
		if (Variables.IsValidIndex(Next) && Variables[Next].Number == Head.Number)
		{
			return &Variables[Next++];
		}
		const int32* Known = Layout.Places.Find(Head.Number);
		const int32 Place = Known ? *Known : Layout.Places.Add(Head.Number, FindPlace(Struct, Variables, Head.Saved->Name));
		if (Place == INDEX_NONE)
		{
			return nullptr;
		}
		Next = Place + 1;
		return &Variables[Place];
	}

	static int32 FindPlace(const UStruct* Struct, const TArray<FESaveVariable>& Variables, const FString& SavedName)
	{
		const auto FindByName = [&Variables](const FName Name)
		{
			return Variables.IndexOfByPredicate([Name](const FESaveVariable& Variable) { return Variable.Property->GetFName() == Name; });
		};
		const int32 Place = FindByName(FName(*FESaveLayouts::GetPlainName(SavedName)));
		if (Place != INDEX_NONE)
		{
			return Place;
		}
		const FName NewName = FESaveLayouts::FindNewName(Struct, SavedName);
		return NewName.IsNone() ? INDEX_NONE : FindByName(NewName);
	}

	/** Returns false when the variable cannot take a value of that type. */
	bool ReadVariable(const FESaveVariable& Variable, void* Container, const FESaveValueType& Saved, const bool bWhole)
	{
		const FProperty* Property = Variable.Property;
		if (Property->ArrayDim == 1)
		{
			if (!Fits(Property, Saved))
			{
				return false;
			}
			void* Value = Property->ContainerPtrToValuePtr<void>(Container);
			const FArrayProperty* Array = CastField<FArrayProperty>(Property);
			if (Array && Saved.Kind == FESaveValueType::EKind::List && IsSameNumber(Array->Inner, Saved.Inner[0]))
			{
				// A bulk numeric read can prove the whole field is valid before resizing the array.
				return ReadArray(Array, Value, Saved.Inner[0], bWhole, /*bWholeField*/ true);
			}
			if (Array || Property->IsA<FSetProperty>() || Property->IsA<FMapProperty>())
			{
				return ReadCollection(Property, Value, Saved, bWhole);
			}
			return ReadValue(Property, Value, Saved, bWhole);
		}
		if (Saved.Kind != FESaveValueType::EKind::List || !Fits(Property, Saved.Inner[0]))
		{
			return false;
		}
		const int32 Count = ReadCount(Saved.Inner[0].MinBytes());
		if (Count == INDEX_NONE)
		{
			return false;
		}
		for (int32 Index = 0; Index < FMath::Min(Count, static_cast<int32>(Property->ArrayDim)) && !Ar.IsError(); ++Index)
		{
			ReadValue(Property, Property->ContainerPtrToValuePtr<void>(Container, Index), Saved.Inner[0], bWhole);
		}
		return true;
	}

	/** Never clear a live collection until its last element has been decoded successfully. */
	bool ReadCollection(const FProperty* Property, void* Value, const FESaveValueType& Saved, const bool bWhole)
	{
		const int32 Before = NumDamaged;
		// Match the mutable descriptor accepted by older Unreal property helpers.
		FDefaultConstructedPropertyElement Staged(const_cast<FProperty*>(Property));
		const bool bRead = ReadValue(Property, Staged.GetObjAddress(), Saved, bWhole);
		if (!bRead || Ar.IsError() || NumDamaged != Before || !Problem.IsEmpty() || Ar.Tell() != Ar.TotalSize())
		{
			++NumDamaged;
			if (Problem.IsEmpty())
			{
				Problem = TEXT("has an incomplete or inconsistent collection and keeps its current value.");
			}
			return false;
		}
		// Transfer the validated allocation once, including non-trivial map and array values.
		if (const FArrayProperty* Array = CastField<FArrayProperty>(Property))
		{
			FScriptArrayHelper(Array, Value).MoveAssign(Staged.GetObjAddress());
		}
		else if (const FSetProperty* Set = CastField<FSetProperty>(Property))
		{
			FScriptSetHelper(Set, Value).MoveAssign(Staged.GetObjAddress());
		}
		else
		{
			FScriptMapHelper(CastFieldChecked<FMapProperty>(Property), Value).MoveAssign(Staged.GetObjAddress());
		}
		return true;
	}

	/** Whether a saved value of that type can go into the variable. */
	bool Fits(const FProperty* Property, const FESaveValueType& Saved) const
	{
		using EKind = FESaveValueType::EKind;
		if (Saved.Kind == EKind::Exported)
		{
			return true;
		}
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			return Fits(StructProperty->Struct, Saved);
		}
		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
		{
			return Saved.Kind == EKind::List && Fits(ArrayProperty->Inner, Saved.Inner[0]);
		}
		if (const FSetProperty* SetProperty = CastField<FSetProperty>(Property))
		{
			return Saved.Kind == EKind::List && Fits(SetProperty->ElementProp, Saved.Inner[0]);
		}
		if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
		{
			return Saved.Kind == EKind::Map && Fits(MapProperty->KeyProp, Saved.Inner[0]) && Fits(MapProperty->ValueProp, Saved.Inner[1]);
		}
		if (ESaveValues::IsReference(Property) || Property->IsA<FSoftObjectProperty>())
		{
			return Saved.Kind == EKind::Object || Saved.Kind == EKind::Path;
		}
		if (ESaveValues::IsPlain(Property))
		{
			return Saved.IsPlain();
		}
		return Saved.Kind == EKind::Other && Saved.Path == Property->GetClass()->GetName();
	}

	bool Fits(const UScriptStruct* Struct, const FESaveValueType& Saved) const
	{
		using EKind = FESaveValueType::EKind;
		if (ESaveValues::IsPathStruct(Struct))
		{
			return Saved.Kind == EKind::Object || Saved.Kind == EKind::Path;
		}
		if (ESaveValues::IsInstancedStruct(Struct))
		{
			return Saved.Kind == EKind::Instanced;
		}
		if ((Struct->StructFlags & STRUCT_SerializeNative) != 0)
		{
			return Saved.Kind == EKind::Native && (Saved.Path == Struct->GetPathName() || Reader.FindStruct(Saved.Path) == Struct);
		}
		// Of another struct only the variables with the same names are taken over.
		return Saved.Kind == EKind::Struct;
	}

	/** Reads a value that fits. Returns false when its bytes are not whole. */
	bool ReadValue(const FProperty* Property, void* Value, const FESaveValueType& Saved, const bool bWhole)
	{
		if (Ar.IsError() || Saved.MinBytes() > Ar.TotalSize() - Ar.Tell())
		{
			++NumDamaged;
			Problem = TEXT("has a truncated value and cannot be restored.");
			Ar.SetError();
			return false;
		}
		if (Saved.Kind == FESaveValueType::EKind::Exported)
		{
			FString Text;
			Ar << Text;
			if (Ar.IsError())
			{
				return false;
			}
			if (ESaveValues::IsPlain(Property) && !Property->IsA<FTextProperty>())
			{
				FPlain Plain;
				Plain.Kind = FPlain::EKind::Text;
				Plain.String = Text;
				SetPlain(Property, Value, Plain);
			}
			else if (!Property->ImportText_Direct(*Text, Value, Holder, PPF_None))
			{
				Problem = FString::Printf(TEXT("was saved as the text '%s', which cannot be read; that value is not restored."), *Text.Left(64));
			}
			return true;
		}
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			ReadStruct(StructProperty->Struct, Value, Saved, bWhole);
			return true;
		}
		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
		{
			return ReadArray(ArrayProperty, Value, Saved.Inner[0], bWhole);
		}
		if (const FSetProperty* SetProperty = CastField<FSetProperty>(Property))
		{
			return ReadSet(SetProperty, Value, Saved.Inner[0], bWhole);
		}
		if (const FMapProperty* MapProperty = CastField<FMapProperty>(Property))
		{
			return ReadMap(MapProperty, Value, Saved, bWhole);
		}
		if (const FSoftObjectProperty* SoftProperty = CastField<FSoftObjectProperty>(Property))
		{
			SoftProperty->SetPropertyValue(Value, FSoftObjectPtr(ReadPath(Saved)));
			return true;
		}
		if (ESaveValues::IsReference(Property))
		{
			ReadObjectInto(Property, Value, Saved);
			return true;
		}
		if (Saved.Kind == FESaveValueType::EKind::Other)
		{
			const FSized Sized(Ar, Memory);
			if (Ar.IsError())
			{
				return false;
			}
			FStructuredArchiveFromArchive Structured(Ar);
			Property->SerializeItem(Structured.GetSlot(), Value, nullptr);
			return true;
		}
		if (IsSameNumber(Property, Saved))
		{
			Ar.Serialize(Value, Saved.Size);
			return true;
		}
		const FPlain Plain = ReadPlain(Saved);
		if (Ar.IsError())
		{
			return false;
		}
		SetPlain(Property, Value, Plain);
		return true;
	}

	/** The number of elements of a list, or INDEX_NONE when the bytes cannot hold that many. */
	int32 ReadCount(const int32 MinBytes)
	{
		int32 Count = 0;
		Ar << Count;
		if (Ar.IsError() || Count < 0 || Count > (Ar.TotalSize() - Ar.Tell()) / MinBytes)
		{
			++NumDamaged;
			Problem = TEXT("has a damaged element count and cannot be restored.");
			return INDEX_NONE;
		}
		return Count;
	}

	bool ReadArray(const FArrayProperty* Property, void* Value, const FESaveValueType& Saved, const bool bWhole, const bool bWholeField = false)
	{
		const int32 Count = ReadCount(Saved.MinBytes());
		if (Count == INDEX_NONE)
		{
			return false;
		}
		if (bWholeField && static_cast<int64>(Count) * Saved.Size != Ar.TotalSize() - Ar.Tell())
		{
			++NumDamaged;
			Problem = TEXT("has a damaged element count and cannot be restored.");
			return false;
		}
		FScriptArrayHelper Helper(Property, Value);
		if (Count > 0 && IsSameNumber(Property->Inner, Saved))
		{
			// ReadCount already proved the complete byte range. Every element is overwritten.
			if (Helper.Num() != Count)
			{
				Helper.EmptyAndAddUninitializedValues(Count);
			}
			Ar.Serialize(Helper.GetRawPtr(0), static_cast<int64>(Count) * Saved.Size);
			return true;
		}
		Helper.EmptyAndAddValues(Count);
		for (int32 Index = 0; Index < Count && !Ar.IsError(); ++Index)
		{
			ReadValue(Property->Inner, Helper.GetRawPtr(Index), Saved, bWhole);
		}
		return true;
	}

	bool ReadSet(const FSetProperty* Property, void* Value, const FESaveValueType& Saved, const bool bWhole)
	{
		const int32 Count = ReadCount(Saved.MinBytes());
		if (Count == INDEX_NONE)
		{
			return false;
		}
		FScriptSetHelper Helper(Property, Value);
		Helper.EmptyElements(Count);
		const FNumericProperty* Number = CastField<FNumericProperty>(Property->ElementProp);
		if (Saved.IsNumber() && Number && !Number->GetIntPropertyEnum())
		{
			const bool bConverting = !IsSameNumber(Property->ElementProp, Saved);
			const int64 Start = Ar.Tell();
			FDefaultConstructedPropertyElement Element(Property->ElementProp);
			TSet<uint64> SourceNumbers;
			int32 Checked = 0;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				if (bConverting)
				{
					const FPlain Plain = ReadPlain(Saved);
					if (Ar.IsError())
					{
						return false;
					}
					SetNumber(Number, Element.GetObjAddress(), Plain);
					if (!Problem.IsEmpty())
					{
						return false;
					}
				}
				else
				{
					Ar.Serialize(Element.GetObjAddress(), Saved.Size);
					if (Ar.IsError())
					{
						return false;
					}
				}
				const int32 Before = Helper.Num();
				Helper.AddElement(Element.GetObjAddress());
				if (bConverting && Helper.Num() == Before)
				{
					// Lists can repeat a saved number. Only build the source set on a duplicate
					// in the destination, then catch up once per source element, at most.
					for (; Checked <= Index; ++Checked)
					{
						uint64 Bits = 0;
						FMemory::Memcpy(&Bits, Values.GetData() + Start + static_cast<int64>(Checked) * Saved.Size, Saved.Size);
						SourceNumbers.Add(Bits);
					}
					if (Helper.Num() < SourceNumbers.Num())
					{
						++NumDamaged;
						Problem = TEXT("has distinct set elements that collide after conversion and keeps its current value.");
						return false;
					}
				}
			}
			return true;
		}
		for (int32 Index = 0; Index < Count && !Ar.IsError(); ++Index)
		{
			const int32 MissingBefore = NumMissing;
			FDefaultConstructedPropertyElement Element(Property->ElementProp);
			ReadValue(Property->ElementProp, Element.GetObjAddress(), Saved, bWhole);
			if (!Ar.IsError() && NumMissing == MissingBefore)
			{
				Helper.AddElement(Element.GetObjAddress());
			}
		}
		return true;
	}

	bool ReadMap(const FMapProperty* Property, void* Value, const FESaveValueType& Saved, const bool bWhole)
	{
		const int32 Count = ReadCount(Saved.Inner[0].MinBytes() + Saved.Inner[1].MinBytes());
		if (Count == INDEX_NONE)
		{
			return false;
		}
		FScriptMapHelper Helper(Property, Value);
		Helper.EmptyValues(Count);
		const auto AddUniquePair = [this, &Helper](void* Key, void* Item)
		{
			const int32 PreviousCount = Helper.Num();
			Helper.AddPair(Key, Item);
			if (Helper.Num() == PreviousCount)
			{
				// Two distinct saved keys may clamp to the same integer in a narrower type.
				++NumDamaged;
				Problem = TEXT("has duplicate keys after conversion and keeps its current value.");
				return false;
			}
			return true;
		};
		if (IsSameNumber(Property->KeyProp, Saved.Inner[0]) && IsSameNumber(Property->ValueProp, Saved.Inner[1]))
		{
			// The count bounds the entire fixed-width payload. Reuse the numeric pair.
			FDefaultConstructedPropertyElement Key(Property->KeyProp);
			FDefaultConstructedPropertyElement Item(Property->ValueProp);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				Ar.Serialize(Key.GetObjAddress(), Saved.Inner[0].Size);
				Ar.Serialize(Item.GetObjAddress(), Saved.Inner[1].Size);
				if (Ar.IsError() || !AddUniquePair(Key.GetObjAddress(), Item.GetObjAddress()))
				{
					return false;
				}
			}
			return true;
		}
		for (int32 Index = 0; Index < Count && !Ar.IsError(); ++Index)
		{
			FDefaultConstructedPropertyElement Key(Property->KeyProp);
			FDefaultConstructedPropertyElement Item(Property->ValueProp);
			const int32 MissingBefore = NumMissing;
			ReadValue(Property->KeyProp, Key.GetObjAddress(), Saved.Inner[0], bWhole);
			const bool bHasKey = NumMissing == MissingBefore;
			ReadValue(Property->ValueProp, Item.GetObjAddress(), Saved.Inner[1], bWhole);
			// What was kept about an actor that is gone went with it.
			if (!Ar.IsError() && bHasKey && !AddUniquePair(Key.GetObjAddress(), Item.GetObjAddress()))
			{
				return false;
			}
		}
		return true;
	}

	static bool IsSameNumber(const FProperty* Property, const FESaveValueType& Saved)
	{
		if (!Saved.IsNumber())
		{
			return false;
		}
		const FESaveValueType Today = ESaveValues::GetNumberType(Property);
		return Saved.Kind == Today.Kind && Saved.Size == Today.Size;
	}

	void ReadStruct(UScriptStruct* Struct, void* Value, const FESaveValueType& Saved, const bool bWhole)
	{
		if (Depth >= 64)
		{
			Ar.SetError();
			return;
		}
		const TGuardValue<int32> ReadingStruct(Depth, Depth + 1);
		if (ESaveValues::IsPathStruct(Struct))
		{
			*static_cast<FSoftObjectPath*>(Value) = ReadPath(Saved);
		}
		else if (ESaveValues::IsInstancedStruct(Struct))
		{
			ReadInstanced(*static_cast<FInstancedStruct*>(Value), bWhole);
		}
		else if (Saved.Kind == FESaveValueType::EKind::Native)
		{
			const FSized Sized(Ar, Memory);
			if (!Ar.IsError())
			{
				Struct->SerializeItem(Ar, Value, nullptr);
			}
		}
		else
		{
			ReadVariables(Struct, Value, bWhole || Reader.Layouts.IsTakenWhole(Struct));
			if (!Ar.IsError() && (Struct->StructFlags & STRUCT_PostSerializeNative) != 0)
			{
				// Lets it repair itself; a gameplay tag that was renamed finds its new name here.
				Struct->GetCppStructOps()->PostSerialize(Ar, Value);
			}
		}
	}

	void ReadInstanced(FInstancedStruct& Value, const bool bWhole)
	{
		uint64 Number = 0;
		Ar << Number;
		if (Number == 0)
		{
			Value.Reset();
			return;
		}
		const FSized Sized(Ar, Memory);
		const FSavedVariable* SavedStruct = Reader.FindSaved(Number);
		if (Ar.IsError() || !SavedStruct)
		{
			++NumDamaged;
			Problem = TEXT("held an unknown struct type.");
			Value.Reset();
			return;
		}
		const FESaveValueType& Saved = SavedStruct->Type;
		UScriptStruct* Struct = Reader.FindStruct(Saved.Path);
		if (!Struct || !Fits(Struct, Saved))
		{
			Problem = FString::Printf(TEXT("held a %s, which is gone or different today; it is empty now."), *Saved.Path);
			Value.Reset();
			return;
		}
		Value.InitializeAs(Struct);
		ReadStruct(Struct, Value.GetMutableMemory(), Saved, bWhole);
	}

	FSoftObjectPath ReadPath(const FESaveValueType& Saved)
	{
		if (Saved.Kind == FESaveValueType::EKind::Object)
		{
			bool bKept = false;
			return FSoftObjectPath(ReadReference(bKept));
		}
		FString Path;
		Ar << Path;
		return ESaveReaderPrivate::FollowRedirects(Path);
	}

	void ReadObjectInto(const FProperty* Property, void* Value, const FESaveValueType& Saved)
	{
		UObject* Object = nullptr;
		if (Saved.Kind == FESaveValueType::EKind::Path)
		{
			FString Path;
			Ar << Path;
			Object = ESaveReaderPrivate::LoadPath(Path);
		}
		else
		{
			bool bKept = false;
			Object = ReadReference(bKept);
			if (bKept)
			{
				return;
			}
		}

		if (Ar.IsError())
		{
			return;
		}

		if (const FInterfaceProperty* InterfaceProperty = CastField<FInterfaceProperty>(Property))
		{
			FScriptInterface Interface;
			if (Object && Object->GetClass()->ImplementsInterface(InterfaceProperty->InterfaceClass))
			{
				Interface.SetObject(Object);
				Interface.SetInterface(Object->GetInterfaceAddress(InterfaceProperty->InterfaceClass));
			}
			InterfaceProperty->SetPropertyValue(Value, Interface);
			return;
		}

		const FObjectPropertyBase* ObjectProperty = CastFieldChecked<FObjectPropertyBase>(Property);
		bool bFits = !Object || Object->IsA(ObjectProperty->PropertyClass);
		if (const FClassProperty* ClassProperty = CastField<FClassProperty>(Property))
		{
			const UClass* Class = Cast<UClass>(Object);
			bFits = !Object || (Class && (!ClassProperty->MetaClass || Class->IsChildOf(ClassProperty->MetaClass)));
		}
		if (!bFits)
		{
			Problem = FString::Printf(TEXT("pointed to a %s, which does not fit it today; it is empty now."), *Object->GetClass()->GetName());
			Object = nullptr;
		}
		ObjectProperty->SetObjectPropertyValue(Value, Object);
	}

	/** bOutKept: the variable has to be left as it is. */
	UObject* ReadReference(bool& bOutKept)
	{
		UObject* Self = Subject ? Subject->Object.Get() : nullptr;
		UObject* Object = nullptr;
		uint8 Kind = 0;
		Ar << Kind;
		switch (static_cast<EESaveReferenceKind>(Kind))
		{
		case EESaveReferenceKind::None:
			return nullptr;

		case EESaveReferenceKind::Kept:
			bOutKept = true;
			return nullptr;

		case EESaveReferenceKind::Saved:
		{
			FName Id;
			Ar << Id;
			Object = Id.IsNone() ? Self : Reader.Directory.Find(Id);
			break;
		}

		case EESaveReferenceKind::Component:
		{
			FName Id;
			FName Name;
			Ar << Id << Name;
			Object = ESaveReaderPrivate::FindComponent(Id.IsNone() ? Self : Reader.Directory.Find(Id), Name);
			break;
		}

		case EESaveReferenceKind::Inner:
		{
			int32 Index = INDEX_NONE;
			Ar << Index;
			const FInner* Inner = Subject && Subject->Inner.IsValidIndex(Index) ? &Subject->Inner[Index] : nullptr;
			NumMissing += Inner && Inner->bWaits ? 1 : 0;
			return Inner ? Inner->Object.Get() : nullptr;
		}

		case EESaveReferenceKind::Path:
		{
			FString Path;
			Ar << Path;
			return ESaveReaderPrivate::LoadPath(Path);
		}

		default:
			Ar.SetError();
			return nullptr;
		}

		NumMissing += Object ? 0 : 1;
		return Object;
	}

	FPlain ReadPlain(const FESaveValueType& Saved)
	{
		using EKind = FESaveValueType::EKind;
		using namespace ESaveReaderPrivate;
		FPlain Plain;
		switch (Saved.Kind)
		{
		case EKind::Bool:
			Plain.Whole = ReadNumber<uint8>(Ar);
			break;
		case EKind::Signed:
			Plain.Whole = Saved.Size == 1 ? ReadNumber<int8>(Ar) : Saved.Size == 2 ? ReadNumber<int16>(Ar) : Saved.Size == 4 ? ReadNumber<int32>(Ar) : ReadNumber<int64>(Ar);
			break;
		case EKind::Unsigned:
			Plain.Kind = FPlain::EKind::Unsigned;
			Plain.Unsigned = Saved.Size == 1 ? ReadNumber<uint8>(Ar) : Saved.Size == 2 ? ReadNumber<uint16>(Ar) : Saved.Size == 4 ? ReadNumber<uint32>(Ar) : ReadNumber<uint64>(Ar);
			break;
		case EKind::Real:
			Plain.Kind = FPlain::EKind::Real;
			Plain.Real = Saved.Size == 4 ? static_cast<double>(ReadNumber<float>(Ar)) : ReadNumber<double>(Ar);
			break;
		case EKind::Text:
		{
			FText Text;
			Ar << Text;
			Plain.Kind = FPlain::EKind::Text;
			Plain.String = Text.ToString();
			Plain.Text = Text;
			break;
		}
		case EKind::Name:
		{
			FName Name;
			Ar << Name;
			Plain.Kind = FPlain::EKind::Text;
			Plain.String = Name.IsNone() ? FString() : Name.ToString();
			break;
		}
		default:
			Plain.Kind = FPlain::EKind::Text;
			Ar << Plain.String;
			break;
		}
		return Plain;
	}

	void SetPlain(const FProperty* Property, void* Value, const FPlain& Plain)
	{
		if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
		{
			SetEnum(EnumProperty->GetEnum(), EnumProperty->GetUnderlyingProperty(), Value, Plain);
		}
		else if (const FNumericProperty* NumericProperty = CastField<FNumericProperty>(Property))
		{
			if (const UEnum* Enum = NumericProperty->GetIntPropertyEnum())
			{
				SetEnum(Enum, NumericProperty, Value, Plain);
			}
			else
			{
				SetNumber(NumericProperty, Value, Plain);
			}
		}
		else if (const FBoolProperty* BoolProperty = CastField<FBoolProperty>(Property))
		{
			FPlain Parsed;
			const bool bValue = Plain.Kind != FPlain::EKind::Text ? Plain.GetReal() != 0.0
				: (Parsed.ParseNumber(Plain.String) ? Parsed.GetReal() != 0.0 : Plain.String.ToBool());
			BoolProperty->SetPropertyValue(Value, bValue);
		}
		else if (const FStrProperty* StringProperty = CastField<FStrProperty>(Property))
		{
			StringProperty->SetPropertyValue(Value, Plain.GetString());
		}
		else if (const FNameProperty* NameProperty = CastField<FNameProperty>(Property))
		{
			const FString Name = Plain.GetString();
			if (Name.Len() >= NAME_SIZE)
			{
				ReportValue(Plain);
				return;
			}
			NameProperty->SetPropertyValue(Value, FName(*Name));
		}
		else if (const FTextProperty* TextProperty = CastField<FTextProperty>(Property))
		{
			TextProperty->SetPropertyValue(Value, Plain.Text.IsSet() ? Plain.Text.GetValue() : FText::FromString(Plain.GetString()));
		}
	}

	void SetNumber(const FNumericProperty* Property, void* Value, const FPlain& Plain)
	{
		FPlain Parsed;
		const bool bText = Plain.Kind == FPlain::EKind::Text;
		if ((bText && !Parsed.ParseNumber(Plain.String)) || (Plain.Kind == FPlain::EKind::Real && !FMath::IsFinite(Plain.Real)))
		{
			ReportValue(Plain);
			return;
		}
		const FPlain& Source = bText ? Parsed : Plain;
		if (Property->IsFloatingPoint())
		{
			Property->SetFloatingPointPropertyValue(Value, Source.GetReal());
			return;
		}
		// A number the variable has no room for becomes the closest one it can hold.
		const int32 Bits = static_cast<int32>(Property->GetElementSize()) * 8;
		const bool bSigned = ESaveValues::IsSigned(Property);
		if (bSigned)
		{
			const int64 Highest = Bits == 64 ? MAX_int64 : (static_cast<int64>(1) << (Bits - 1)) - 1;
			Property->SetIntPropertyValue(Value, FMath::Clamp(Source.GetWhole(), -Highest - 1, Highest));
		}
		else
		{
			const uint64 Highest = Bits == 64 ? MAX_uint64 : (static_cast<uint64>(1) << Bits) - 1;
			Property->SetIntPropertyValue(Value, FMath::Min(Source.GetUnsigned(), Highest));
		}
	}

	void SetEnum(const UEnum* Enum, const FNumericProperty* Number, void* Value, const FPlain& Plain)
	{
		if (Plain.Kind != FPlain::EKind::Text)
		{
			SetNumber(Number, Value, Plain);
			return;
		}
		if (Plain.String.StartsWith(TEXT("#")))
		{
			int64 Found = 0;
			LexFromString(Found, *Plain.String.Mid(1));
			Number->SetIntPropertyValue(Value, Found);
			return;
		}
		// Follows an entry that was renamed in the game's core redirects.
		const int32 Index = Enum ? Enum->GetIndexByNameString(Plain.String) : INDEX_NONE;
		if (Index == INDEX_NONE)
		{
			ReportValue(Plain);
			return;
		}
		Number->SetIntPropertyValue(Value, Enum->GetValueByIndex(Index));
	}

	void ReportValue(const FPlain& Plain)
	{
		Problem = FString::Printf(TEXT("was saved with the value '%s', which it cannot have today; that value is not restored."), *Plain.GetString());
	}

	FESaveReader& Reader;
	const FSubject* Subject;
	const TArray<uint8>& Values;
	UObject* Holder;
	/** References to something that is not there. */
	int32 NumMissing = 0;
	int32 Depth = 0;
	int32 NumDamaged = 0;
	/** What was wrong with the variable that is being read. */
	FString Problem;
	FESaveBoundedReader Memory;
	FESaveValueArchive Archive;
	/** The archive as what it is based on: only there are all of Unreal's operators in sight. */
	FArchive& Ar;
};

FESaveReader::FESaveReader(IESaveDirectory& InDirectory, const UESaveGameData& InData)
	: Directory(InDirectory)
	, Data(const_cast<UESaveGameData*>(&InData))
	, CurrentBuild(InData.Builds.Find(FESaveBuild::GetCurrent()))
	, Layouts(nullptr)
{
}

FESaveReader::~FESaveReader() = default;

const FESaveBuild* FESaveReader::FindBuild(const int32 Build) const
{
	return Data->Builds.IsValidIndex(Build) && Build != CurrentBuild ? &Data->Builds[Build] : nullptr;
}

const FESaveReader::FSavedVariable* FESaveReader::FindSaved(const uint64 Number)
{
	if (const TUniquePtr<FSavedVariable>* Known = SavedVariables.Find(Number))
	{
		return Known->Get();
	}
	const FESaveNames::FVariable* Variable = Data->Names.Find(Number);
	if (!Variable)
	{
		return nullptr;
	}
	TUniquePtr<FSavedVariable> Saved = MakeUnique<FSavedVariable>();
	Saved->Name = Variable->Name;
	Saved->TypeText = Variable->Type;
	Saved->Type = FESaveValueType::Parse(Variable->Type);
	return SavedVariables.Add(Number, MoveTemp(Saved)).Get();
}

FESaveReader::FLayout& FESaveReader::GetLayout(const UStruct* Struct, const bool bWhole)
{
	TUniquePtr<FLayout>& Layout = (bWhole ? WholeLayouts : MarkedLayouts).FindOrAdd(Struct);
	if (!Layout)
	{
		Layout = MakeUnique<FLayout>();
		Layout->Variables = &Layouts.Get(Struct, bWhole);
	}
	return *Layout;
}

int32 FESaveReader::Add(UObject& Object, const FESaveRecord& Record, const bool bWhole)
{
	TUniquePtr<FSubject> Subject = MakeUnique<FSubject>();
	Subject->Object = &Object;
	Subject->Record = Record;
	Subject->bWhole = bWhole;
	return Subjects.Add(MoveTemp(Subject));
}

void FESaveReader::ReadValues()
{
	// Looking up what a variable points to may bring in more: a save object is made when it is needed first.
	int32 Next = 0;
	while (Next < Subjects.Num())
	{
		TArray<FSubject*> Added;
		for (; Next < Subjects.Num(); ++Next)
		{
			if (!Subjects[Next]->bRead)
			{
				Added.Add(Subjects[Next].Get());
			}
		}
		// An object that lives in another saved one comes from that one's record if it is there, so those go first.
		for (FSubject* Subject : Added)
		{
			MakeInnerObjects(*Subject, /*bOthers*/ false, /*bLast*/ false);
		}
		for (FSubject* Subject : Added)
		{
			MakeInnerObjects(*Subject, /*bOthers*/ true, /*bLast*/ false);
		}
		for (FSubject* Subject : Added)
		{
			ReadSubject(*Subject);
		}
	}
}

void FESaveReader::ReadSubject(FSubject& Subject)
{
	Subject.bRead = true;
	UObject* Object = Subject.Object.Get();
	if (!Object)
	{
		return;
	}
	ReadObject(Subject, Subject.Record.Values, *Object);
	for (const FESaveComponentRecord& ComponentRecord : Subject.Record.Components)
	{
		if (UActorComponent* Component = ESaveReaderPrivate::FindComponent(Object, ComponentRecord.Name))
		{
			ReadObject(Subject, ComponentRecord.Values, *Component);
		}
	}
	for (int32 Index = 0; Index < Subject.Inner.Num(); ++Index)
	{
		UObject* Inner = Subject.Inner[Index].Object.Get();
		if (Inner && Subject.Inner[Index].bReads)
		{
			ReadObject(Subject, Subject.Record.Inner[Index].Values, *Inner);
		}
	}
}

void FESaveReader::ReadObject(const FSubject& Subject, const TArray<uint8>& Values, UObject& Holder)
{
	if (!Values.IsEmpty())
	{
		FValues(*this, &Subject, Values, &Holder, Subject.Record.Build).ReadVariables(Holder.GetClass(), &Holder, Subject.bWhole, &Holder);
	}
}

bool FESaveReader::ReadStruct(const TArray<uint8>& Values, const int32 Build, const UScriptStruct* Struct, void* Value)
{
	if (Values.IsEmpty())
	{
		return true;
	}
	FValues Reading(*this, nullptr, Values, nullptr, Build);
	Reading.ReadVariables(Struct, Value, /*bWhole*/ true);
	return Reading.IsComplete();
}

void FESaveReader::ReadWaiting(FSubject& Subject)
{
	TArray<int32> Waiting;
	for (int32 Index = 0; Index < Subject.Inner.Num(); ++Index)
	{
		if (Subject.Inner[Index].bWaits)
		{
			Waiting.Add(Index);
		}
	}
	if (Waiting.Num() == 0)
	{
		return;
	}
	MakeInnerObjects(Subject, /*bOthers*/ true, /*bLast*/ true);
	for (const int32 Index : Waiting)
	{
		UObject* Inner = Subject.Inner[Index].Object.Get();
		if (Inner && Subject.Inner[Index].bReads)
		{
			ReadObject(Subject, Subject.Record.Inner[Index].Values, *Inner);
		}
	}
}

void FESaveReader::ReadMissing()
{
	int32 Known = INDEX_NONE;
	while (Known != Subjects.Num())  // as in ReadValues, this may bring in more
	{
		Known = Subjects.Num();
		for (int32 Index = 0; Index < Known; ++Index)
		{
			ReadWaiting(*Subjects[Index]);
		}
		const TArray<FMissing> Again = MoveTemp(Missing);
		Missing.Reset();
		for (const FMissing& Entry : Again)
		{
			if (UObject* Holder = Entry.Holder.Get())
			{
				FValues(*this, Entry.Subject, *Entry.Values, Holder, Entry.Subject->Record.Build).ReadVariableAt(Entry.Start, Entry.Subject->bWhole);
			}
		}
		ReadValues();
	}
}

TArray<UObject*> FESaveReader::GetInnerObjects(const int32 Subject) const
{
	TArray<UObject*> Objects;
	for (const FInner& Inner : Subjects[Subject]->Inner)
	{
		if (Inner.bReads && Inner.Object.IsValid())
		{
			Objects.Add(Inner.Object.Get());
		}
	}
	return Objects;
}

void FESaveReader::MakeInnerObjects(FSubject& Subject, const bool bOthers, const bool bLast)
{
	const TArray<FESaveInnerObject>& Saved = Subject.Record.Inner;
	Subject.Inner.SetNum(Saved.Num());
	UObject* Object = Subject.Object.Get();
	if (!Object)
	{
		return;
	}

	// Those that others live in come first.
	TArray<int32> Order;
	for (int32 Index = 0; Index < Saved.Num(); ++Index)
	{
		if (Saved[Index].Owner.IsNone() != bOthers && (!bLast || Subject.Inner[Index].bWaits))
		{
			Order.Add(Index);
		}
	}
	Order.StableSort([&Saved](const int32 A, const int32 B) { return ESaveReaderPrivate::CountDots(Saved[A].Path) < ESaveReaderPrivate::CountDots(Saved[B].Path); });

	for (const int32 Index : Order)
	{
		const FName HomeId = bOthers ? Saved[Index].Owner : Subject.Record.Id;
		UObject* Home = bOthers ? Directory.Find(HomeId) : Object;
		if (Home || bLast)
		{
			Subject.Inner[Index] = FindOrMake(*Object, Home, HomeId, Saved[Index]);
		}
		else
		{
			Subject.Inner[Index].bWaits = true;
		}
	}
}

UObject* FESaveReader::FindInside(UObject& Home, const FName HomeId, const FString& Path) const
{
	if (Path.IsEmpty())
	{
		return &Home;
	}
	if (const TWeakObjectPtr<UObject>* Known = KnownInner.Find(HomeId.ToString() + TEXT(":") + Path))
	{
		return Known->Get();
	}
	FString Outer;
	FString Name;
	if (!Path.Split(TEXT("."), &Outer, &Name, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
	{
		Name = Path;
	}
	if (Name.IsEmpty() || Name.Len() >= NAME_SIZE)
	{
		return nullptr;
	}
	UObject* OuterObject = FindInside(Home, HomeId, Outer);
	UObject* Object = OuterObject ? FindObjectFast<UObject>(OuterObject, FName(*Name)) : nullptr;
	return IsValid(Object) ? Object : nullptr;
}

FESaveReader::FInner FESaveReader::FindOrMake(UObject& Subject, UObject* Home, const FName HomeId, const FESaveInnerObject& Saved)
{
	const bool bOwn = Home == &Subject;
	FInner Inner;
	if (Saved.Class.IsNull() || Saved.Path.IsEmpty() || ESaveReaderPrivate::CountDots(Saved.Path) >= 64)
	{
		return Inner;
	}
	const FString Key = HomeId.ToString() + TEXT(":") + Saved.Path;
	if (const TWeakObjectPtr<UObject>* Known = KnownInner.Find(Key))
	{
		// Another record needed it first. The one of the object it lives in has the last word about its values.
		Inner.Object = *Known;
		Inner.bReads = bOwn;
		return Inner;
	}

	FSoftClassPath ClassPath = Saved.Class;
	ClassPath.FixupCoreRedirects();
	UClass* Class = ClassPath.TryLoadClass<UObject>();
	if (!Class || Class->HasAnyClassFlags(CLASS_Abstract) || Class->IsChildOf(AActor::StaticClass()))
	{
		Directory.Report(Saved.Class.ToString(), TEXT("is the class of a saved object, and is gone or abstract today; what pointed to the object is empty now."));
		return Inner;
	}

	// Where it lived, or as close to that as there is something today.
	FString OuterPath;
	FString Name;
	if (!Saved.Path.Split(TEXT("."), &OuterPath, &Name, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
	{
		Name = Saved.Path;
	}
	if (Name.IsEmpty() || Name.Len() >= NAME_SIZE)
	{
		return Inner;
	}
	UObject* Outer = Home ? FindInside(*Home, HomeId, OuterPath) : nullptr;
	Outer = Outer ? Outer : Home ? Home : &Subject;

	UObject* Object = FindObjectFast<UObject>(Outer, FName(*Name));
	const bool bFree = Object == nullptr;
	if (!IsValid(Object) || Object->GetClass() != Class || Taken.Contains(Object))
	{
		const UClass* Within = Class->ClassWithin;
		if (Within && !Outer->IsA(Within))
		{
			Directory.Report(Class->GetName(), FString::Printf(TEXT("can only live in a %s; a saved object of this class could not be made again."), *Within->GetName()));
			return Inner;
		}
		Object = NewObject<UObject>(Outer, Class, bFree ? FName(*Name) : MakeUniqueObjectName(Outer, Class, FName(*Name)));
		Inner.bReads = true;
	}
	// An existing object may live in one actor and only be referenced by another. On an
	// in-place load that reference holds the only saved copy, just as on a fresh load.
	if (!Inner.bReads && !bOwn)
	{
		const FESaveRecord* OwnerRecord = Data->Records.Find(HomeId);
		Inner.bReads = !OwnerRecord || !OwnerRecord->Inner.ContainsByPredicate([&Saved](const FESaveInnerObject& Candidate)
		{
			return Candidate.Owner.IsNone() && Candidate.Path == Saved.Path;
		});
	}
	Inner.bReads |= bOwn;
	Inner.Object = Object;
	Taken.Add(Object);
	KnownInner.Add(Key, Object);
	return Inner;
}

UScriptStruct* FESaveReader::FindStruct(const FString& Path)
{
	if (UScriptStruct* const* Known = Structs.Find(Path))
	{
		return *Known;
	}
	return Structs.Add(Path, Cast<UScriptStruct>(ESaveReaderPrivate::LoadPath(Path)));
}
