// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGScenarioFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "ESGContentFixture.h"
#include "ESGSQLFixture.h"
#include "ESGStorage.h"
#include "ESGWorldFacts.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace ESG { FString NextAlarm(const FJsonObject& Root, int64 Now, const TSet<FString>& Waiting, FString& Plan); }
namespace ESG::Tests
{
	using FValue = TSharedPtr<FJsonValue>;

	struct FAnswer
	{
		bool bAccepted = false, bReplay = false, bTerminal = false;
		FString Reason, Output, Events;
		int32 Step = 0;
		bool Same(const FAnswer& O, bool bEvents = true) const
		{
			return bAccepted == O.bAccepted && Reason.Equals(O.Reason, ESearchCase::CaseSensitive) && Step == O.Step &&
				Output.Equals(O.Output, ESearchCase::CaseSensitive) && (!bEvents || Events.Equals(O.Events, ESearchCase::CaseSensitive));
		}
		FString Text() const { return FString::Printf(TEXT("%s reason=%s step=%d out=%s events=%s"), bAccepted ? TEXT("ok") : TEXT("refused"), *Reason, Step, *Output, *Events); }
	};
	static FAnswer From(const FESGResult& R)
	{
		FAnswer A;
		A.bAccepted = R.bAccepted; A.Reason = R.Reason; A.Step = R.Step; A.Output = R.Output; A.bReplay = R.bReplay; A.bTerminal = R.bTerminal;
		for (const auto& E : R.Events) A.Events += Json(*E->AsObject()) + TEXT("\n");
		return A;
	}
	static bool Subset(const FValue& Want, const FValue& Got, FString Path, FString& Why)
	{
		if (!Got) { Why = Path + TEXT(" missing"); return false; }
		if (Want->Type == EJson::Null) return Got->Type == EJson::Null;
		if (Want->Type != Got->Type) { Why = Path + TEXT(" type"); return false; }
		if (Want->Type == EJson::Object)
		{
			for (const auto& P : Want->AsObject()->Values)
				if (!Subset(P.Value, Got->AsObject()->TryGetField(P.Key), Path + TEXT(".") + P.Key, Why)) return false;
			return true;
		}
		if (Want->Type == EJson::Array)
		{
			const auto& A = Want->AsArray(); const auto& B = Got->AsArray();
			if (A.Num() != B.Num()) { Why = Path + FString::Printf(TEXT(" length %d vs %d"), B.Num(), A.Num()); return false; }
			for (int32 I = 0; I < A.Num(); ++I) if (!Subset(A[I], B[I], Path + FString::Printf(TEXT("[%d]"), I), Why)) return false;
			return true;
		}
		if (Want->Type == EJson::Number ? !FMath::IsNearlyEqual(Want->AsNumber(), Got->AsNumber(), 1e-9) : !ESG::Same(*Want, *Got))
		{
			Why = Path + TEXT(" is ") + Got->AsString() + TEXT(" not ") + Want->AsString();
			return false;
		}
		return true;
	}
	static void Diff(const FValue& A, const FValue& B, const FString& Path, TArray<FString>& Out)
	{
		if (Out.Num() > 40) return;
		if (!A || !B) { if (A != B) Out.Add(Path + (A ? TEXT(" only in memory") : TEXT(" only in database"))); return; }
		if (A->Type != B->Type) { Out.Add(Path + TEXT(" type differs")); return; }
		if (A->Type == EJson::Object)
		{
			TSet<FString> Keys;
			for (const auto& P : A->AsObject()->Values) Keys.Add(P.Key);
			for (const auto& P : B->AsObject()->Values) Keys.Add(P.Key);
			for (const auto& K : Keys) Diff(A->AsObject()->TryGetField(K), B->AsObject()->TryGetField(K), Path + TEXT(".") + K, Out);
		}
		else if (A->Type == EJson::Array)
		{
			if (A->AsArray().Num() != B->AsArray().Num()) { Out.Add(Path + TEXT(" length differs")); return; }
			for (int32 I = 0; I < A->AsArray().Num(); ++I) Diff(A->AsArray()[I], B->AsArray()[I], Path + FString::Printf(TEXT("[%d]"), I), Out);
		}
		else if (!ESG::Same(*A, *B)) Out.Add(Path + TEXT(" ") + A->AsString() + TEXT(" vs ") + B->AsString());
	}


	void FScenarioPlayer::Play(const FJsonObject& Doc)
	{
		const FString Scope = Str(Doc, TEXT("scope"), TEXT("test_world"));
		const auto& Steps = Arr(Doc, TEXT("steps"));
		const bool bWorld = Doc.HasField(TEXT("world")), bNoSql = Bool(Doc, TEXT("memory_only"));
		// The same draws in every way of playing it and in every run.
		TGuardValue<uint32> Seed(Storage::TestSeed(), uint32(Int(Doc, TEXT("seed"), 7)));
		TSharedRef<FJsonObject> Live = MakeShared<FJsonObject>(), Cold = MakeShared<FJsonObject>();
		Tests::FContentFile Content(Test);
		Tests::FSQLFixture Sql(Test);
		const FString File = Str(Doc, TEXT("content"));
		if (!File.IsEmpty() && (bNoSql || !Content.Take(ContentAt(File)))) { Problem(TEXT("no such content")); return; }
		if (!File.IsEmpty()) Sql.Profile.CatalogPath = Content.Path;
		if (!bNoSql && !Sql.Open()) { Problem(TEXT("database did not open")); return; }
		// The definitions of the file reach the world as in a game. The plays in memory go on from there.
		auto Install = [&](FJsonObject& Row)
		{
			FString Stalled;
			auto Report = MakeShared<FJsonObject>();
			if (!OpenScope(Sql, Scope, *Report, Stalled) || !Stalled.IsEmpty()) Problem(TEXT("the world did not open: ") + Stalled);
			Live = RowsOf(Sql, Scope);
			Cold = Clone(*Live);
			Row.SetObjectField(TEXT("report"), Report);
			return Report;
		};
		if (!File.IsEmpty()) Install(*MakeShared<FJsonObject>());
		TSharedRef<FJsonObject> World = Obj(Doc, TEXT("world")) ? Clone(*Obj(Doc, TEXT("world"))) : MakeShared<FJsonObject>();
		auto Bind = [&]()
		{
			if (bNoSql) return;
			for (const auto& P : World->Values)
				UESGWorldFacts::Register(Sql.Db.ToSharedRef(), P.Key, Int(*P.Value->AsObject(), TEXT("version"), 1),
					[World, Name = P.Key](const FString&, const FString& Issuer, const FString& Target)
					{
						FESGWorldSample S;
						const auto* Values = Obj(*Obj(*World, Name), TEXT("values"));
						for (const FString& Key : {Issuer + TEXT("/") + Target, Target, Issuer})
							if (Values && Values->HasTypedField<EJson::Number>(Key)) { S.Known = true; S.Value = Num(*Values, Key); break; }
						// Who or what the level finds there, by the same names.
						const auto* Lists = Obj(*Obj(*World, Name), TEXT("found"));
						for (const FString& Key : {Issuer + TEXT("/") + Target, Target, Issuer})
						{
							if (!Lists || !Lists->HasTypedField<EJson::Array>(Key)) continue;
							S.Known = true;
							for (const auto& V : Arr(*Lists, *Key)) S.Found.Add({V->AsString(), 1});
							S.Value = S.Found.Num();
							break;
						}
						return S;
					});
		};
		Bind();
		// The named events happened, or with an empty list nothing did.
		auto Expect = [&](const FJsonObject& In, const TArray<FValue>& Events, int32 I)
		{
			TArray<FString> Happened;
			for (const auto& E : Events) Happened.Add(Str(*E->AsObject(), TEXT("event")));
			const auto& Wanted = Arr(In, TEXT("events"));
			const bool bAll = !Wanted.ContainsByPredicate([&](const FValue& V) { return !Happened.Contains(V->AsString()); });
			if (!bAll || (Wanted.IsEmpty() && Happened.Num())) Problem(FString::Printf(TEXT("step %d has the events [%s]"), I, *FString::Join(Happened, TEXT(" "))));
		};
		// One plan in every way of playing it. All of them must agree.
		auto Run = [&](const FString& Name, const FESGRequest& R, const FJsonObject& Plan, bool bNoPeek, FJsonObject& Row)
		{
			const FString Before = Json(*Live);
			const FAnswer A = From(Evaluate(R, Plan, Live));
			if (!A.bAccepted && !Before.Equals(Json(*Live), ESearchCase::CaseSensitive)) Problem(FString::Printf(TEXT("step %s refused but changed the state"), *Name));
			Cold = Parse(Json(*Cold));
			const FAnswer B = From(Evaluate(R, Plan, Cold));
			Row.SetBoolField(TEXT("ok"), A.bAccepted);
			if (!A.bAccepted) { Row.SetStringField(TEXT("reason"), A.Reason); Row.SetNumberField(TEXT("step"), A.Step); }
			else
			{
				Row.SetObjectField(TEXT("out"), Parse(A.Output));
				TArray<FValue> Names;
				TArray<FString> Each; A.Events.ParseIntoArrayLines(Each);
				for (const auto& E : Each) Names.Add(MakeShared<FJsonValueObject>(Parse(E)));
				if (Names.Num()) Row.SetArrayField(TEXT("events"), Names);
			}
			if (!A.Same(B)) Problem(FString::Printf(TEXT("step %s differs after a save round trip\n  live %s\n  cold %s"), *Name, *A.Text(), *B.Text()));
			FAnswer Final = A;
			if (!bNoSql)
			{
				FAnswer Trial;
				const bool bPeek = !R.bPreview && !bNoPeek;
				if (bPeek)
				{
					FESGRequest P = R; P.bPreview = true; P.Request = R.Request + TEXT("_peek");
					Trial = From(Sql.Run(P));
				}
				const FAnswer D = From(Sql.Run(R));
				Final = D;
				if (bPeek && !Trial.Same(D, false) && !D.bReplay) Problem(FString::Printf(TEXT("step %s preview differs from commit\n  preview %s\n  commit  %s"), *Name, *Trial.Text(), *D.Text()));
				if (!D.bReplay && !bWorld && !A.Same(D)) Problem(FString::Printf(TEXT("step %s differs in the database\n  memory %s\n  sql    %s"), *Name, *A.Text(), *D.Text()));
				if (bWorld || D.bReplay) { Row.SetBoolField(TEXT("ok"), D.bAccepted); Row.SetStringField(TEXT("reason"), D.Reason); Row.SetObjectField(TEXT("out"), Parse(D.Output)); Row.SetBoolField(TEXT("replay"), D.bReplay); }
				if (!R.bPreview && D.bTerminal)
				{
					const FAnswer Again = From(Sql.Run(R));
					if (!Again.bReplay || !Again.Same(D, false) || !Again.Events.IsEmpty()) Problem(FString::Printf(TEXT("step %s replay differs\n  first %s\n  again %s"), *Name, *D.Text(), *Again.Text()));
				}
				if (!Bool(Doc, TEXT("no_reopen")))
				{
					if (!Sql.Reopen()) { Problem(TEXT("reopen failed")); return Final; }
					Bind();
				}
			}
			return Final;
		};
		int64 LastAt = 0;
		// "@answer.quote" is what the step before has answered. A screen would send it back in the same way.
		TSharedPtr<FJsonObject> Said = MakeShared<FJsonObject>();
		TFunction<FValue(const FValue&)> Filled = [&](const FValue& V) -> FValue
		{
			if (V->Type == EJson::Object)
			{
				auto Out = MakeShared<FJsonObject>();
				for (const auto& P : V->AsObject()->Values) Out->SetField(P.Key, Filled(P.Value));
				return MakeShared<FJsonValueObject>(Out);
			}
			if (V->Type == EJson::Array)
			{
				TArray<FValue> Out;
				for (const auto& E : V->AsArray()) Out.Add(Filled(E));
				return MakeShared<FJsonValueArray>(Out);
			}
			FString Field = V->Type == EJson::String ? V->AsString() : FString();
			if (!Field.RemoveFromStart(TEXT("@answer."), ESearchCase::CaseSensitive)) return V;
			TArray<FString> Way;
			Field.ParseIntoArray(Way, TEXT("."));
			FValue Value = MakeShared<FJsonValueObject>(Said);
			for (const FString& Part : Way) Value = Value && Value->Type == EJson::Object ? Value->AsObject()->TryGetField(Part) : nullptr;
			return Value ? Value : V;
		};
		for (int32 I = 0; I < Steps.Num(); ++I)
		{
			const auto& In = *Steps[I]->AsObject();
			// A step without a time happens at the time of the step before it.
			LastAt = Int(In, TEXT("at"), LastAt);
			auto Row = MakeShared<FJsonObject>();
			Row->SetNumberField(TEXT("i"), I);
			// The answer of a step stands before its problems.
			const int32 Place = Lines.AddDefaulted();
			ON_SCOPE_EXIT { Lines[Place] = Json(*Row); };
			if (const auto* Change = Obj(In, TEXT("world")))
			{
				for (const auto& P : Change->Values) World->SetField(P.Key, P.Value);
				continue;
			}
			if (In.HasTypedField<EJson::Array>(TEXT("content")))
			{
				// A designer changes the file, and the host starts the world again.
				TArray<FString> Statements;
				for (const auto& V : Arr(In, TEXT("content"))) Statements.Add(V->AsString());
				Sql.Db->Close();
				if (File.IsEmpty() || !Content.Edit(Statements) || !Sql.Reopen()) { Problem(FString::Printf(TEXT("step %d could not change the content"), I)); return; }
				Bind();
				const auto Report = Install(*Row);
				FString Why;
				if (In.HasField(TEXT("out")) && !Subset(In.TryGetField(TEXT("out")), MakeShared<FJsonValueObject>(Report), TEXT("out"), Why)) Problem(FString::Printf(TEXT("step %d %s in %s"), I, *Why, *Json(*Report)));
				continue;
			}
			if (In.HasField(TEXT("dump")))
			{
				auto Copy = Clone(*Live);
				if (In.HasTypedField<EJson::String>(TEXT("dump"))) Row->SetField(TEXT("state"), Copy->TryGetField(Str(In, TEXT("dump"))));
				else Row->SetObjectField(TEXT("state"), Copy);
				continue;
			}
			if (Bool(In, TEXT("wake")))
			{
				// Everything that happens by itself until now, in the order of the alarm.
				TArray<FValue> Happened;
				TSet<FString> Waiting;
				for (int32 Round = 1;; ++Round)
				{
					FString Due;
					// With facts of a level only the database knows what has happened.
					const FString Feature = NextAlarm(*(bWorld ? RowsOf(Sql, Scope) : Live), LastAt, Waiting, Due);
					if (Feature.IsEmpty()) break;
					if (Round > 512) { Problem(FString::Printf(TEXT("step %d: %s never comes to an end"), I, *Feature)); break; }
					FESGRequest R;
					R.Scope = Scope;
					R.Issuer = TEXT("alarm");
					R.Request = FString::Printf(TEXT("s%d_%d"), I, Round);
					R.Now = LastAt;
					R.Input = Due;
					auto One = MakeShared<FJsonObject>();
					const FAnswer A = Run(FString::Printf(TEXT("%d %s"), I, *Feature), R, *Parse(Due), false, *One);
					Happened.Append(Arr(*One, TEXT("events")));
					if (A.bAccepted) { Waiting.Reset(); continue; }
					if (A.Reason != TEXT("alarm_first")) { Problem(FString::Printf(TEXT("step %d: %s cannot settle its work: %s"), I, *Feature, *A.Text())); break; }
					Waiting.Add(Feature);
				}
				Row->SetArrayField(TEXT("events"), Happened);
				if (In.HasField(TEXT("events"))) Expect(In, Happened, I);
				continue;
			}
			TSharedPtr<FJsonObject> Plan;
			if (const auto* P = Obj(In, TEXT("plan"))) Plan = Clone(*P);
			else if (In.HasField(TEXT("do")))
			{
				Plan = MakeShared<FJsonObject>();
				for (const TCHAR* K : {TEXT("do"), TEXT("when")}) if (auto V = In.TryGetField(K)) Plan->SetField(K, V);
			}
			else if (In.HasField(TEXT("ask")))
			{
				// A condition, optionally through an exact list of approved questions.
				FESGContext C;
				C.Root = Clone(*Live); C.Issuer = Str(In, TEXT("as"), TEXT("alice")); C.Scope = Scope; C.Now = LastAt;
				if (!bNoSql) C.Authority = Sql.Db;
				TArray<FString> Grants;
				for (const auto& G : Arr(In, TEXT("visible"))) Grants.Add(Json(*G->AsObject()));
				if (In.HasField(TEXT("visible"))) C.VisibleQuestions = &Grants;
				FJsonObject Q; Q.SetField(TEXT("when"), In.TryGetField(TEXT("ask")));
				const bool bRan = C.Run(TEXT("rule_evaluate"), Q);
				const FString Answer = bRan ? Str(*C.Output, TEXT("answer")) : TEXT("error:") + C.Error;
				Row->SetStringField(TEXT("answer"), Answer);
				if (In.HasField(TEXT("expect")) && Str(In, TEXT("expect")) != Answer) Problem(FString::Printf(TEXT("step %d expected %s got %s"), I, *Str(In, TEXT("expect")), *Answer));
				continue;
			}
			if (!Plan) { Problem(FString::Printf(TEXT("step %d has no plan"), I)); continue; }
			Plan = Filled(MakeShared<FJsonValueObject>(Plan))->AsObject();
			FESGRequest R;
			R.Scope = Scope;
			R.Issuer = Str(In, TEXT("as"), TEXT("alice"));
			R.Request = Str(In, TEXT("key"), TEXT("s") + LexToString(I));
			R.Now = LastAt;
			R.bPreview = Bool(In, TEXT("preview"));
			R.ExpectedRevision = Int(In, TEXT("revision"), -1);
			R.Input = Json(*Plan);
			if (Bool(In, TEXT("guest"))) R.Resolve = [Plan](const FJsonObject&, const FJsonObject&) { return TSharedPtr<FJsonObject>(Clone(*Plan)); };
			FAnswer Final = Run(LexToString(I), R, *Plan, Bool(In, TEXT("no_peek")), *Row);
			if (!bNoSql && !Sql.Db->IsOpen()) return;
			if (Final.bAccepted) Said = Parse(Final.Output);
			if (In.HasField(TEXT("expect")))
			{
				FString Want = Str(In, TEXT("expect"));
				if (Want == TEXT("ok")) Want.Reset();
				if (Final.bAccepted != Want.IsEmpty() || (!Want.IsEmpty() && Want != TEXT("*") && Final.Reason != Want))
					Problem(FString::Printf(TEXT("step %d expected %s got %s"), I, Want.IsEmpty() ? TEXT("ok") : *Want, *Final.Text()));
			}
			if (In.HasField(TEXT("events")))
			{
				TArray<FString> Each;
				TArray<FValue> Happened;
				Final.Events.ParseIntoArrayLines(Each);
				for (const FString& E : Each) Happened.Add(MakeShared<FJsonValueObject>(Parse(E)));
				Expect(In, Happened, I);
			}
			if (In.HasField(TEXT("out")))
			{
				FString Why;
				if (!Subset(In.TryGetField(TEXT("out")), MakeShared<FJsonValueObject>(Parse(Final.Output)), TEXT("out"), Why)) Problem(FString::Printf(TEXT("step %d %s in %s"), I, *Why, *Final.Output));
			}
		}
		if (!bNoSql && !bWorld)
		{
			TSharedPtr<FJsonObject> Stored;
			FESGRequest R; R.Scope = Scope; R.Issuer = TEXT("zz_probe"); R.Request = TEXT("zz_state"); R.Now = 9007199254740991LL / 1000; R.Input = TEXT("{}"); R.bPreview = true;
			R.Resolve = [&Stored](const FJsonObject&, const FJsonObject& State) { Stored = Clone(State); return TSharedPtr<FJsonObject>(); };
			Sql.Run(R);
			if (Stored)
			{
				TArray<FString> Notes;
				// Noted occurrences live beside the scope in the database.
				if (auto Rules = Live->TryGetField(TEXT("rules")); Rules && Rules->Type == EJson::Object) ESG::Ensure(*Live, TEXT("rules")).RemoveField(TEXT("occurrences"));
				Diff(MakeShared<FJsonValueObject>(Live), MakeShared<FJsonValueObject>(Stored), TEXT("state"), Notes);
				if (Notes.Num()) Problem(TEXT("final state differs: ") + FString::Join(Notes, TEXT("; ")));
			}
		}
	}
}

/** Every scenario file is a test of its own: UnrealExtendedSQLGameplay.Played.<folder>.<file>. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FESGPlayedScenarios, "UnrealExtendedSQLGameplay.Played",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
void FESGPlayedScenarios::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	TArray<FString> Roots;
	if (const auto Plugin = IPluginManager::Get().FindPlugin(TEXT("UnrealExtendedSQLGameplay"))) Roots.Add(Plugin->GetBaseDir() / TEXT("Tests/Scenarios"));
	if (FString Own; FParse::Value(FCommandLine::Get(), TEXT("ESGScenarios="), Own)) Roots.Add(Own);
	for (const FString& Root : Roots)
	{
		TArray<FString> Files;
		IFileManager::Get().FindFilesRecursive(Files, *Root, TEXT("*.json"), true, false);
		Files.Sort();
		for (const FString& File : Files)
		{
			FString Name = File;
			FPaths::MakePathRelativeTo(Name, *(Root / TEXT("")));
			Names.Add(FPaths::ChangeExtension(Name, TEXT("")).Replace(TEXT("/"), TEXT(".")));
			Commands.Add(File);
		}
	}
}
bool FESGPlayedScenarios::RunTest(const FString& File)
{
	FString Text;
	TSharedPtr<FJsonObject> Scenario;
	if (!FFileHelper::LoadFileToString(Text, *File) || !ESG::Decode(Text, Scenario))
	{
		AddError(File + TEXT(" is no readable scenario."));
		return false;
	}
	ESG::Tests::FScenarioPlayer Player(*this);
	Player.Play(*Scenario);
	// Every answer, one line for each step, for whoever writes a case.
	if (FString Folder; FParse::Value(FCommandLine::Get(), TEXT("ESGScenarioLog="), Folder))
		FFileHelper::SaveStringToFile(FString::Join(Player.Lines, TEXT("\n")), *(Folder / FPaths::GetBaseFilename(File) + TEXT(".txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	for (const FString& Problem : Player.Problems) AddError(Problem);
	return Player.Problems.IsEmpty();
}
#endif
