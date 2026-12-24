// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Windows/WindowsHWrapper.h"

namespace ESQL::Stress
{
	/** -ESQLSeed=N repeats a failed run, -ESQLScale=N makes a longer one. */
	inline int32 Seed()
	{
		int32 Value = 20261223;
		FParse::Value(FCommandLine::Get(), TEXT("ESQLSeed="), Value);
		return Value;
	}

	inline int32 Scale()
	{
		int32 Value = 1;
		FParse::Value(FCommandLine::Get(), TEXT("ESQLScale="), Value);
		return FMath::Clamp(Value, 1, 1000);
	}

	/** Processor cycles this thread really used. Other work on the machine does not count. */
	inline uint64 Cycles()
	{
		ULONG64 Value = 0;
		::QueryThreadCycleTime(::GetCurrentThread(), &Value);
		return Value;
	}

	/** A private authoring tree under the temp folder, removed at the end of the test. */
	struct FScratch
	{
		FString Root, Source, Work;

		explicit FScratch(const TCHAR* Topic)
			: Root(FPaths::Combine(FPlatformProcess::UserTempDir(), FString(TEXT("ESQL-Stress-")) + Topic + TEXT("-") + FGuid::NewGuid().ToString()))
			, Source(Root / TEXT("Source"))
			, Work(Root / TEXT("Work"))
		{
			IFileManager::Get().MakeDirectory(*Source, true);
		}

		~FScratch() { IFileManager::Get().DeleteDirectory(*Root, false, true); }
		FScratch(const FScratch&) = delete;
		FScratch& operator=(const FScratch&) = delete;

		bool Save(const FString& Relative, const FString& Text) const
		{
			return FFileHelper::SaveStringToFile(Text, *(Source / Relative), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}
	};

	/** Counts what an editor action does on disk. Stays installed, because other threads may hold the topmost file layer. */
	class FFileCounter final : public IPlatformFile
	{
	public:
		/** Authoring tool processes started, contracts read, files queried one by one and bytes the tool sent back. */
		TAtomic<int32> ToolRuns{0}, ContractReads{0}, StatQueries{0};
		TAtomic<int64> ReplyBytes{0};

		static FFileCounter& Get()
		{
			static FFileCounter* Installed = nullptr;
			if (!Installed)
			{
				auto& Manager = FPlatformFileManager::Get();
				Installed = new FFileCounter(Manager.GetPlatformFile());
				Manager.SetPlatformFile(*Installed);
			}
			return *Installed;
		}

		void Reset()
		{
			ToolRuns = 0;
			ContractReads = 0;
			StatQueries = 0;
			ReplyBytes = 0;
		}

		virtual bool Initialize(IPlatformFile*, const TCHAR*) override { return true; }
		virtual IPlatformFile* GetLowerLevel() override { return Lower; }
		virtual void SetLowerLevel(IPlatformFile* File) override { Lower = File; }
		virtual const TCHAR* GetName() const override { return TEXT("ESQLStressCounter"); }
		virtual bool FileExists(const TCHAR* File) override { return Lower->FileExists(File); }
		virtual int64 FileSize(const TCHAR* File) override { return Lower->FileSize(File); }
		virtual bool DeleteFile(const TCHAR* File) override { return Lower->DeleteFile(File); }
		virtual bool IsReadOnly(const TCHAR* File) override { return Lower->IsReadOnly(File); }
		virtual bool MoveFile(const TCHAR* To, const TCHAR* From) override { return Lower->MoveFile(To, From); }
		virtual bool SetReadOnly(const TCHAR* File, bool bValue) override { return Lower->SetReadOnly(File, bValue); }
		virtual FDateTime GetTimeStamp(const TCHAR* File) override { return Lower->GetTimeStamp(File); }
		virtual void SetTimeStamp(const TCHAR* File, FDateTime Time) override { Lower->SetTimeStamp(File, Time); }
		virtual FDateTime GetAccessTimeStamp(const TCHAR* File) override { return Lower->GetAccessTimeStamp(File); }
		virtual FString GetFilenameOnDisk(const TCHAR* File) override { return Lower->GetFilenameOnDisk(File); }
		virtual bool DirectoryExists(const TCHAR* Path) override { return Lower->DirectoryExists(Path); }
		virtual bool CreateDirectory(const TCHAR* Path) override { return Lower->CreateDirectory(Path); }
		virtual bool DeleteDirectory(const TCHAR* Path) override { return Lower->DeleteDirectory(Path); }
		virtual FFileStatData GetStatData(const TCHAR* Path) override { ++StatQueries; return Lower->GetStatData(Path); }
		virtual bool IterateDirectory(const TCHAR* Path, FDirectoryVisitor& Visitor) override { return Lower->IterateDirectory(Path, Visitor); }
		virtual bool IterateDirectoryStat(const TCHAR* Path, FDirectoryStatVisitor& Visitor) override { return Lower->IterateDirectoryStat(Path, Visitor); }
		virtual FString ConvertToAbsolutePathForExternalAppForRead(const TCHAR* File) override { return Lower->ConvertToAbsolutePathForExternalAppForRead(File); }
		virtual FString ConvertToAbsolutePathForExternalAppForWrite(const TCHAR* File) override { return Lower->ConvertToAbsolutePathForExternalAppForWrite(File); }
		virtual FFileOpenAsyncResult OpenAsyncRead(const TCHAR* File, EOpenReadFlags Flags) override { return Lower->OpenAsyncRead(File, Flags); }
		virtual IAsyncReadFileHandle* OpenAsyncRead(const TCHAR* File, bool bAllowWrite) override { return Lower->OpenAsyncRead(File, bAllowWrite); }
		virtual FOpenMappedResult OpenMappedEx(const TCHAR* File, EOpenReadFlags Flags, int64 MaximumSize) override { return Lower->OpenMappedEx(File, Flags, MaximumSize); }

		virtual IFileHandle* OpenRead(const TCHAR* File, bool bAllowWrite) override
		{
			const FStringView Name(File);
			if (Name.EndsWith(TEXT(".contract.json"))) ++ContractReads;
			if (Name.EndsWith(TEXT("response.json")) && Name.Contains(TEXT("ESQL-Request-"))) ReplyBytes += Lower->FileSize(File);
			return Lower->OpenRead(File, bAllowWrite);
		}

		virtual IFileHandle* OpenWrite(const TCHAR* File, bool bAppend, bool bAllowRead) override
		{
			const FStringView Name(File);
			if (Name.EndsWith(TEXT("request.json")) && Name.Contains(TEXT("ESQL-Request-"))) ++ToolRuns;
			return Lower->OpenWrite(File, bAppend, bAllowRead);
		}

	private:
		explicit FFileCounter(IPlatformFile& File) : Lower(&File) {}
		IPlatformFile* Lower;
	};
}
