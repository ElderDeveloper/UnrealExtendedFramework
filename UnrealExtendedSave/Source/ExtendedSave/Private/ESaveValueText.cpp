// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESaveValueText.h"

#include "ESaveGameData.h"
#include "UObject/Class.h"
#include "UObject/PropertyPortFlags.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/StructOnScope.h"

namespace ESaveValueTextPrivate
{
	FString Quote(const FString& Text, const bool bQuote)
	{
		return bQuote ? TEXT("\"") + Text.ReplaceCharWithEscapedChar() + TEXT("\"") : Text;
	}

	template <typename T>
	T Read(FArchive& Ar)
	{
		T Number = 0;
		Ar.Serialize(&Number, sizeof(T));
		return Number;
	}
}

FESaveValueText::FESaveValueText(const TArray<uint8>& Values, const FESaveNames& InNames, const FESaveBuild* Build)
	: Names(InNames)
	, Memory(Values)
	, Archive(FESaveBuild::Prepare(Memory, Build), [this](UObject*& Object)
	{
		ReadReference();
		Object = nullptr;
	})
	, Ar(Archive)
{
}

int64 FESaveValueText::BeginField(const int32 ValueStart)
{
	constexpr int32 PrefixSize = sizeof(int32);
	if (ValueStart < PrefixSize || ValueStart > Ar.TotalSize())
	{
		Ar.SetError();
		return Ar.Tell();
	}
	Ar.Seek(ValueStart - PrefixSize);
	return ReadEnd();
}

FString FESaveValueText::GetText(const int32 ValueStart, const FString& Type, const bool bQuote)
{
	const int64 End = BeginField(ValueStart);
	const FESaveValueLimit Limit(Memory, End);
	const FString Result = ReadValue(FESaveValueType::Parse(Type), bQuote);
	if (Ar.Tell() != End)
	{
		Ar.SetError();
	}
	return Result;
}

TArray<FString> FESaveValueText::GetParts(const int32 ValueStart, const FString& Type)
{
	const FESaveValueLimit Limit(Memory, BeginField(ValueStart));
	return ReadParts(FESaveValueType::Parse(Type));
}

int64 FESaveValueText::ReadEnd()
{
	int32 Size = 0;
	Ar << Size;
	const int64 Start = Ar.Tell();
	if (Ar.IsError() || Size < 0 || Size > Ar.TotalSize() - Start)
	{
		Ar.SetError();
		return Start;
	}
	return Start + Size;
}

FString FESaveValueText::ReadValue(const FESaveValueType& Type, const bool bQuote)
{
	using EKind = FESaveValueType::EKind;
	using namespace ESaveValueTextPrivate;
	if (Ar.IsError() || Depth >= 64 || Type.MinBytes() > Ar.TotalSize() - Ar.Tell())
	{
		Ar.SetError();
		return TEXT("<damaged>");
	}
	const TGuardValue<int32> ReadingValue(Depth, Depth + 1);
	switch (Type.Kind)
	{
	case EKind::Bool:
		return Read<uint8>(Ar) != 0 ? TEXT("True") : TEXT("False");

	case EKind::Signed:
	{
		const int64 Number = Type.Size == 1 ? Read<int8>(Ar) : Type.Size == 2 ? Read<int16>(Ar) : Type.Size == 4 ? Read<int32>(Ar) : Read<int64>(Ar);
		return LexToString(Number);
	}

	case EKind::Unsigned:
	{
		const uint64 Number = Type.Size == 1 ? Read<uint8>(Ar) : Type.Size == 2 ? Read<uint16>(Ar) : Type.Size == 4 ? Read<uint32>(Ar) : Read<uint64>(Ar);
		return LexToString(Number);
	}

	case EKind::Real:
		// So many digits bring back exactly the same number.
		return Type.Size == 4 ? FString::Printf(TEXT("%.9g"), static_cast<double>(Read<float>(Ar))) : FString::Printf(TEXT("%.17g"), Read<double>(Ar));

	case EKind::Name:
	{
		FName Name;
		Ar << Name;
		return Quote(Name.ToString(), bQuote);
	}

	case EKind::Text:
	{
		FText Text;
		Ar << Text;
		return Quote(Text.ToString(), bQuote);
	}

	case EKind::String:
	case EKind::Path:
	{
		FString Text;
		Ar << Text;
		return Quote(Text, bQuote);
	}

	case EKind::Enum:
	case EKind::Exported:
	{
		FString Text;
		Ar << Text;
		return Text;
	}

	case EKind::Object:
		return ReadReference();

	case EKind::Native:
		return ReadNative(Type);

	case EKind::Instanced:
	{
		uint64 Number = 0;
		Ar << Number;
		if (Number == 0)
		{
			return TEXT("None");
		}
		const int64 End = ReadEnd();
		const FESaveValueLimit Limit(Memory, End);
		const FESaveNames::FVariable* Struct = Names.Find(Number);
		if (!Struct)
		{
			Ar.SetError();
			return TEXT("<unknown>");
		}
		const FESaveValueType Held = FESaveValueType::Parse(Struct->Type);
		const FString Text = Held.Path + ReadValue(Held, bQuote);
		Ar.Seek(End);
		return Text;
	}

	case EKind::Struct:
	case EKind::List:
	case EKind::Map:
		return TEXT("(") + FString::Join(ReadParts(Type), TEXT(",")) + TEXT(")");

	case EKind::Other:
	{
		const int64 End = ReadEnd();
		const FString Text = FString::Printf(TEXT("<%lld bytes>"), static_cast<int64>(End - Ar.Tell()));
		Ar.Seek(End);
		return Text;
	}

	default:
		Ar.SetError();
		return TEXT("<unknown>");
	}
}

TArray<FString> FESaveValueText::ReadParts(const FESaveValueType& Type)
{
	using EKind = FESaveValueType::EKind;
	TArray<FString> Parts;
	if (Type.Kind == EKind::Struct)
	{
		while (!Ar.IsError())
		{
			uint64 Number = 0;
			Ar << Number;
			const FESaveNames::FVariable* Variable = Names.Find(Number);
			if (!Variable)
			{
				if (Number != 0)
				{
					Ar.SetError();
				}
				break;
			}
			const int64 End = ReadEnd();
			const FESaveValueLimit Limit(Memory, End);
			Parts.Add(FESaveLayouts::GetPlainName(Variable->Name) + TEXT("=") + ReadValue(FESaveValueType::Parse(Variable->Type), true));
			Ar.Seek(End);
		}
	}
	else if (Type.Kind == EKind::List || Type.Kind == EKind::Map)
	{
		int32 Count = 0;
		Ar << Count;
		const int32 MinBytes = Type.Inner[0].MinBytes() + (Type.Kind == EKind::Map ? Type.Inner[1].MinBytes() : 0);
		if (Ar.IsError() || Count < 0 || Count > (Ar.TotalSize() - Ar.Tell()) / MinBytes)
		{
			Ar.SetError();
			return Parts;
		}
		for (int32 Index = 0; Index < Count && !Ar.IsError(); ++Index)
		{
			if (Type.Kind == EKind::List)
			{
				Parts.Add(ReadValue(Type.Inner[0], true));
				continue;
			}
			const FString Key = ReadValue(Type.Inner[0], true);
			Parts.Add(FString::Printf(TEXT("(%s, %s)"), *Key, *ReadValue(Type.Inner[1], true)));
		}
	}
	return Parts;
}

FString FESaveValueText::ReadNative(const FESaveValueType& Type)
{
	const int64 End = ReadEnd();
	const FESaveValueLimit Limit(Memory, End);
	if (Ar.IsError())
	{
		return TEXT("<damaged>");
	}
	FString Text = FString::Printf(TEXT("<%lld bytes>"), static_cast<int64>(End - Ar.Tell()));

	FSoftObjectPath Path(Type.Path);
	Path.FixupCoreRedirects();
	if (UScriptStruct* Struct = Cast<UScriptStruct>(Path.TryLoad()))
	{
		const FStructOnScope Value(Struct);
		Struct->SerializeItem(Ar, const_cast<uint8*>(Value.GetStructMemory()), nullptr);
		if (Ar.IsError())
		{
			return TEXT("<damaged>");
		}
		Text.Reset();
		Struct->ExportText(Text, Value.GetStructMemory(), nullptr, nullptr, PPF_None, nullptr);
	}
	Ar.Seek(End);
	return Text;
}

FString FESaveValueText::ReadReference()
{
	uint8 Kind = 0;
	Ar << Kind;
	switch (static_cast<EESaveReferenceKind>(Kind))
	{
	case EESaveReferenceKind::Saved:
	{
		FName Id;
		Ar << Id;
		return Id.IsNone() ? FString(TEXT("Self")) : FString::Printf(TEXT("Saved'%s'"), *Id.ToString());
	}

	case EESaveReferenceKind::Component:
	{
		FName Id;
		FName Name;
		Ar << Id << Name;
		return Id.IsNone() ? FString::Printf(TEXT("Component'%s'"), *Name.ToString()) : FString::Printf(TEXT("Component'%s' of '%s'"), *Name.ToString(), *Id.ToString());
	}

	case EESaveReferenceKind::Inner:
	{
		int32 Index = INDEX_NONE;
		Ar << Index;
		return FString::Printf(TEXT("Object %d"), Index);
	}

	case EESaveReferenceKind::Path:
	{
		FString Path;
		Ar << Path;
		return Path;
	}

	case EESaveReferenceKind::Kept:
		return TEXT("(not saved)");

	case EESaveReferenceKind::None:
		return TEXT("None");

	default:
		Ar.SetError();
		return TEXT("<damaged>");
	}
}
