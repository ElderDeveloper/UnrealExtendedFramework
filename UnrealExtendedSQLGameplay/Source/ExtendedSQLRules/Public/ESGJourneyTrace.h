// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGContext.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

namespace ESG::Tests
{
	/** Bind a private trace to the automation report without putting its contents in the log. */
	inline bool WriteJourneyTrace(FAutomationTestBase& Test, int32 Number, const FJsonObject& Root)
	{
		if (!Test.TestTrue(TEXT("Journey result"), Number >= 1 && Number <= 5 && Obj(Root, TEXT("public")))) return false;
		const bool bPrivate = Obj(Root, TEXT("private")) != nullptr;
		FString Prefix;
		uint32 Checksum = 0;
		if (FParse::Value(FCommandLine::Get(), TEXT("ESGJourneyTrace="), Prefix))
		{
			const FString File = Prefix + FString::Printf(TEXT(".%d.json"), Number);
			if (!Test.TestTrue(TEXT("Use an absolute private journey trace prefix"),
				!Prefix.IsEmpty() && !FPaths::IsRelative(File))) return false;
			const FString Text = Json(Root);
			if (!Test.TestTrue(TEXT("Write fresh journey trace"), FFileHelper::SaveStringToFile(Text, *File,
				FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_NoReplaceExisting))) return false;
			const FTCHARToUTF8 Bytes(*Text);
			Checksum = FCrc::MemCrc32(Bytes.Get(), Bytes.Length());
		}
		Test.AddInfo(FString::Printf(TEXT("ESGJourney%d public=1 private=%d crc32=%08x"), Number, int32(bPrivate), Checksum));
		return true;
	}
}
#endif
