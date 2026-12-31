// Copyright Moon Punch Games. All Rights Reserved.

#include "EFAssetReport.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "Json/EFJsonTypes.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Serialization/JsonSerializer.h"
#include "TraceServices/AnalysisService.h"
#include "TraceServices/ITraceServicesModule.h"

namespace EFAssetAudit
{
	static constexpr int64 MaxDocument = 64 * 1024 * 1024;

	static FString Full(const FString& File)
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()), File);
	}

	bool AllowedPath(const FString& Path, bool bWrite)
	{
		return !Path.IsEmpty() && !Path.Contains(TEXT("\"")) && !Path.Contains(TEXT("\n")) &&
			!Path.Contains(TEXT("\r")) && !Path.EndsWith(TEXT("\\")) &&
			EFJson::IsFileAccessAllowed(Full(Path), bWrite, TEXT("AssetInspector"));
	}

	static bool LoadText(const FString& File, FString& Doc)
	{
		const int64 Size = IFileManager::Get().FileSize(*File);
		return Size > 0 && Size <= MaxDocument && FFileHelper::LoadFileToString(Doc, *File);
	}

	bool ParseReport(const FString& Document, TSharedPtr<FJsonObject>& Result)
	{
		Result.Reset();
		TSharedPtr<FJsonObject> Data;
		FString Schema;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Document), Data) || !Data ||
			!Data->TryGetStringField(TEXT("schema"), Schema) || Schema != TEXT("Extended.AssetReport.1")) return false;
		for (const TCHAR* Key : { TEXT("context"), TEXT("coverage"), TEXT("comparison") })
		{
			if (!Data->HasTypedField<EJson::Object>(Key)) return false;
		}
		if (!Data->GetObjectField(TEXT("coverage"))->HasTypedField<EJson::Array>(TEXT("gaps"))) return false;
		TSet<FString> Names;
		for (const TCHAR* Key : { TEXT("packages"), TEXT("roots"), TEXT("edges"), TEXT("usage"), TEXT("findings") })
		{
			const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
			if (!Data->TryGetArrayField(Key, Rows)) return false;
			for (const auto& Item : *Rows)
			{
				if (!Item || Item->Type != EJson::Object) return false;
				const auto& Row = Item->AsObject();
				FString Name;
				if (FCString::Strcmp(Key, TEXT("packages")) == 0)
				{
					if (!Row->TryGetStringField(TEXT("package"), Name) || !Name.StartsWith(TEXT("/")) ||
						Name.Len() > 1024 || Names.Contains(Name.ToLower())) return false;
					Names.Add(Name.ToLower());
				}
				if (FCString::Strcmp(Key, TEXT("roots")) == 0 &&
					(!Row->TryGetStringField(TEXT("package"), Name) || !Names.Contains(Name.ToLower()))) return false;
				if (FCString::Strcmp(Key, TEXT("edges")) == 0)
				{
					FString From, To, Kind;
					if (!Row->TryGetStringField(TEXT("from"), From) || !Row->TryGetStringField(TEXT("to"), To) ||
						!Row->TryGetStringField(TEXT("kind"), Kind) || !Names.Contains(From.ToLower()) || !Names.Contains(To.ToLower()) ||
						(Kind != TEXT("Hard") && Kind != TEXT("Soft") && Kind != TEXT("Manage"))) return false;
				}
			}
		}
		Result = MoveTemp(Data);
		return true;
	}

	bool ReadReport(const FString& File, FString& Document, TSharedPtr<FJsonObject>& Result, FString& Error)
	{
		Result.Reset();
		if (AllowedPath(File, false) && LoadText(Full(File), Document) && ParseReport(Document, Result)) return true;
		Error = TEXT("Cannot read a complete Extended.AssetReport.1 file. Check file access and the 64 MiB limit.");
		return false;
	}

	FReportJob::~FReportJob()
	{
		for (const auto& File : { GraphFile, TraceFile, OutputFile })
			if (!File.IsEmpty()) IFileManager::Get().Delete(*File);
	}

	bool FReportJob::Save(const FString& Destination) const
	{
		if (bCancelled.Load() || !Result || !Destination.EndsWith(TEXT(".json")) || !AllowedPath(Destination, true)) return false;
		const auto Target = Full(Destination);
		// The editor chooses its export destination after analysis.
		for (const FString& Input : InputFiles)
			if (FPaths::IsSamePath(Input, Target)) return false;
		const auto Staged = Target + TEXT(".") + FGuid::NewGuid().ToString() + TEXT(".json");
		if (!AllowedPath(Staged, true)) return false;
		const bool bSaved = FFileHelper::SaveStringToFile(Document, *Staged, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
			&& IFileManager::Get().Move(*Target, *Staged, true);
		if (!bSaved) IFileManager::Get().Delete(*Staged);
		return bSaved;
	}

	bool FReportJob::Prepare(FReportInputs In, const FString& Destination, FString& Error)
	{
		check(IsInGameThread());
		Error = TEXT("Invalid, inaccessible or conflicting asset input/output paths.");
		auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedFoundation"));
		if (!Plugin) return false;
		const FString Tool = FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir() / TEXT("Scripts/ef_asset_report.py"));
		if (!FPaths::FileExists(Tool) || Tool.Contains(TEXT("\"")))
		{
			Error = TEXT("Missing Foundation/Scripts/ef_asset_report.py.");
			return false;
		}
		const FString EnginePython = FPaths::EngineDir() / TEXT("Binaries/ThirdParty/Python3");
#if PLATFORM_WINDOWS
		Python = EnginePython / TEXT("Win64/python.exe");
#elif PLATFORM_MAC
		Python = EnginePython / TEXT("Mac/bin/python3");
#else
		Python = EnginePython / TEXT("Linux/bin/python3");
#endif
		Python = FPaths::ConvertRelativePathToFull(Python);
		if (!FPaths::FileExists(Python)) Python = PLATFORM_WINDOWS ? TEXT("python.exe") : TEXT("python3");
		Arguments = TEXT("-B -E -s \"") + Tool + TEXT("\"");
		const FString Temp = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Assets") / FGuid::NewGuid().ToString());
		OutputFile = Temp + TEXT("-report.json");
		if (!AllowedPath(OutputFile, true) || !AllowedPath(OutputFile, false) ||
			!IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutputFile), true)) return false;
		if (!Destination.IsEmpty() && (!AllowedPath(Destination, true) || !Destination.EndsWith(TEXT(".json")))) return false;
		if (!In.Html.IsEmpty() && (!AllowedPath(In.Html, true) || !In.Html.EndsWith(TEXT(".html")))) return false;
		if (!In.Profile.IsEmpty() && !In.Profile.EndsWith(TEXT(".json")))
		{
			if (In.Profile.Contains(TEXT("/")) || In.Profile.Contains(TEXT("\\")) || In.Profile.Contains(TEXT(".."))) return false;
			In.Profile = TEXT("Config/Assets/") + In.Profile + TEXT(".json");
		}
		for (const auto& Path : { In.Inventory, In.Baseline, In.Profile, In.Graph, In.Trace, In.Selection.TracePath })
		{
			if (Path.IsEmpty()) continue;
			if (!AllowedPath(Path, false) || !FPaths::FileExists(Full(Path)) ||
				(!Destination.IsEmpty() && FPaths::IsSamePath(Full(Path), Full(Destination))) ||
				(!In.Html.IsEmpty() && FPaths::IsSamePath(Full(Path), Full(In.Html)))) return false;
			InputFiles.Add(Full(Path));
		}
		auto Add = [&](const TCHAR* Flag, const FString& File)
		{
			if (!File.IsEmpty()) Arguments += FString::Printf(TEXT(" --%s \"%s\""), Flag, *Full(File));
		};
		auto& Options = In.ScanOptions;
		if (!In.Profile.IsEmpty())
		{
			FString Text;
			TSharedPtr<FJsonObject> Profile;
			if (!LoadText(Full(In.Profile), Text) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Profile) || !Profile)
			{
				Error = TEXT("Invalid target profile.");
				return false;
			}
			TArray<FString> Roots;
			if (Profile->TryGetStringArrayField(TEXT("roots"), Roots) && !Roots.IsEmpty())
			{
				if (!Options.Roots.IsEmpty()) Options.Roots += TEXT(",");
				Options.Roots += FString::Join(Roots, TEXT(","));
			}
			if (Options.BuildId.IsEmpty()) Profile->TryGetStringField(TEXT("buildId"), Options.BuildId);
			Profile->TryGetStringArrayField(TEXT("expectedSources"), Options.ExpectedSources);
			Profile->TryGetNumberField(TEXT("maxDepth"), Options.MaxDepth);
			Profile->TryGetNumberField(TEXT("maxPackages"), Options.MaxPackages);
			Profile->TryGetNumberField(TEXT("maxEdges"), Options.MaxEdges);
		}
		if (Options.MaxDepth < 0 || Options.MaxDepth > 32 || Options.MaxPackages < 1 || Options.MaxPackages > 50000 ||
			Options.MaxEdges < 1 || Options.MaxEdges > 500000)
		{
			Error = TEXT("Invalid scan limits.");
			return false;
		}
		if (In.Graph.IsEmpty() && (!Options.Roots.IsEmpty() || Options.bProviders || Options.bManager))
		{
			GraphFile = Temp + TEXT("-graph.json");
			if (!AllowedPath(GraphFile, false) || !Scan(Options).Save(GraphFile, true))
			{
				Error = TEXT("Cannot save graph snapshot. Check scan size and project file policy.");
				return false;
			}
			In.Graph = GraphFile;
		}
		Selection = In.Selection;
		if (In.Trace.EndsWith(TEXT(".utrace")))
		{
			Selection.TracePath = In.Trace;
			In.Trace.Reset();
		}
		if (!Selection.TracePath.IsEmpty())
		{
			TraceFile = Temp + TEXT("-loads.json");
			if (!Selection.TracePath.EndsWith(TEXT(".utrace")) || !AllowedPath(TraceFile, true) || !AllowedPath(TraceFile, false)) return false;
			Selection.TracePath = Full(Selection.TracePath);
			auto& Module = FModuleManager::LoadModuleChecked<ITraceServicesModule>(TEXT("TraceServices"));
			Service = Module.GetAnalysisService();
			if (!Service) Service = Module.CreateAnalysisService();
			if (!Service) { Error = TEXT("TraceServices unavailable."); return false; }
		}
		Add(TEXT("trace"), TraceFile);
		Add(TEXT("trace"), In.Trace);
		Add(TEXT("graph"), In.Graph);
		Add(TEXT("profile"), In.Profile);
		Add(TEXT("inventory"), In.Inventory);
		Add(TEXT("baseline"), In.Baseline);
		Add(TEXT("report"), OutputFile);
		Add(TEXT("html"), In.Html);
		if (In.bFailOnPolicy) Arguments += TEXT(" --fail-on-policy");
		if (In.bRequireComplete) Arguments += TEXT(" --require-complete");
		Error.Reset();
		return true;
	}

	int32 FReportJob::Execute(FString& Error)
	{
		Result.Reset();
		Document.Reset();
		if (bCancelled.Load() || (Service && !ExtractTrace(Error)) || bCancelled.Load()) return 2;
		FString Output;
		int32 Code = 2;
		if (!FPlatformProcess::ExecProcess(*Python, *Arguments, &Code, &Output, &Error) ||
			(Code != 0 && Code != 1) || bCancelled.Load() || !LoadText(OutputFile, Document) || !ParseReport(Document, Result))
		{
			if (Error.IsEmpty()) Error = TEXT("Cannot generate report. Verify Python 3.10+ and the selected inputs.");
			return 2;
		}
		return Code;
	}
}
