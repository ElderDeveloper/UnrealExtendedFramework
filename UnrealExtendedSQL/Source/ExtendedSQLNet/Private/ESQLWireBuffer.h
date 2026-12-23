// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

namespace ESQL::Wire
{
	constexpr int32 MaxBody = 4 * 1024 * 1024, MaxValue = 1024 * 1024;

	// The v2 body uses native uint8/int32/double fields, as in a non-persistent
	// memory archive. Keep the cursor in the worker's batch and use memcpy for
	// unaligned scalars. No view into either buffer escapes the current field.
	struct FBodyWriter
	{
		static constexpr bool bReading = false;
		TArray<uint8>& Bytes;
		int32 Offset = 0;

		uint8* Space(int32 Size)
		{
			const int32 End = Offset + Size;
			if (End > Bytes.Num()) Bytes.SetNumUninitialized(FMath::Max(End, Bytes.Max()));
			return Bytes.GetData() + Offset;
		}

		bool Write(const void* Data, int32 Size)
		{
			if (Size < 0 || Size > MaxBody - Offset) return false;
			if (Size) FMemory::Memcpy(Space(Size), Data, Size);
			Offset += Size;
			return true;
		}

		template<class T>
		bool Scalar(const T& Value) { return Write(&Value, sizeof(T)); }
	};

	struct FBodyReader
	{
		static constexpr bool bReading = true;
		const uint8* Next;
		int32 Remaining;

		const uint8* Take(int32 Size)
		{
			if (Size < 0 || Size > Remaining) return nullptr;
			const uint8* Data = Next;
			Next += Size;
			Remaining -= Size;
			return Data;
		}

		template<class T>
		bool Scalar(T& Value)
		{
			const uint8* Data = Take(sizeof(T));
			if (!Data) return false;
			FMemory::Memcpy(&Value, Data, sizeof(T));
			return true;
		}
	};
}
