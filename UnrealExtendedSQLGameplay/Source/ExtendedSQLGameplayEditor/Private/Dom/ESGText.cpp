// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGText.h"

#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

THIRD_PARTY_INCLUDES_START
#include "ft2build.h"
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_TRUETYPE_TABLES_H
#include "hb.h"
#include "hb-ot.h"
THIRD_PARTY_INCLUDES_END

// The engine's HarfBuzz takes its memory from whoever links it.
extern "C"
{
	void* HarfBuzzMalloc(size_t Size) { return FMemory::Malloc(Size); }
	void* HarfBuzzCalloc(size_t Num, size_t Size) { return FMemory::MallocZeroed(Num * Size); }
	void* HarfBuzzRealloc(void* Memory, size_t Size) { return FMemory::Realloc(Memory, Size); }
	void HarfBuzzFree(void* Memory) { FMemory::Free(Memory); }
}

namespace ESG::Page
{
	struct FFonts::FFace
	{
		TArray<uint8> Data;
		FT_Face Ft = nullptr;
		hb_font_t* Hb = nullptr;
		float Units = 1000;
		float Pixels = 0;

		~FFace()
		{
			if (Hb) hb_font_destroy(Hb);
			if (Ft) FT_Done_Face(Ft);
		}
	};

	namespace
	{
		TUniquePtr<FFonts>& Only()
		{
			static TUniquePtr<FFonts> Fonts;
			return Fonts;
		}
		// The files for each family by weight, in the order of EFamily.
		struct FFile { EFamily Family; uint16 Weight; const TCHAR* Name; };
		const FFile Files[] = {
			{EFamily::Sans, 400, TEXT("InstrumentSans-Regular.ttf")}, {EFamily::Sans, 500, TEXT("InstrumentSans-Medium.ttf")}, {EFamily::Sans, 600, TEXT("InstrumentSans-SemiBold.ttf")},
			{EFamily::Sans, 700, TEXT("InstrumentSans-Bold.ttf")},
			{EFamily::Display, 400, TEXT("Marcellus-Regular.ttf")},
			{EFamily::Mono, 400, TEXT("SplineSansMono-Regular.ttf")}, {EFamily::Mono, 600, TEXT("SplineSansMono-SemiBold.ttf")}};
	}

	FFonts& FFonts::Get()
	{
		if (!Only()) Only().Reset(new FFonts());
		return *Only();
	}

	void FFonts::Shut()
	{
		Only().Reset();
	}

	FString FFonts::Folder()
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQLGameplay"));
		return Plugin ? Plugin->GetBaseDir() / TEXT("Resources") : FString();
	}

	FFonts::FFonts()
	{
		FT_Library Made = nullptr;
		FT_Init_FreeType(&Made);
		Library = Made;
		TArray<FString> Paths;
		for (const FFile& File : Files) Paths.Add(Folder() / TEXT("Fonts") / File.Name);
		FirstOther = Paths.Num();
		const FString System = FPlatformMisc::GetEnvironmentVariable(TEXT("WINDIR")) / TEXT("Fonts");
		For.Init(0, Paths.Num());
		const auto Other = [&](const FString& Path, uint8 Of) { Paths.Add(Path); For.Add(Of); };
		Other(System / TEXT("consola.ttf"), 1 + (uint8)EFamily::Mono);
		Other(System / TEXT("georgia.ttf"), 1 + (uint8)EFamily::Display);
		Other(System / TEXT("times.ttf"), 1 + (uint8)EFamily::Display);
		for (const TCHAR* Name : {TEXT("segoeui.ttf"), TEXT("seguisym.ttf"), TEXT("seguiemj.ttf")}) Other(System / Name, 0);
		Other(FPaths::EngineContentDir() / TEXT("Slate/Fonts/DroidSansFallback.ttf"), 0);
		for (const FString& Path : Paths)
		{
			TUniquePtr<FFace> Face = MakeUnique<FFace>();
			if (FFileHelper::LoadFileToArray(Face->Data, *Path, FILEREAD_Silent) && FT_New_Memory_Face(Made, Face->Data.GetData(), Face->Data.Num(), 0, &Face->Ft) == 0)
			{
				Face->Units = Face->Ft->units_per_EM;
				hb_blob_t* const Blob = hb_blob_create((const char*)Face->Data.GetData(), Face->Data.Num(), HB_MEMORY_MODE_READONLY, nullptr, nullptr);
				hb_face_t* const Of = hb_face_create(Blob, 0);
				Face->Hb = hb_font_create(Of);
				hb_ot_font_set_funcs(Face->Hb);
				hb_font_set_scale(Face->Hb, (int)Face->Units, (int)Face->Units);
				hb_face_destroy(Of);
				hb_blob_destroy(Blob);
			}
			Faces.Add(MoveTemp(Face));
		}
	}

	FFonts::~FFonts()
	{
		Faces.Empty();
		FT_Done_FreeType((FT_Library)Library);
	}

	uint8 FFonts::Pick(const FFont& Font) const
	{
		// The nearest weight. Up to 500 a lighter file comes first, above it a heavier one, as in CSS.
		int32 Best = 0;
		float Far = MAX_flt;
		for (int32 At = 0; At < UE_ARRAY_COUNT(Files); ++At)
		{
			if (Files[At].Family != Font.Family || !Faces[At]->Hb) continue;
			const float Off = (float)Files[At].Weight - Font.Weight, Way = FMath::Abs(Off) + (Off != 0 && (Font.Weight > 500) == (Off < 0) ? 1000 : 0);
			if (Way < Far) { Far = Way; Best = At; }
		}
		return (uint8)Best;
	}

	const FFontSize& FFonts::SizeOf(const FFont& Font)
	{
		if (const FFontSize* Found = Sizes.Find(Font)) return *Found;
		FFontSize Size;
		if (const FFace& Face = *Faces[Pick(Font)]; Face.Ft)
		{
			const float Scale = Font.Size / Face.Units;
			Size.Ascent = FMath::RoundHalfFromZero(Face.Ft->ascender * Scale);
			Size.Descent = FMath::RoundHalfFromZero(-Face.Ft->descender * Scale);
			const TT_OS2* const Os = (const TT_OS2*)FT_Get_Sfnt_Table(Face.Ft, FT_SFNT_OS2);
			Size.XHeight = Os && Os->version >= 2 && Os->sxHeight > 0 ? Os->sxHeight * Scale : Font.Size * .5f;
			const float X = FT_Load_Char(Face.Ft, 'x', FT_LOAD_NO_SCALE) == 0 ? Face.Ft->glyph->advance.x * Scale : Font.Size * .55f;
			Size.Letter = FMath::Max(X, FMath::RoundToFloat(X));
			Size.Widest = FMath::RoundToFloat((Face.Ft->bbox.xMax - Face.Ft->bbox.xMin) * Scale);
		}
		return Sizes.Add(Font, Size);
	}

	void FFonts::ShapeWith(uint8 FaceAt, FStringView Text, int32 From, int32 Num, const FFont& Font, FShaped& Out, int32 Depth)
	{
		const FFace& Face = *Faces[FaceAt];
		hb_buffer_t* const Buffer = hb_buffer_create();
		hb_buffer_add_utf16(Buffer, (const uint16_t*)Text.GetData(), Text.Len(), From, Num);
		hb_buffer_guess_segment_properties(Buffer);
		if (hb_buffer_get_script(Buffer) == HB_SCRIPT_INVALID || hb_buffer_get_script(Buffer) == HB_SCRIPT_COMMON) hb_buffer_set_script(Buffer, HB_SCRIPT_LATIN);
		hb_feature_t Features[3];
		int32 NumFeatures = 0;
		if (Font.bTabular) hb_feature_from_string("tnum", -1, &Features[NumFeatures++]);
		if (Font.Spacing != 0) hb_feature_from_string("-liga", -1, &Features[NumFeatures++]);
		hb_shape(Face.Hb, Buffer, Features, NumFeatures);
		uint32 Count = 0;
		const hb_glyph_info_t* const Info = hb_buffer_get_glyph_infos(Buffer, &Count);
		const hb_glyph_position_t* const Place = hb_buffer_get_glyph_positions(Buffer, nullptr);
		const float Scale = Font.Size / Face.Units;
		for (uint32 At = 0; At < Count; ++At)
		{
			if (Info[At].codepoint == 0 && Depth < Faces.Num() - FirstOther)
			{
				// Letters that this font lacks: ask the next one for all of them at once.
				uint32 Next = At + 1;
				while (Next < Count && Info[Next].codepoint == 0) ++Next;
				const int32 Begin = Info[At].cluster, End = Next < Count ? (int32)Info[Next].cluster : From + Num;
				int32 Other = FirstOther + Depth;
				while (Other < Faces.Num() && (!Faces[Other]->Hb || For[Other] && For[Other] != 1 + (uint8)Font.Family)) ++Other;
				if (Other < Faces.Num())
				{
					ShapeWith((uint8)Other, Text, Begin, End - Begin, Font, Out, Other - FirstOther + 1);
					At = Next - 1;
					continue;
				}
			}
			FGlyph& G = Out.Glyphs.AddDefaulted_GetRef();
			G.Id = (uint16)Info[At].codepoint;
			G.Face = FaceAt;
			G.At = Info[At].cluster;
			G.X = Out.Width;
			G.Advance = Place[At].x_advance * Scale + Font.Spacing;
			G.Dx = Place[At].x_offset * Scale;
			G.Dy = -Place[At].y_offset * Scale;
			Out.Width += G.Advance;
		}
		hb_buffer_destroy(Buffer);
	}

	TSharedRef<const FShaped> FFonts::Shape(FStringView Text, const FFont& Font)
	{
		FKey Key{Font, FString(Text)};
		if (const TSharedRef<const FShaped>* Found = Shaped.Find(Key)) return *Found;
		if (Shaped.Num() > 40000) Shaped.Empty();
		const TSharedRef<FShaped> New = MakeShared<FShaped>();
		New->Len = Text.Len();
		if (const uint8 Face = Pick(Font); Text.Len() && Faces[Face]->Hb)
		{
			int32 Tab = INDEX_NONE;
			if (!Text.FindChar('\t', Tab)) ShapeWith(Face, Text, 0, Text.Len(), Font, *New, 0);
			else
			{
				// A tab is as wide as two spaces.
				ShapeWith(Face, FString(Text).Replace(TEXT("\t"), TEXT(" ")), 0, Text.Len(), Font, *New, 0);
				float More = 0;
				for (FGlyph& G : New->Glyphs) { G.X += More; if (Text[G.At] == '\t') { More += G.Advance; G.Advance *= 2; } }
				New->Width += More;
			}
		}
		return Shaped.Add(MoveTemp(Key), New);
	}

	float FShaped::To(int32 At) const
	{
		for (const FGlyph& G : Glyphs) if (G.At >= At) return G.X;
		return Width;
	}

	FGlyphImage FFonts::Draw(uint8 FaceAt, uint16 Glyph, float Pixels, int32 Quarter, bool bItalic)
	{
		FGlyphImage Out;
		FFace& Face = *Faces[FaceAt];
		if (!Face.Ft) return Out;
		if (Face.Pixels != Pixels)
		{
			FT_Set_Char_Size(Face.Ft, 0, (FT_F26Dot6)FMath::RoundToInt(Pixels * 64), 72, 72);
			Face.Pixels = Pixels;
		}
		if (FT_Load_Glyph(Face.Ft, Glyph, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) != 0) return Out;
		FT_GlyphSlot Slot = Face.Ft->glyph;
		if (bItalic)
		{
			const FT_Matrix Lean = {0x10000, 0x3600, 0, 0x10000};
			FT_Outline_Transform(&Slot->outline, &Lean);
		}
		FT_Outline_Translate(&Slot->outline, Quarter * 16, 0);
		if (FT_Render_Glyph(Slot, FT_RENDER_MODE_NORMAL) != 0) return Out;
		const FT_Bitmap& Map = Slot->bitmap;
		Out.Left = Slot->bitmap_left;
		Out.Top = Slot->bitmap_top;
		Out.Width = Map.width;
		Out.Height = Map.rows;
		Out.Grey.SetNumUninitialized(Out.Width * Out.Height);
		for (int32 Y = 0; Y < Out.Height; ++Y) FMemory::Memcpy(Out.Grey.GetData() + Y * Out.Width, Map.buffer + Y * Map.pitch, Out.Width);
		return Out;
	}
}
