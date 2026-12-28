// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGSQLFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGWorld.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESGDialogueCatalogReplay, "UnrealExtendedSQLGameplay.Dialogue.CatalogReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESGDialogueCatalogReplay::RunTest(const FString&)
{
	using namespace ESG;
	FString Path, Body;
	if (!FParse::Value(FCommandLine::Get(), TEXT("ESGNarrativeFixture="), Path))
	{
		AddInfo(TEXT("Skipped external dialogue replay. Supply -ESGNarrativeFixture=<file>."));
		return true;
	}
	TSharedPtr<FJsonObject> Root;
	if (!TestTrue(TEXT("Private replay fixture"), FFileHelper::LoadFileToString(Body,*Path) &&
		Decode(Body,Root) && Int(*Root,TEXT("version"))==1 && Obj(*Root,TEXT("dialogue")))) return false;
	const auto& Catalog = *Obj(*Root,TEXT("dialogue"));
	const auto& Pages = Arr(Catalog,TEXT("pages"));
	const auto& Libraries = Arr(Catalog,TEXT("libraries"));
	const auto& Captions = Arr(Catalog,TEXT("captions"));
	const auto& Groups = Arr(Catalog,TEXT("groups"));
	if (!TestTrue(TEXT("Entries and both kinds of library content"),!Pages.IsEmpty() && !Libraries.IsEmpty() && !Captions.IsEmpty() && !Groups.IsEmpty())) return false;
	int32 Blocked=0, Drawn=0;
	for (const auto& V : Arr(Catalog,TEXT("refusals")))
	{
		const auto* Refusal=World::AsRow(V);
		if (!Refusal || !Obj(*Refusal,TEXT("when"))) return false;
		auto FailClosed=Parse(TEXT(R"({"session":"check","membership":"host","nodes":{
			"start":{"type":"start","next":"test"},"test":{"type":"check","no":"exit","tests":[{"priority":1,"to":"exit"}]},
			"exit":{"type":"end"}}})"));
		auto& Check=Ensure(Ensure(*FailClosed,TEXT("nodes")),TEXT("test"));
		Arr(Check,TEXT("tests"))[0]->AsObject()->SetField(TEXT("when"),Refusal->TryGetField(TEXT("when")));
		FESGContext C;
		C.Issuer=TEXT("alice");
		if (!TestTrue(TEXT("Unresolved catalog references never select fallback"),
			!C.Run(TEXT("dialogue_start"),*FailClosed) && C.Error==TEXT("unknown"))) return false;
		++Blocked;
	}
	// Draw every tagged and fallback group independently, including review-only
	// rows. This qualifies their text and shuffle without binding unused dialogue.
	for (const auto& V : Groups)
	{
		const auto* Group=World::AsRow(V);
		if (!Group || !Obj(*Group,TEXT("texts")) || Arr(*Group,TEXT("variants")).IsEmpty()) return false;
		auto Line=Clone(*Group);
		Line->SetNumberField(TEXT("seed"),Drawn+1);
		FESGContext C;
		C.Issuer=TEXT("alice");
		const int32 Length=Arr(*Line,TEXT("variants")).Num();
		TSet<FString> Picks;
		FString Last;
		for (int32 I=0; I<=Length; ++I)
		{
			if (I==Length) C.Root=Parse(Json(*C.Root));
			Line->SetStringField(TEXT("occurrence"),TEXT("sample_")+LexToString(I));
			if (!TestTrue(TEXT("Stage variant"),C.Run(TEXT("dialogue_say_line"),*Line))) return false;
			const FString Key=Str(*C.Output,TEXT("text"));
			const auto* Texts=Obj(*Obj(*Group,TEXT("texts")),Key);
			if (!TestTrue(TEXT("Each English caption comes from its group"),Texts && Str(*Texts,TEXT("en"))==Str(*C.Output,TEXT("localized")))) return false;
			if (I<Length) Picks.Add(Key);
			if (Length>1 && !TestTrue(TEXT("No repeat across a refill after reload"),Key!=Last)) return false;
			Last=Key;
		}
		if (!TestEqual(TEXT("All alternatives before refill"),Picks.Num(),Length)) return false;
		Drawn+=Length;
	}
	AddInfo(FString::Printf(TEXT("%d variants in %d groups including review-only rows, %d unresolved routes blocked."),Drawn,Groups.Num(),Blocked));
	Tests::FSQLFixture DB(*this);
	if (!DB.Open()) return false;
	int32 Cases=0, Calls=0, Lines=0, Menus=0, Services=0, Interrupts=0, MaxBytes=0;
	int64 MaxSteps=0;
	double MaxRestore=0.;
	FESGRequest R;
	R.Issuer=TEXT("alice");
	R.bTrace=true;
	auto Send = [&](const FJsonObject& Input, const TCHAR* User=TEXT("alice"))
	{
		R.Issuer=User;
		R.Request=TEXT("call_")+LexToString(++Calls);
		R.Input=Json(Input);
		const auto Result=DB.Run(R);
		TestTrue(R.Scope+TEXT(" ")+R.Request+TEXT(" ")+Str(Input,TEXT("do"))+TEXT(" ")+Result.Reason,Result.bTerminal && Result.bAccepted);
		MaxSteps=FMath::Max(MaxSteps, Result.Cost.ReadSteps+Result.Cost.WriteSteps);
		return Parse(Result.Output);
	};
	const auto View=Parse(TEXT(R"({"do":"dialogue_view","session":"talk","membership":"host"})"));
	const auto Observer=Parse(TEXT(R"({"do":"dialogue_join","session":"talk","membership":"visitor"})"));
	for (const auto& V : Pages)
	{
		const auto* Page=World::AsRow(V);
		if (!Page || !Obj(*Page,TEXT("open")) || !Obj(*Page,TEXT("facts")) || Arr(*Page,TEXT("traces")).IsEmpty()) return false;
		for (const auto& Route : Arr(*Page,TEXT("traces")))
		{
			const auto* Trace=World::AsRow(Route);
			if (!Trace || Arr(*Trace,TEXT("steps")).IsEmpty()) return false;
			R.Scope=TEXT("page_")+LexToString(++Cases);
			TArray<TSharedPtr<FJsonValue>> Actions;
			for (const auto& Fact : Obj(*Page,TEXT("facts"))->Values)
			{
				auto Write=MakeShared<FJsonObject>();
				Write->SetStringField(TEXT("do"),TEXT("rule_fact"));
				Write->SetStringField(TEXT("key"),Fact.Key);
				Write->SetField(TEXT("value"),Fact.Value);
				Actions.Add(MakeShared<FJsonValueObject>(Write));
			}
			Actions.Add(Page->TryGetField(TEXT("open")));
			FJsonObject Begin;
			Begin.SetArrayField(TEXT("do"),Actions);
			auto Current=Send(Begin);
			bool Reloaded=false;
			for (const auto& Event : Arr(*Trace,TEXT("steps")))
			{
				const auto* Expected=World::AsRow(Event);
				if (!Expected || !Current->HasField(TEXT("step"))) return false;
				auto Command=Clone(*View);
				for (const auto* Field : {TEXT("step"),TEXT("offer"),TEXT("service_revision")})
					Command->SetNumberField(Field,Int(*Current,Field));
				// The host speaks for the talk, not for a seat in it.
				auto HostMove=Clone(*Command);
				HostMove->RemoveField(TEXT("membership"));
				if (Expected->HasField(TEXT("operation")))
				{
					if (!TestEqual(TEXT("Host handoff"),Str(*Current,TEXT("phase")),FString(TEXT("service")))) return false;
					auto Resume=Clone(*HostMove);
					Resume->SetStringField(TEXT("do"),TEXT("dialogue_resume"));
					Resume->SetStringField(TEXT("service"),TEXT("adapter"));
					Resume->SetStringField(TEXT("operation"),Str(*Expected,TEXT("operation")));
					Resume->SetStringField(TEXT("receipt"),TEXT("ack"));
					Send(*Resume);
					if (!DB.Reopen()) return false;
					const auto Again=DB.Run(R);
					TestTrue(TEXT("Service receipt survives disconnect"),Again.bAccepted && Again.bReplay);
					TestEqual(TEXT("Settled before advancing"),Str(*Send(*View),TEXT("phase")),FString(TEXT("settled")));
					++Services;
				}
				else
				{
					if (!TestEqual(TEXT("Await response"),Str(*Current,TEXT("phase")),FString(TEXT("waiting")))) return false;
					if (!Reloaded)
					{
						const auto Before=FPlatformTime::Seconds();
						if (!DB.Reopen()) return false;
						auto Restore=Clone(*HostMove);
						Restore->SetStringField(TEXT("do"),TEXT("dialogue_restore"));
						Send(*Restore);
						auto Rejoined=Send(*Observer,TEXT("guest"));
						TestTrue(TEXT("Observer rejoins with no authority"),Arr(*Rejoined,TEXT("options")).IsEmpty() &&
							Str(*Rejoined,TEXT("text"))==Str(*Current,TEXT("text")) && !Rejoined->HasField(TEXT("nodes")));
						const auto Reopened=Send(*View);
						if (!TestEqual(TEXT("Position and words survive recovery"),Json(*Reopened),Json(*Current))) return false;
						MaxRestore=FMath::Max(MaxRestore,(FPlatformTime::Seconds()-Before)*1000.);
						Reloaded=true;
					}
					const FString Caption=Str(*Current,TEXT("text"));
					const auto& Words=Arr(*Expected,TEXT("texts"));
					if (!TestTrue(TEXT("Source text group"),Words.IsEmpty() ? Caption.IsEmpty() :
						Words.ContainsByPredicate([&](const auto& Entry){ return Entry->AsString()==Caption; }) &&
						!Str(*Current,TEXT("localized")).IsEmpty())) return false;
					auto Visit=Parse(TEXT(R"({"do":"dialogue_visited","session":"talk"})"));
					Visit->SetStringField(TEXT("node"),Str(*Expected,TEXT("node")));
					TestEqual(TEXT("Expected source node reached once"), Int(*Send(*Visit),TEXT("count")),int64(1));
					// A locked button is on the screen with its reason, but it is no way out.
					auto Menu=Arr(*Current,TEXT("options"));
					Menu.RemoveAll([](const auto& Option){ return Option->AsObject()->HasField(TEXT("locked")); });
					const auto& Options=Arr(*Expected,TEXT("options"));
					if (!TestEqual(TEXT("Visible source button count"),Menu.Num(),Options.Num())) return false;
					for (int32 J=0; J<Menu.Num(); ++J)
						if (!TestEqual(TEXT("Source button order"),Str(*Menu[J]->AsObject(),TEXT("edge")),Options[J]->AsString())) return false;
					if (Menu.Num()) ++Menus;
					if (Expected->HasField(TEXT("interrupt"))) ++Interrupts;
					++Lines;
					MaxBytes=FMath::Max(MaxBytes,FTCHARToUTF8(*Json(*Current)).Length());
				}
				Command->SetStringField(TEXT("do"),Expected->HasField(TEXT("choose")) ? TEXT("dialogue_choose") : TEXT("dialogue_continue"));
				if (Expected->HasField(TEXT("choose"))) Command->SetStringField(TEXT("edge"),Str(*Expected,TEXT("choose")));
				Current=Send(*Command);
			}
			if (!TestTrue(TEXT("Exact source exit"),Str(*Current,TEXT("phase"))==TEXT("closed") &&
				Str(*Current,TEXT("outcome"))==Str(*Trace,TEXT("end")))) return false;
		}
	}
	TSet<FString> Seen;
	for (const auto& V : Captions)
	{
		const auto* Caption=World::AsRow(V);
		if (!Caption || !Id(Str(*Caption,TEXT("occurrence")))) return false;
		const auto Occurrence=Str(*Caption,TEXT("occurrence"));
		FESGContext C;
		C.Issuer=TEXT("alice");
		C.Scope=TEXT("lines");
		if (!TestTrue(TEXT("Resolve bound line"),C.Run(TEXT("dialogue_say_line"),*Caption))) return false;
		const FString Key=Str(*C.Output,TEXT("text"));
		if (!TestTrue(TEXT("Deliver line"),C.Run(TEXT("dialogue_deliver"),*Caption))) return false;
		const auto Spoken=Str(*C.Output,TEXT("localized"));
		C.Root=Parse(Json(*C.Root));
		if (!TestTrue(TEXT("Same line after serialization"),C.Run(TEXT("dialogue_replay"),*Caption) &&
			Str(*C.Output,TEXT("text"))==Key && !Spoken.IsEmpty() && Str(*C.Output,TEXT("localized"))==Spoken)) return false;
		for (const auto& Library : Libraries)
			if (Occurrence.StartsWith(Library->AsString()+TEXT("_"))) Seen.Add(Library->AsString());
	}
	TestEqual(TEXT("All line libraries exercised"),Seen.Num(),Libraries.Num());
	AddInfo(FString::Printf(TEXT("Dialogue %s. %d entries, %d traces, %d lines, %d menus, %d interrupts, %d service replies, %d ambient, %d libraries, %lld source diagnostics. Peak view %d bytes, SQL steps %lld, reopen and rejoin %.2f ms."),
		*Str(*Root,TEXT("digest")),Pages.Num(),Cases,Lines,Menus,Interrupts,Services,Captions.Num(),Seen.Num(),
		Int(Catalog,TEXT("diagnostics")),MaxBytes,MaxSteps,MaxRestore));
	return true;
}
#endif
