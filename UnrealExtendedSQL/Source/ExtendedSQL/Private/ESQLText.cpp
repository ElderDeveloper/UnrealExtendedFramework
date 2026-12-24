// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLText.h"
#include "Json/EFJsonTypes.h"
#include "Internationalization/Text.h"

FString FESQLRowRef::Token() const
{
	const auto Hex = [](const FString& Value)
	{
		const FTCHARToUTF8 Encoded(*Value);
		return BytesToHex(reinterpret_cast<const uint8*>(Encoded.Get()), Encoded.Length());
	};
	return Hex(Profile) + TEXT("/") + Hex(Table) + TEXT("/") + Hex(Key);
}

FString UESQLText::TextKey(const FESQLRowRef& Row, const FString& Column)
{
	if (!Row.IsSet() || Row.Profile.IsEmpty() || Row.Table.IsEmpty() || Column.IsEmpty()) return {};
	return Row.Token() + TEXT("/") + Column;
}

bool UESQLText::Localize(const FESQLValue& Source, const FString& TextNamespace, const FESQLRowRef& Row, const FString& Column, FText& Text)
{
	Text = FText::GetEmpty();
	const FString Key = TextKey(Row, Column);
	if (Source.Type != EESQLType::Text || TextNamespace.IsEmpty() || Key.IsEmpty()) return false;
	Text = FText::AsLocalizable_Advanced(*TextNamespace, *Key, Source.TextValue);
	return true;
}

namespace ESQL::Text
{
	// Unreal writes localized, invariant, string table and generated text as an uppercase macro with arguments.
	static bool IsMacro(const FString& Str)
	{
		int32 Name = 0;
		while (Name < Str.Len() && (FChar::IsUpper(Str[Name]) || Str[Name] == '_')) ++Name;
		return Name < Str.Len() && Str[Name] == '(' && FTextStringHelper::IsComplexText(*Str);
	}
}

bool UESQLText::ReadSQLText(const FESQLValue& Value, FText& Text)
{
	Text = FText::GetEmpty();
	if (Value.Type != EESQLType::Text) return false;
	const FString& Str = Value.TextValue;
	if (ESQL::Text::IsMacro(Str))
	{
		// Without required quotes Unreal turns a malformed macro into plain text for the player.
		FText Parsed;
		const TCHAR* End = EFJson::IsShallow(Str) ? FTextStringHelper::ReadFromBuffer(*Str, Parsed, nullptr, nullptr, true) : nullptr;
		if (!End || End != *Str + Str.Len()) return false;
		Text = MoveTemp(Parsed);
	}
	else Text = FText::FromString(Str);
	return true;
}

FESQLValue UESQLText::SerializeSQLText(const FText& Text)
{
	FString Buffer;
	FTextStringHelper::WriteToBuffer(Buffer, Text);
	if (ESQL::Text::IsMacro(Buffer) && Buffer.Equals(Text.ToString(), ESearchCase::CaseSensitive))
	{
		// Plain text that happens to look like a macro, for example a player's own input.
		Buffer.Reset();
		FTextStringHelper::WriteToBuffer(Buffer, FText::AsCultureInvariant(Text));
	}
	return FESQLValue::Text(MoveTemp(Buffer));
}
