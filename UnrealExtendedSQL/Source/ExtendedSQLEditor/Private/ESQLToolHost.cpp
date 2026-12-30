// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLToolHost.h"

#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/Paths.h"
#include "Windows/WindowsHWrapper.h"

DEFINE_LOG_CATEGORY_STATIC(LogESQLTool, Log, All);

namespace ESQL
{
	/** A large buffer, so a long reply does not wait for a frame after every few kilobytes. */
	bool FToolHost::FPipe::Open(bool bWriteLocal)
	{
		SECURITY_ATTRIBUTES Attributes = { sizeof(SECURITY_ATTRIBUTES), nullptr, Windows::TRUE };
		return ::CreatePipe(&Read, &Write, &Attributes, 1 << 20) &&
			::SetHandleInformation(bWriteLocal ? Write : Read, HANDLE_FLAG_INHERIT, 0);
	}

	void FToolHost::FPipe::Close()
	{
		FPlatformProcess::ClosePipe(Read, Write);
		Read = Write = nullptr;
	}

	/** The process keeps the modules it loaded. An updated plugin needs a new one. */
	static FString ToolVersion(const FString& Folder)
	{
		FString Result;
		IFileManager::Get().IterateDirectoryStat(*Folder, [&Result](const TCHAR* Path, const FFileStatData& Stat)
		{
			const FStringView Name(Path);
			if (Name.EndsWith(TEXT(".py"))) Result += FString::Printf(TEXT("%s|%lld|%lld;"), Path, Stat.FileSize, Stat.ModificationTime.GetTicks());
			return true;
		});
		return Result;
	}

	FToolHost& FToolHost::Get()
	{
		check(IsInGameThread());
		static FToolHost Host;
		return Host;
	}

	bool FToolHost::Start(FString& OutError)
	{
		const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQL"));
#if defined(ESQL_ENGINE_PYTHON)
		const FString Python = FPaths::ConvertRelativePathToFull(FPaths::EngineDir() / TEXT(ESQL_ENGINE_PYTHON));
#else
		const FString Python;
#endif
		const FString Script = Plugin ? FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir() / TEXT("Tools/esql.py")) : FString();
		const FString Found = Plugin ? ToolVersion(FPaths::GetPath(Script)) : FString();
		if (Process.IsValid() && FPlatformProcess::IsProcRunning(Process))
		{
			if (Found == Version || !Waiting.IsEmpty()) return true;
			Stop();
		}
		Kill();
		if (!FPaths::FileExists(Script) || !FPaths::FileExists(Python))
		{
			OutError = TEXT("Install the Win64 engine Python runtime and the plugin's Tools/esql.py.");
			return false;
		}
		if (Input.Open(true) && Output.Open(false) && Errors.Open(false))
		{
			// -E and -s keep PYTHONHOME, PYTHONPATH and user packages of another Python installation out of the engine's.
			Process = FPlatformProcess::CreateProc(*Python, *FString::Printf(TEXT("-E -s -B \"%s\" serve"), *Script), false, true, true,
				&ProcessId, 0, nullptr, Output.Write, Input.Read, Errors.Write);
		}
		// Only the process may hold its own ends. Then each side notices when the other one is gone.
		FPlatformProcess::ClosePipe(Input.Read, Output.Write);
		FPlatformProcess::ClosePipe(nullptr, Errors.Write);
		Input.Read = Output.Write = Errors.Write = nullptr;
		if (!Process.IsValid())
		{
			Kill();
			OutError = TEXT("Could not start the SQL authoring tool.");
			return false;
		}
		Version = Found;
		++NumStarts;
		return true;
	}

	bool FToolHost::Write(const FString& Line)
	{
		const FTCHARToUTF8 Text(*(Line + TEXT("\n")));
		int32 Written = 0;
		return FPlatformProcess::WritePipe(Input.Write, reinterpret_cast<const uint8*>(Text.Get()), Text.Length(), &Written) && Written == Text.Length();
	}

	int32 FToolHost::Send(const FString& Action, const FString& Source, const FString& Work, const TSharedRef<FJsonObject>& Request, FString& OutError)
	{
		if (!Start(OutError)) return 0;
		const auto Message = MakeShared<FJsonObject>();
		Message->SetNumberField(TEXT("call"), ++LastId);
		Message->SetStringField(TEXT("action"), Action);
		Message->SetStringField(TEXT("source"), Source);
		Message->SetStringField(TEXT("work"), Work);
		Message->SetObjectField(TEXT("request"), Request);
		const FString Line = UEFJsonLibrary::JsonObjectToString(FEFJsonObject(Message));
		if (Line.IsEmpty())
		{
			OutError = TEXT("Could not write the workbench request.");
			return 0;
		}
		++NumRequests;
		Waiting.Add(LastId, { Action, FPlatformTime::Seconds() });
		if (!Write(Line)) Pump(); // The process ended a moment ago. Pump finds out why and answers the request.
		return LastId;
	}

	void FToolHost::Pump()
	{
		if (!Process.IsValid()) return;
		const bool bRunning = FPlatformProcess::IsProcRunning(Process); // Look first. What it wrote before its end is still there.
		TArray<uint8> Bytes;
		while (FPlatformProcess::ReadPipeToArray(Errors.Read, Bytes))
		{
			const auto Text = StringCast<TCHAR>(reinterpret_cast<const UTF8CHAR*>(Bytes.GetData()), Bytes.Num());
			Trace = (Trace + FString::ConstructFromPtrSize(Text.Get(), Text.Length())).Right(2000);
		}
		while (FPlatformProcess::ReadPipeToArray(Output.Read, Bytes))
		{
			NumReplyBytes += Bytes.Num();
			int32 Begin = 0;
			for (int32 End; (End = Begin + MakeArrayView(Bytes).RightChop(Begin).Find('\n')) >= Begin; Begin = End + 1)
			{
				Partial.Append(Bytes.GetData() + Begin, End - Begin);
				const auto Text = StringCast<TCHAR>(reinterpret_cast<const UTF8CHAR*>(Partial.GetData()), Partial.Num());
				FEFJsonObject Reply;
				int32 Id = 0;
				const bool bReply = UEFJsonLibrary::ParseJsonObject(FString::ConstructFromPtrSize(Text.Get(), Text.Length()), Reply) &&
					Reply.IsValid() && Reply.Object->TryGetNumberField(TEXT("call"), Id);
				Partial.Reset();
				if (TPair<FString, double> Asked; bReply && Waiting.RemoveAndCopyValue(Id, Asked))
				{
					Answers.Add(Id, { Reply.Object, FString() });
					const double Took = FPlatformTime::Seconds() - Asked.Value;
					Seconds += Took;
					UE_CLOG(Took > .15, LogESQLTool, Log, TEXT("%s took %.0f ms, %d KB"), *Asked.Key, Took * 1000, (End - Begin) / 1024);
				}
				else if (!bReply) return Kill(TEXT("The authoring tool returned no valid response.")); // Nobody would ever get an answer.
			}
			Partial.Append(Bytes.GetData() + Begin, Bytes.Num() - Begin);
		}
		if (bRunning) return;
		int32 Code = -1;
		FPlatformProcess::GetProcReturnCode(Process, &Code);
		Ended(FString::Printf(TEXT("The SQL authoring tool stopped (exit %d). Repeat the action to start it again. %s"), Code, *Trace.Right(1000)));
	}

	void FToolHost::Ended(const FString& Reason)
	{
		for (const auto& Item : Waiting) Answers.Add(Item.Key, { nullptr, Reason });
		Waiting.Reset();
		Input.Close();
		Output.Close();
		Errors.Close();
		if (Process.IsValid()) FPlatformProcess::CloseProc(Process);
		Process.Reset();
		ProcessId = 0;
		Partial.Reset();
		Trace.Reset();
	}

	bool FToolHost::Take(int32 Id, TSharedPtr<FJsonObject>& OutReply, FString& OutError)
	{
		if (!Answers.Contains(Id)) Pump();
		TPair<TSharedPtr<FJsonObject>, FString> Answer;
		if (Answers.RemoveAndCopyValue(Id, Answer))
		{
			OutReply = Answer.Key;
			OutError = Answer.Value;
			return true;
		}
		if (Waiting.Contains(Id)) return false;
		OutError = TEXT("The SQL authoring tool does not know this request.");
		return true;
	}

	void FToolHost::Cancel(int32 Id)
	{
		if (Waiting.Contains(Id)) Write(FString::Printf(TEXT("{\"cancel\":%d}"), Id));
	}

	void FToolHost::Kill(const TCHAR* Reason)
	{
		if (Process.IsValid() && FPlatformProcess::IsProcRunning(Process))
		{
			FPlatformProcess::TerminateProc(Process, true);
			FPlatformProcess::WaitForProc(Process);
		}
		Ended(Reason ? Reason : TEXT("Stopped the authoring tool. Check the project's scripts for a query that never ends."));
	}

	void FToolHost::Stop()
	{
		if (!Process.IsValid()) return;
		// The end of its input ends the process. It finishes a publication first, and nothing else.
		FPlatformProcess::ClosePipe(nullptr, Input.Write);
		Input.Write = nullptr;
		for (const double Limit = FPlatformTime::Seconds() + 5; FPlatformProcess::IsProcRunning(Process) && FPlatformTime::Seconds() < Limit;)
			FPlatformProcess::Sleep(.001f);
		Kill();
	}
}
