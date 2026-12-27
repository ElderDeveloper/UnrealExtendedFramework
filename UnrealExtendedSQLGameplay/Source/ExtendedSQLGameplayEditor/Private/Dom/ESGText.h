// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

namespace ESG::Page
{
	enum class EFamily : uint8 { Sans, Display, Mono };

	/** Everything that decides what a letter looks like and how wide it is. */
	struct FFont
	{
		EFamily Family = EFamily::Sans;
		uint16 Weight = 400;
		bool bItalic = false;
		/** Digits of equal width. */
		bool bTabular = false;
		float Size = 16;
		float Spacing = 0;

		bool operator==(const FFont& O) const { return Family == O.Family && Weight == O.Weight && bItalic == O.bItalic && bTabular == O.bTabular && Size == O.Size && Spacing == O.Spacing; }
		friend uint32 GetTypeHash(const FFont& F) { return HashCombineFast(HashCombineFast(GetTypeHash(F.Size), GetTypeHash(F.Spacing)), (uint32)F.Family | F.Weight << 4 | (uint32)F.bItalic << 16 | (uint32)F.bTabular << 17); }
	};

	/** Whole pixels, as a browser rounds them. */
	struct FFontSize
	{
		float Ascent = 0, Descent = 0;
		/** Height of an x, and what the width of a field is made of: a usual letter and the widest one. */
		float XHeight = 0, Letter = 0, Widest = 0;
	};

	struct FGlyph
	{
		uint16 Id = 0;
		/** Which font file. */
		uint8 Face = 0;
		/** Place of its first letter in the text. */
		int32 At = 0;
		/** Where the glyph begins, from the start of the text. */
		float X = 0;
		float Advance = 0;
		float Dx = 0, Dy = 0;
	};

	struct FShaped
	{
		TArray<FGlyph> Glyphs;
		float Width = 0;
		int32 Len = 0;

		/** Distance from the start to a letter. */
		float To(int32 At) const;
	};

	/** One letter as grey values. */
	struct FGlyphImage
	{
		int32 Left = 0, Top = 0, Width = 0, Height = 0;
		TArray<uint8> Grey;
	};

	/** The page's fonts, read from Resources/Fonts. Letters that they lack come from fonts of the system. */
	class FFonts
	{
	public:
		static FFonts& Get();
		~FFonts();
		static void Shut();

		const FFontSize& SizeOf(const FFont& Font);
		TSharedRef<const FShaped> Shape(FStringView Text, const FFont& Font);
		/** Quarter: how many quarters of a pixel the letter stands further right. */
		FGlyphImage Draw(uint8 Face, uint16 Glyph, float Pixels, int32 Quarter, bool bItalic);
		/** The same face as another one in this process. */
		static FString Folder();

	private:
		struct FFace;
		FFonts();
		uint8 Pick(const FFont& Font) const;
		void ShapeWith(uint8 Face, FStringView Text, int32 From, int32 Num, const FFont& Font, FShaped& Out, int32 Depth);

		struct FKey
		{
			FFont Font;
			FString Text;
			bool operator==(const FKey& O) const { return Font == O.Font && Text.Equals(O.Text, ESearchCase::CaseSensitive); }
			friend uint32 GetTypeHash(const FKey& K) { return HashCombineFast(GetTypeHash(K.Font), FCrc::MemCrc32(*K.Text, K.Text.Len() * sizeof(TCHAR))); }
		};

		void* Library = nullptr;
		TArray<TUniquePtr<FFace>> Faces;
		int32 FirstOther = 0;
		/** Which family another font belongs to: 0 all, else 1 + EFamily. */
		TArray<uint8> For;
		TMap<FFont, FFontSize> Sizes;
		TMap<FKey, TSharedRef<const FShaped>> Shaped;
	};
}
