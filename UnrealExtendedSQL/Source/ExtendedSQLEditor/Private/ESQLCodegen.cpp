// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLCodegen.h"

#include "BlueprintActionDatabase.h"
#include "ESQLFormat.h"
#include "K2Node_ESQLContract.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace ESQL::Generate
{
	static FString Marker(const FString& Profile)
	{
		return TEXT("// UnrealExtendedSQL generated bindings for ") + Profile + TEXT("\n");
	}

	static FString NativeType(const FString& Type)
	{
		if (Type == TEXT("text")) return TEXT("FString");
		if (Type == TEXT("bytes")) return TEXT("TArray<uint8>");
		return Type;
	}

	static FString Encode(const FDeclaredField& Field)
	{
		const FString Member = TEXT("Input_") + Field.Name;
		FString Function = TEXT("Integer");
		if (Field.Type == TEXT("text")) Function = TEXT("Text");
		if (Field.Type == TEXT("double")) Function = TEXT("Real");
		if (Field.Type == TEXT("bytes")) Function = TEXT("Blob");
		const FString Value = TEXT("FESQLValue::") + Function + TEXT("(") + Member + TEXT(")");
		return Field.bNullable ? TEXT("bNull_") + Field.Name + TEXT(" ? FESQLValue::Null() : ") + Value : Value;
	}

	static void AppendField(FString& Out, const FDeclaredField& Field)
	{
		const FString Name = Field.Name;
		const FString Property = TEXT("\tUPROPERTY(EditAnywhere, BlueprintReadWrite, Category=\"SQL\")\n\t");
		const FString Prefix = Field.bInput ? TEXT("Input_") : TEXT("Field_");
		Out += Property + NativeType(Field.Type) + TEXT(" ") + Prefix + Name + TEXT("{};\n");
		if (Field.bNullable) Out += Property + TEXT("bool bNull_") + Name + TEXT(" = false;\n");
		if (Field.Default) Out += Property + TEXT("bool bUseDefault_") + Name + TEXT(" = true;\n");
		Out += TEXT("\tstatic const TCHAR* Id_") + Name + TEXT("() { return TEXT(\"") + Field.Id + TEXT("\"); }\n");
	}

	static void AppendDecoder(FString& Out, const FDeclaredField& Field)
	{
		FString Storage = TEXT("Integer"), Convert = TEXT("Cell.IntegerValue"), Extra;
		if (Field.Type == TEXT("text")) { Storage = TEXT("Text"); Convert = TEXT("Cell.TextValue"); }
		else if (Field.Type == TEXT("double")) { Storage = TEXT("Real"); Convert = TEXT("Cell.RealValue"); }
		else if (Field.Type == TEXT("bytes")) { Storage = TEXT("Blob"); Convert = TEXT("Cell.BlobValue"); }
		else if (Field.Type == TEXT("bool"))
		{
			Convert = TEXT("Cell.IntegerValue != 0");
			Extra = TEXT(" || (Cell.IntegerValue != 0 && Cell.IntegerValue != 1)");
		}
		else if (Field.Type == TEXT("int32"))
		{
			Convert = TEXT("static_cast<int32>(Cell.IntegerValue)");
			Extra = TEXT(" || Cell.IntegerValue < MIN_int32 || Cell.IntegerValue > MAX_int32");
		}
		Out += TEXT("\t\t{\n\t\t\tconst int32 Index = Ids.IndexOfByKey(Id_") + Field.Name + TEXT("());\n")
			TEXT("\t\t\tif (!Row.IsValidIndex(Index)) return false;\n\t\t\tconst auto& Cell = Row[Index];\n");
		if (Field.bNullable)
			Out += TEXT("\t\t\tbNull_") + Field.Name + TEXT(" = Cell.Type == EESQLType::Null;\n\t\t\tif (!bNull_") + Field.Name + TEXT(")\n");
		Out += TEXT("\t\t\t{\n\t\t\t\tif (Cell.Type != EESQLType::") + Storage + Extra + TEXT(") return false;\n")
			TEXT("\t\t\t\tField_") + Field.Name + TEXT(" = ") + Convert + TEXT(";\n\t\t\t}\n\t\t}\n");
	}

	static void AppendContract(FString& Out, const FString& Header, const Bindings::FEntry& Entry)
	{
		const auto& Shape = Entry.Shape;
		const FString Type = TEXT("F") + Header + TEXT("_") + Shape.Id;
		const FString Row = Type + TEXT("_Row");
		const FString Args = Type + TEXT("_Args");
		const FString Tags = TEXT("USTRUCT(BlueprintType, meta=(ESQLProfile=\"") + Entry.Profile +
			TEXT("\", ESQLContract=\"") + Shape.Id + TEXT("\", ESQLSignature=\"") + Bindings::Signature(Shape) + TEXT("\"))\nstruct ");
		Out += Tags + Row + TEXT("\n{\n\tGENERATED_BODY()\n");
		for (const auto& Field : Shape.Fields) if (!Field.bInput) AppendField(Out, Field);
		Out += TEXT("\tbool Decode(const TArray<FString>& Ids, const TArray<FESQLValue>& Row)\n\t{\n");
		for (const auto& Field : Shape.Fields) if (!Field.bInput) AppendDecoder(Out, Field);
		Out += TEXT("\t\treturn true;\n\t}\n};\n\n");
		Out += Tags + Args + TEXT("\n{\n\tGENERATED_BODY()\n");
		for (const auto& Field : Shape.Fields) if (Field.bInput) AppendField(Out, Field);
		Out += TEXT("\tstatic const TCHAR* Profile() { return TEXT(\"") + Entry.Profile + TEXT("\"); }\n")
			TEXT("\tstatic const TCHAR* Contract() { return TEXT(\"") + Shape.Id + TEXT("\"); }\n")
			TEXT("\tTMap<FString, FESQLValue> Bind() const\n\t{\n\t\tTMap<FString, FESQLValue> Inputs;\n");
		for (const auto& Field : Shape.Fields)
		{
			if (!Field.bInput) continue;
			Out += TEXT("\t\t");
			if (Field.Default) Out += TEXT("if (!bUseDefault_") + Field.Name + TEXT(") ");
			Out += TEXT("Inputs.Add(TEXT(\"") + Field.Name + TEXT("\"), ") + Encode(Field) + TEXT(");\n");
		}
		Out += TEXT("\t\treturn Inputs;\n\t}\n");
		if (Shape.bWrite)
			Out += TEXT("\tFESQLNamedCommand Command() const\n\t{\n\t\tFESQLNamedCommand Call;\n")
				TEXT("\t\tCall.Command = Contract();\n\t\tCall.Inputs = Bind();\n\t\treturn Call;\n\t}\n");
		Out += TEXT("\tusing FReply = TFunction<void(FESQLResult, TArray<") + Row + TEXT(">)>;\n")
			TEXT("\tint64 Run(FESQLSession& Session, FReply Reply) const\n\t{\n")
			TEXT("\t\tif (!Session.GetId().Equals(Profile()))\n\t\t{\n")
			TEXT("\t\t\tif (Reply) Reply(FESQLResult::Error(EESQLStatus::InvalidProfile, TEXT(\"Incorrect SQL profile.\")), {});\n")
			TEXT("\t\t\treturn 0;\n\t\t}\n")
			TEXT("\t\treturn Session.") + (Shape.bWrite ? TEXT("WriteNamed") : TEXT("ReadNamed")) +
			TEXT("(Contract(), Bind(), [Reply = MoveTemp(Reply)](FESQLResult Result) mutable\n\t\t{\n")
			TEXT("\t\t\tif (!Reply) return;\n\t\t\tTArray<") + Row + TEXT("> Values;\n")
			TEXT("\t\t\tif (Result.IsSuccess())\n\t\t\t{\n\t\t\t\tValues.Reserve(Result.Rows.Num());\n")
			TEXT("\t\t\t\tfor (const auto& Cells : Result.Rows)\n\t\t\t\t{\n")
			TEXT("\t\t\t\t\tif (!Values.AddDefaulted_GetRef().Decode(Result.PinIds, Cells))\n\t\t\t\t\t{\n")
			TEXT("\t\t\t\t\t\tResult.Status = EESQLStatus::SchemaMismatch;\n")
			TEXT("\t\t\t\t\t\tResult.Message = TEXT(\"Regenerate SQL bindings. A returned write has already committed.\");\n")
			TEXT("\t\t\t\t\t\tValues.Reset();\n\t\t\t\t\t\tbreak;\n\t\t\t\t\t}\n\t\t\t\t}\n\t\t\t}\n")
			TEXT("\t\t\tReply(MoveTemp(Result), MoveTemp(Values));\n\t\t});\n\t}\n};\n\n");
	}
}

void UESQLCodegen::RefreshSQLNodes()
{
	// Without a list there is nothing to renew. Making it here would delay the start of the editor: from then on the list follows
	// every asset that the first map loads, and one of them can wait until the project has been searched for assets.
	if (FBlueprintActionDatabase* const Known = FBlueprintActionDatabase::TryGet()) Known->RefreshClassActions(UK2Node_ESQLContract::StaticClass());
}

bool UESQLCodegen::PreviewSQLHeader(const FString& ProfileId, const FString& HeaderName, FString& Source, FString& Error)
{
	Source.Reset();
	Error.Reset();
	if (!ESQL::Format::ValidName(ProfileId) || HeaderName.IsEmpty() || HeaderName.Len() > 64 ||
		!FChar::IsAlpha(HeaderName[0]) || HeaderName.Len() != FCString::Strlen(*HeaderName))
	{
		Error = TEXT("Expected a valid profile ID and an identifier for the header.");
		return false;
	}
	for (const TCHAR C : HeaderName)
		if (C > 127 || (!FChar::IsAlnum(C) && C != '_'))
		{
			Error = TEXT("Use only ASCII letters, numbers and underscores in the header name.");
			return false;
		}
	TArray<ESQL::Bindings::FEntry> Entries;
	if (!ESQL::Bindings::Discover(Entries, Error)) return false;
	FString Body;
	for (const auto& Entry : Entries)
		if (Entry.Profile.Equals(ProfileId)) ESQL::Generate::AppendContract(Body, HeaderName, Entry);
	if (Body.IsEmpty())
	{
		Error = TEXT("Register a source profile with named SQL contracts.");
		return false;
	}
	Source = ESQL::Generate::Marker(ProfileId) + TEXT("#pragma once\n\n#include \"ESQLSession.h\"\n#include \"") +
		HeaderName + TEXT(".generated.h\"\n\n") + Body;
	return true;
}

bool UESQLCodegen::GenerateSQLHeader(const FString& ProfileId, const FString& OutputFile, FString& Error, bool bReplaceGenerated)
{
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Source"));
	const FString Full = FPaths::ConvertRelativePathToFull(FPaths::IsRelative(OutputFile) ? FPaths::ProjectDir() / OutputFile : OutputFile);
	if (!FPaths::IsUnderDirectory(Full, Root) || FPaths::GetExtension(Full) != TEXT("h") ||
		!IFileManager::Get().DirectoryExists(*FPaths::GetPath(Full)))
	{
		Error = TEXT("Select an existing project Source directory and a .h file.");
		return false;
	}
	FString Source;
	if (!PreviewSQLHeader(ProfileId, FPaths::GetBaseFilename(Full), Source, Error)) return false;
	if (FPaths::FileExists(Full))
	{
		FString Existing;
		const bool bRead = FFileHelper::LoadFileToString(Existing, *Full);
		Existing.ReplaceInline(TEXT("\r\n"), TEXT("\n")); // Git may check the header out with Windows line endings.
		if (!bRead || !Existing.StartsWith(ESQL::Generate::Marker(ProfileId)))
		{
			Error = TEXT("The existing header does not belong to this generator and profile.");
			return false;
		}
		if (Source.Equals(Existing)) return true;
		if (!bReplaceGenerated)
		{
			Error = TEXT("Review the preview and opt into replacing this generated header.");
			return false;
		}
	}
	const FString Temp = Full + TEXT(".") + FGuid::NewGuid().ToString() + TEXT(".tmp");
	if (!FFileHelper::SaveStringToFile(Source, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) ||
		!IFileManager::Get().Move(*Full, *Temp, bReplaceGenerated, false))
	{
		IFileManager::Get().Delete(*Temp);
		Error = TEXT("Could not publish the generated SQL header.");
		return false;
	}
	return true;
}

int32 UESQLGenerateBindingsCommandlet::Main(const FString& Params)
{
	FString Profile, Output, Error;
	if (FParse::Value(*Params, TEXT("Profile="), Profile) && FParse::Value(*Params, TEXT("Output="), Output) &&
		UESQLCodegen::GenerateSQLHeader(Profile, Output, Error, FParse::Param(*Params, TEXT("ReplaceGenerated")))) return 0;
	UE_LOG(LogTemp, Error, TEXT("Expected -Profile=<id> -Output=Source/<module>/<name>.h. %s"), *Error);
	return 1;
}
