// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLResidentStress.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "Math/RandomStream.h"
#include "Misc/AutomationTest.h"

namespace ESQL::ResidentStress
{
	/** Random tables, keys, cascades and triggers under random commands. SQL itself supplies the expected rows. */
	class FCommittedModel
	{
	public:
		explicit FCommittedModel(int32 InSeed) : Number(InSeed), Random(InSeed) {}

		FString Failure;
		int64 Commands = 0, Refused = 0, Changed = 0, Calls = 0;

		bool Run(int32 Steps)
		{
			if (!Open()) return false;
			for (Step = 0; Step < Steps; ++Step)
				if (!Advance()) return false;
			const bool bExact = CheckBudget();
			Session->Close();
			return bExact;
		}

	private:
		struct FTable
		{
			FString Name, Kind;
			TArray<FString> Columns, Keys, Lists;
			TArray<int32> KeyFields;
			TArray<FString> Extra; // Quoted columns that only an UPDATE fills.
			bool bResident = true, bUnique = false;
			TMap<FString, FRow> Rows; // By identity. Replaced from SQL after every step.
		};
		struct FNet { FString Before, After; };
		struct FObserver
		{
			enum class EKind : uint8 { All, Table, Row, List } Kind = EKind::All;
			int32 Table = INDEX_NONE;
			int32 Field = INDEX_NONE;
			FString Match; // Identity of the watched key or list value.
			int64 Handle = 0;
			int32 CallsThisUpdate = 0;
			TMap<FString, FNet> Net;
		};
		struct FReply { bool bDone = false; bool bSuccess = false; FESQLResult Result; };

		int32 Number, Step = 0;
		FRandomStream Random;
		TArray<FTable> Tables;
		TArray<FString> Schema, Sent;
		TArray<TSharedPtr<FObserver>> Observers;
		TSharedPtr<FESQLSession> Session;
		int64 LastRevision = 0;
		bool bHistory = false;

		int32 Roll(int32 Min, int32 Max) { return Random.RandRange(Min, Max); }
		bool Chance(float P) { return Random.FRand() < P; }
		FString Pick(std::initializer_list<const TCHAR*> Items) { return Items.begin()[Roll(0, int32(Items.size()) - 1)]; }

		bool Fail(const FString& Why)
		{
			if (Failure.IsEmpty())
				Failure = FString::Printf(TEXT("Seed %d step %d: %s\n%s\nCommands: %s"), Number, Step, *Why,
					*FString::Join(Schema, TEXT(";\n")), *FString::Join(Sent, TEXT(" | ")));
			return false;
		}

		FString KeyIdentity(const FRow& Row, const FTable& Table) const
		{
			FString Out;
			for (int32 Field : Table.KeyFields) Out += Identity(Row[Field]);
			return Out;
		}
		static FString PartsIdentity(const FRow& Parts)
		{
			FString Out;
			for (const auto& Part : Parts) Out += Identity(Part);
			return Out;
		}
		static uint64 Mask(const FRow& Before, const FRow& After)
		{
			uint64 Result = 0;
			for (int32 I = 0; I < FMath::Max(Before.Num(), After.Num()); ++I)
				if (!Before.IsValidIndex(I) || !After.IsValidIndex(I) || Exact(Before[I]) != Exact(After[I])) Result |= uint64(1) << FMath::Min(I, 63);
			return Result;
		}

		// ---- Random schemas

		FString Action() { return Pick({TEXT("CASCADE"), TEXT("SET NULL"), TEXT("SET DEFAULT"), TEXT("NO ACTION"), TEXT("RESTRICT")}); }

		void AddTable(int32 Index)
		{
			FTable Table;
			Table.Name = FString::Printf(TEXT("t%d"), Index);
			Table.Kind = Pick({TEXT("int"), TEXT("text"), TEXT("any"), TEXT("real"), TEXT("pair")});
			const FString Collation = Pick({TEXT(""), TEXT(""), TEXT(" COLLATE NOCASE"), TEXT(" COLLATE RTRIM")});
			TArray<FString> Parts;
			FString Rowid = Pick({TEXT(""), TEXT(", WITHOUT ROWID")});
			Table.Keys = {TEXT("id")};
			if (Table.Kind == TEXT("int")) { Parts.Add(TEXT("id INTEGER PRIMARY KEY")); Rowid.Reset(); }
			else if (Table.Kind == TEXT("text")) Parts.Add(TEXT("id TEXT") + Collation + TEXT(" PRIMARY KEY"));
			else if (Table.Kind == TEXT("any")) Parts.Add(TEXT("id ANY PRIMARY KEY"));
			else if (Table.Kind == TEXT("real")) Parts.Add(TEXT("id REAL PRIMARY KEY"));
			else
			{
				Parts.Append({TEXT("a TEXT") + Collation, TEXT("b INTEGER")});
				Table.Keys = {TEXT("b"), TEXT("a")};
			}
			Table.bUnique = Chance(.6f);
			Parts.Add(Table.bUnique ? TEXT("code INTEGER UNIQUE") : TEXT("code INTEGER"));
			Parts.Add(TEXT("v ANY"));
			const int32 Parent = Roll(0, Index);
			if (Chance(.6f) && (Parent == Index ? Table.bUnique : Tables[Parent].bUnique))
				Parts.Add(FString::Printf(TEXT("parent INTEGER%s REFERENCES t%d(code) ON UPDATE %s ON DELETE %s%s"),
					*Pick({TEXT(""), TEXT(" DEFAULT 1")}), Parent, *Action(), *Action(),
					Chance(.7f) ? TEXT(" DEFERRABLE INITIALLY DEFERRED") : TEXT("")));
			else Parts.Add(TEXT("parent INTEGER"));
			const bool bGenerated = Chance(.3f);
			if (bGenerated) Parts.Add(TEXT("g INTEGER AS (code*2) ") + Pick({TEXT("STORED"), TEXT("VIRTUAL")}));
			// Names that need quoting, and more columns than SQLite's 32 bit trigger masks and the 64 bits of a change mask.
			if (Chance(.2f)) Table.Extra.Add(TEXT("\"Odd \"\"n\u00e4me\"\"\""));
			if (Chance(.1f)) for (int32 I = 0; I < 70; ++I) Table.Extra.Add(FString::Printf(TEXT("\"c%d\""), I));
			for (const auto& Column : Table.Extra) Parts.Add(Column + TEXT(" INTEGER"));
			Table.Columns = Table.Kind == TEXT("pair") ? TArray<FString>{TEXT("a"), TEXT("b")} : TArray<FString>{TEXT("id")};
			Table.Columns.Append({TEXT("code"), TEXT("v"), TEXT("parent")});
			if (bGenerated) Table.Columns.Add(TEXT("g"));
			for (const auto& Column : Table.Extra) Table.Columns.Add(Column.Mid(1, Column.Len() - 2).Replace(TEXT("\"\""), TEXT("\"")));
			if (Table.Kind == TEXT("pair")) Parts.Add(TEXT("PRIMARY KEY(b,a)"));
			for (const auto& Key : Table.Keys) Table.KeyFields.Add(Table.Columns.IndexOfByKey(Key));
			Table.bResident = Chance(.8f);
			if (Table.bResident)
				for (const TCHAR* List : {TEXT("code"), TEXT("v"), TEXT("parent")})
					if (Chance(.5f)) Table.Lists.Add(List);
			Schema.Add(FString::Printf(TEXT("CREATE TABLE %s(%s) STRICT%s"), *Table.Name, *FString::Join(Parts, TEXT(", ")), *Rowid));
			Tables.Add(MoveTemp(Table));
		}

		void AddTrigger(int32 Index)
		{
			const auto& On = Tables[Roll(0, Tables.Num() - 1)].Name;
			const auto& To = Tables[Roll(0, Tables.Num() - 1)].Name;
			const FString Event = Pick({TEXT("INSERT"), TEXT("UPDATE"), TEXT("DELETE")});
			const FString Row = Event == TEXT("DELETE") ? TEXT("OLD") : TEXT("NEW");
			FString Body;
			switch (Roll(0, 5))
			{
			case 0: Body = FString::Printf(TEXT("UPDATE %s SET v=coalesce(v,0)+1 WHERE code=%s.code AND typeof(v)='integer'"), *To, *Row); break;
			case 1: Body = FString::Printf(TEXT("DELETE FROM %s WHERE code=%s.code+1"), *To, *Row); break;
			case 2: Body = FString::Printf(TEXT("UPDATE %s SET code=code+10 WHERE code=%s.parent"), *To, *Row); break;
			case 3: Body = FString::Printf(TEXT("UPDATE %s SET parent=NULL WHERE code=%s.code"), *To, *Row); break;
			case 4: Body = TEXT("SELECT RAISE(IGNORE)"); break;
			default: Body = TEXT("SELECT RAISE(") + Pick({TEXT("ROLLBACK"), TEXT("ABORT"), TEXT("FAIL")}) + TEXT(",'no')");
			}
			Schema.Add(FString::Printf(TEXT("CREATE TRIGGER u%d %s %s ON %s WHEN %s.code %% %d=%d BEGIN %s; END"), Index,
				*Pick({TEXT("BEFORE"), TEXT("AFTER")}), *Event, *On, *Row, Roll(2, 5), Roll(0, 1), *Body));
		}

		bool Open()
		{
			const int32 Count = Roll(1, 3);
			for (int32 I = 0; I < Count; ++I) AddTable(I);
			for (int32 I = Chance(.5f) ? Roll(1, 3) : 0; I > 0; --I) AddTrigger(I);
			// Free of cascades and triggers, for the exact budget check at the end.
			FTable Pad;
			Pad.Name = TEXT("pad");
			Pad.Kind = TEXT("int");
			Pad.Columns = {TEXT("id"), TEXT("v")};
			Pad.Keys = {TEXT("id")};
			Pad.KeyFields = {0};
			Schema.Add(TEXT("CREATE TABLE pad(id INTEGER PRIMARY KEY, v ANY) STRICT"));
			Tables.Add(MoveTemp(Pad));

			FESQLProfile Profile;
			Profile.Id = TEXT("model");
			Profile.InitialSchema = FString::Join(Schema, TEXT(";\n"));
			Profile.MaxResidentBytes = 256 * 1024;
			Profile.Limits.MaxRows = 4096;
			Profile.Limits.MaxCommandSteps = 200000;
			Profile.Limits.ReadTimeoutMs = NoClock;
			for (const auto& Table : Tables)
				if (Table.bResident) Profile.Resident.Add({Table.Name, Table.Lists, false});
				else Profile.Tracked.Add(Table.Name);
			const auto Opened = FESQLSession::Open(Profile, Session);
			if (!Opened.IsSuccess()) return Fail(TEXT("Open failed. ") + Opened.Message);
			for (const auto& Table : Tables)
			{
				const auto* Columns = Session->ChangeColumns(Table.Name);
				if (!Columns || *Columns != Table.Columns) return Fail(TEXT("Wrong columns of ") + Table.Name);
			}
			bHistory = Chance(.5f);
			if (bHistory) Session->SetHistoryCapacity(4096);
			AddObserver(FObserver::EKind::All, INDEX_NONE);
			for (int32 I = 0; I < Tables.Num(); ++I) AddObserver(FObserver::EKind::Table, I);
			return Failure.IsEmpty();
		}

		// ---- Random commands

		FString Small() { return Pick({TEXT("NULL"), TEXT("1"), TEXT("2"), TEXT("3"), TEXT("4"), TEXT("5"), TEXT("6")}); }
		FString Any()
		{
			return Pick({TEXT("NULL"), TEXT("0"), TEXT("1"), TEXT("1.0"), TEXT("0.0"), TEXT("-0.0"), TEXT("''"), TEXT("'x'"), TEXT("'X'"), TEXT("'1'"),
				TEXT("x''"), TEXT("x'00'"), TEXT("x'0000'"), TEXT("9007199254740993"), TEXT("9007199254740992.0"), TEXT("1e300")});
		}
		FString TextKey()
		{
			return Pick({TEXT("'a'"), TEXT("'A'"), TEXT("'a '"), TEXT("'b'"), TEXT("'B'"), TEXT("''"), TEXT("'\u00e9'"), TEXT("'\ue000'"), TEXT("'\U0001F600'")});
		}
		FString Key(const FTable& Table, const FString& Column)
		{
			if (Column == TEXT("a") || Table.Kind == TEXT("text")) return TextKey();
			if (Column == TEXT("b")) return FString::FromInt(Roll(1, 3));
			if (Table.Kind == TEXT("int")) return FString::FromInt(Roll(1, 7));
			if (Table.Kind == TEXT("real")) return Pick({TEXT("1"), TEXT("2"), TEXT("0.0"), TEXT("-0.0"), TEXT("1.5"), TEXT("1e300")});
			return Pick({TEXT("1"), TEXT("1.0"), TEXT("2"), TEXT("'1'"), TEXT("'a'"), TEXT("'A'"), TEXT("x'00'"), TEXT("x''"), TEXT("''"), TEXT("2.5"), TEXT("0"), TEXT("-0.0")});
		}

		FString Statement()
		{
			const auto& Table = Tables[Roll(0, Tables.Num() - 2)];
			const TArray<FString> KeyColumns = Table.Kind == TEXT("pair") ? TArray<FString>{TEXT("a"), TEXT("b")} : TArray<FString>{TEXT("id")};
			TArray<FString> Keys, Match;
			for (const auto& Column : KeyColumns)
			{
				Keys.Add(Key(Table, Column));
				Match.Add(Column + TEXT("=") + Keys.Last());
			}
			const FString Where = Chance(.5f) ? FString::Join(Match, TEXT(" AND ")) : Chance(.5f) ? TEXT("code=") + Small() :
				Pick({TEXT("parent=2"), TEXT("parent IS NULL"), TEXT("code>2"), TEXT("1"), TEXT("v IS NULL")});
			const FString Names = FString::Join(KeyColumns, TEXT(",")) + TEXT(",code,v,parent");
			const FString Values = FString::Join(Keys, TEXT(",")) + TEXT(",") + Small() + TEXT(",") + Any() + TEXT(",") + Small();
			const FString Conflict = Pick({TEXT(""), TEXT(""), TEXT(""), TEXT(" OR REPLACE"), TEXT(" OR REPLACE"), TEXT(" OR IGNORE"), TEXT(" OR FAIL"), TEXT(" OR ROLLBACK")});
			const FString& Name = Table.Name;
			const float Kind = Random.FRand();
			if (Kind < .32f) return FString::Printf(TEXT("INSERT%s INTO %s(%s) VALUES(%s)"), *Conflict, *Name, *Names, *Values);
			if (Kind < .38f) return FString::Printf(TEXT("REPLACE INTO %s(%s) VALUES(%s)"), *Name, *Names, *Values);
			if (Kind < .48f)
			{
				const FString Target = Table.bUnique && Chance(.4f) ? TEXT("code") : Table.Kind == TEXT("pair") ? TEXT("b,a") : TEXT("id");
				const FString Do = Chance(.3f) ? FString::Printf(TEXT("UPDATE SET %s=excluded.%s"), *KeyColumns[0], *KeyColumns[0]) :
					Pick({TEXT("NOTHING"), TEXT("UPDATE SET v=excluded.v"), TEXT("UPDATE SET code=excluded.code,parent=excluded.parent")});
				return FString::Printf(TEXT("INSERT INTO %s(%s) VALUES(%s) ON CONFLICT(%s) DO %s"), *Name, *Names, *Values, *Target, *Do);
			}
			if (Kind < .60f)
			{
				const FString& Column = KeyColumns[Roll(0, KeyColumns.Num() - 1)];
				return FString::Printf(TEXT("UPDATE%s %s SET %s=%s WHERE %s"), *Conflict, *Name, *Column, *Key(Table, Column), *Where);
			}
			if (Kind < .88f)
			{
				const FString Set = !Table.Extra.IsEmpty() && Chance(.4f) ? Table.Extra[Roll(0, Table.Extra.Num() - 1)] + TEXT("=") + Small() :
					Chance(.5f) ? TEXT("v=") + Any() : Chance(.5f) ? TEXT("code=") + Small() : Chance(.5f) ? TEXT("parent=") + Small() :
					Pick({TEXT("code=code+1"), TEXT("code=-code"), TEXT("v=v"), TEXT("code=parent,parent=code")});
				return FString::Printf(TEXT("UPDATE%s %s SET %s WHERE %s"), *Conflict, *Name, *Set, *Where);
			}
			return FString::Printf(TEXT("DELETE FROM %s WHERE %s"), *Name, *Where);
		}

		// ---- Observers

		void AddObserver(FObserver::EKind Kind, int32 Index, const FRow& Parts = {}, int32 Field = INDEX_NONE)
		{
			auto Watch = MakeShared<FObserver>();
			Watch->Kind = Kind;
			Watch->Table = Index;
			Watch->Field = Field;
			Watch->Match = PartsIdentity(Parts);
			auto Handler = [this, Raw = &Watch.Get()](int64 Revision, TConstArrayView<FESQLDelta> Changes) { Receive(*Raw, Revision, Changes); };
			const FString Name = Index == INDEX_NONE ? FString() : Tables[Index].Name;
			switch (Kind)
			{
			case FObserver::EKind::All: Watch->Handle = Session->WatchAll(MoveTemp(Handler)); break;
			case FObserver::EKind::Table: Watch->Handle = Session->WatchTable(Name, MoveTemp(Handler)); break;
			case FObserver::EKind::Row: Watch->Handle = Session->WatchRow(Name, FESQLKey(Parts), MoveTemp(Handler)); break;
			case FObserver::EKind::List: Watch->Handle = Session->WatchList(Name, Tables[Index].Columns[Field], Parts[0], MoveTemp(Handler)); break;
			}
			if (!Watch->Handle) Fail(TEXT("Watch refused."));
			Observers.Add(Watch);
		}

		void Receive(FObserver& Watch, int64 Revision, TConstArrayView<FESQLDelta> Changes)
		{
			++Calls;
			if (++Watch.CallsThisUpdate > 1) Fail(TEXT("More than one call in one update."));
			if (Changes.IsEmpty()) Fail(TEXT("Empty batch."));
			if (Revision != Session->GetRevision() || Revision < LastRevision) Fail(TEXT("Wrong revision."));
			TSet<FString> Seen;
			for (const auto& Delta : Changes)
			{
				const int32 Index = Tables.IndexOfByPredicate([&](const FTable& T){ return T.Name == Delta.Table; });
				if (Index == INDEX_NONE || (Watch.Table != INDEX_NONE && Watch.Table != Index)) { Fail(TEXT("Change of another table.")); return; }
				const auto& Table = Tables[Index];
				const bool bList = Watch.Kind == FObserver::EKind::List;
				const FString Id = PartsIdentity(Delta.Key);
				const FString Unique = Table.Name + TEXT("/") + Id;
				if (Seen.Contains(Unique)) Fail(TEXT("Two changes for one key."));
				Seen.Add(Unique);
				const FString Before = Exact(Delta.Before), After = Exact(Delta.After);
				if (Before == After) Fail(FString::Printf(TEXT("Notified without a change of %s."), *Table.Name));
				if (!bList && Delta.Mask != Mask(Delta.Before, Delta.After)) Fail(TEXT("Wrong change mask."));
				for (const FRow* Row : {&Delta.Before, &Delta.After})
					if (!Row->IsEmpty() && KeyIdentity(*Row, Table) != Id) Fail(TEXT("Row and key differ."));
				if (Table.bResident)
				{
					const auto* Row = Session->FindRow(Table.Name, FESQLKey(Delta.Key));
					if (bList ? (!Delta.After.IsEmpty() && !Row) : (Row ? Exact(*Row) : FString()) != After)
						Fail(TEXT("The resident row is not published before its watcher."));
				}
				if (FNet* Net = Watch.Net.Find(Unique))
				{
					if (Net->After != Before) Fail(FString::Printf(TEXT("Broken chain in %s: %s then %s"), *Table.Name, *Net->After, *Before));
					Net->After = After;
				}
				else Watch.Net.Add(Unique, {Before, After});
			}
		}

		// ---- One step

		bool Advance()
		{
			Sent.Reset();
			if (bHistory) Session->ClearHistory();
			// Keep the global and table observers, replace the others.
			while (Observers.Num() > Tables.Num() + 1)
			{
				if (!Session->Unwatch(Observers.Last()->Handle)) return Fail(TEXT("Lost watcher."));
				Observers.Pop();
			}
			for (auto& Watch : Observers) Watch->Net.Reset();
			for (int32 I = Roll(0, 6); I > 0; --I)
			{
				const int32 Index = Roll(0, Tables.Num() - 2);
				const auto& Table = Tables[Index];
				TArray<FRow> Known;
				for (const auto& Pair : Table.Rows) Known.Add(Pair.Value);
				const FRow* Sample = Known.IsEmpty() ? nullptr : &Known[Roll(0, Known.Num() - 1)];
				if (!Sample) continue;
				if (Table.Lists.IsEmpty() || Chance(.5f))
				{
					FRow Parts;
					for (int32 Field : Table.KeyFields) Parts.Add((*Sample)[Field]);
					AddObserver(FObserver::EKind::Row, Index, Parts);
				}
				else
				{
					const int32 Field = Table.Columns.IndexOfByKey(Table.Lists[Roll(0, Table.Lists.Num() - 1)]);
					AddObserver(FObserver::EKind::List, Index, {(*Sample)[Field]}, Field);
				}
			}

			TArray<TSharedPtr<FReply>> Replies;
			TMap<int64, int32> Tickets;
			for (int32 I = Roll(1, 6); I > 0; --I)
			{
				FESQLCommand Work;
				TArray<FString> Text;
				for (int32 J = Roll(1, 4); J > 0; --J)
				{
					Text.Add(Statement());
					Work.Statements.AddDefaulted_GetRef().Sql = Text.Last();
				}
				if (Chance(.1f)) Work.Statements.Last().ExpectedChanges = Roll(0, 3);
				Sent.Add(FString::Join(Text, TEXT("; ")));
				auto Reply = MakeShared<FReply>();
				const int64 Ticket = Session->Write(MoveTemp(Work), [this, Reply](FESQLResult Result)
				{
					if (Reply->bDone) Fail(TEXT("Two answers for one command."));
					Reply->bDone = true;
					Reply->bSuccess = Result.IsSuccess();
				});
				if (!Ticket) return Fail(TEXT("Command refused at submission."));
				Tickets.Add(Ticket, Replies.Add(Reply));
				++Commands;
			}
			// Queued behind the writes, so these rows belong to the revision that the store shows afterwards.
			TArray<TSharedPtr<FReply>> Reads;
			const auto Read = [&](const FString& Sql)
			{
				FESQLStatement Query;
				Query.Sql = Sql;
				auto Reply = MakeShared<FReply>();
				Reads.Add(Reply);
				Session->Read(MoveTemp(Query), [Reply](FESQLResult Result)
				{
					Reply->bDone = true;
					Reply->bSuccess = Result.IsSuccess();
					Reply->Result = MoveTemp(Result);
				});
			};
			for (const auto& Table : Tables) Read(TEXT("SELECT * FROM ") + Table.Name);
			if (Chance(.3f)) FPlatformProcess::SleepNoStats(.0005f);
			const bool bDrained = Pump(*Session, [&]
			{
				for (auto& Watch : Observers) Watch->CallsThisUpdate = 0;
				LastRevision = Session->GetRevision();
			});
			if (!bDrained) return Fail(TEXT("The queue never drained."));
			for (const auto& Reply : Replies)
			{
				if (!Reply->bDone) return Fail(TEXT("Missing answer."));
				Refused += !Reply->bSuccess;
			}

			TArray<TMap<FString, FRow>> Now;
			for (int32 I = 0; I < Tables.Num(); ++I)
			{
				if (!Reads[I]->bSuccess) return Fail(TEXT("Cannot read the expected rows. ") + Reads[I]->Result.Message);
				auto& Rows = Now.AddDefaulted_GetRef();
				for (auto& Row : Reads[I]->Result.Rows)
				{
					const FString Id = KeyIdentity(Row, Tables[I]);
					Rows.Add(Id, MoveTemp(Row));
				}
				if (Rows.Num() != Reads[I]->Result.Rows.Num()) return Fail(TEXT("Two SQL rows with one identity."));
			}
			if (!CheckResidents(Now) || !CheckObservers(Now) || (bHistory && !CheckHistory(Now, Tickets, Replies))) return false;
			for (int32 I = 0; I < Tables.Num(); ++I) Tables[I].Rows = MoveTemp(Now[I]);
			return Failure.IsEmpty();
		}

		bool CheckResidents(const TArray<TMap<FString, FRow>>& Now)
		{
			int64 Bytes = 0;
			for (int32 I = 0; I < Tables.Num(); ++I)
			{
				const auto& Table = Tables[I];
				if (!Table.bResident) continue;
				TArray<FESQLTableImage> Images;
				if (!Session->CaptureResidents({Table.Name}, Images) || Images[0].Rows.Num() != Now[I].Num())
					return Fail(FString::Printf(TEXT("%s holds %d resident rows, SQL returns %d."), *Table.Name, Images.IsEmpty() ? -1 : Images[0].Rows.Num(), Now[I].Num()));
				TArray<TMap<FString, TSet<FString>>> Lists;
				Lists.SetNum(Table.Lists.Num());
				TArray<TMap<FString, FESQLValue>> Values;
				Values.SetNum(Table.Lists.Num());
				for (const auto* State : {&Table.Rows, &Now[I]})
					for (const auto& Pair : *State)
					{
						const FRow& Row = Pair.Value;
						FESQLKey Id;
						for (int32 Field : Table.KeyFields) Id.Parts.Add(Row[Field]);
						const bool bCurrent = State == &Now[I];
						const auto* Stored = Session->FindRow(Table.Name, Id);
						if (bCurrent ? !Stored || Exact(*Stored) != Exact(Row) : Stored && !Now[I].Contains(Pair.Key))
							return Fail(FString::Printf(TEXT("%s: the resident row is %s, SQL returns %s."), *Table.Name,
								Stored ? *Exact(*Stored) : TEXT("absent"), bCurrent ? *Exact(Row) : TEXT("nothing")));
						if (bCurrent) Bytes += ESQLResidentCost(Row, Table.Keys.Num(), Table.Lists.Num());
						for (int32 J = 0; J < Table.Lists.Num(); ++J)
						{
							const auto& Value = Row[Table.Columns.IndexOfByKey(Table.Lists[J])];
							auto& Members = Lists[J].FindOrAdd(Identity(Value));
							Values[J].Add(Identity(Value), Value);
							if (bCurrent) Members.Add(Pair.Key);
						}
					}
				for (int32 J = 0; J < Lists.Num(); ++J)
					for (const auto& Pair : Lists[J])
					{
						TArray<FESQLKey> Keys;
						bool bSame = Session->ListKeys(Table.Name, Table.Lists[J], Values[J][Pair.Key], Keys) && Keys.Num() == Pair.Value.Num();
						for (const auto& Id : Keys) bSame &= Pair.Value.Contains(PartsIdentity(Id.Parts));
						if (!bSame) return Fail(FString::Printf(TEXT("%s: list %s has %d keys, SQL has %d."), *Table.Name, *Table.Lists[J], Keys.Num(), Pair.Value.Num()));
					}
			}
			if (Session->ResidentBytes() != Bytes)
				return Fail(FString::Printf(TEXT("%lld resident bytes are charged for rows that cost %lld."), Session->ResidentBytes(), Bytes));
			return true;
		}

		bool CheckObservers(const TArray<TMap<FString, FRow>>& Now)
		{
			for (const auto& Watch : Observers)
			{
				TMap<FString, FNet> Expected;
				for (int32 I = 0; I < Tables.Num(); ++I)
				{
					if (Watch->Table != INDEX_NONE && Watch->Table != I) continue;
					TSet<FString> Ids;
					for (const auto* State : {&AsConst(Tables[I]).Rows, &Now[I]})
						for (const auto& Pair : *State) Ids.Add(Pair.Key);
					for (const auto& Id : Ids)
					{
						if (Watch->Kind == FObserver::EKind::Row && Id != Watch->Match) continue;
						const auto Side = [&](const TMap<FString, FRow>& State)
						{
							const FRow* Row = State.Find(Id);
							const bool bShown = Row && (Watch->Kind != FObserver::EKind::List || Identity((*Row)[Watch->Field]) == Watch->Match);
							return bShown ? Exact(*Row) : FString();
						};
						FNet Net{Side(Tables[I].Rows), Side(Now[I])};
						if (Net.Before != Net.After) Expected.Add(Tables[I].Name + TEXT("/") + Id, MoveTemp(Net));
					}
				}
				if (Watch->Kind == FObserver::EKind::All) Changed += Expected.Num();
				for (auto It = Watch->Net.CreateIterator(); It; ++It)
					if (It.Value().Before == It.Value().After) It.RemoveCurrent();
				for (const auto& Pair : Expected)
				{
					const FNet* Seen = Watch->Net.Find(Pair.Key);
					if (!Seen || Seen->Before != Pair.Value.Before || Seen->After != Pair.Value.After)
						return Fail(FString::Printf(TEXT("Watcher of kind %d, key %s: expected %s -> %s, received %s -> %s."), int32(Watch->Kind), *Pair.Key,
							*Pair.Value.Before, *Pair.Value.After, Seen ? *Seen->Before : TEXT("nothing"), Seen ? *Seen->After : TEXT("nothing")));
				}
				if (Watch->Net.Num() != Expected.Num()) return Fail(FString::Printf(TEXT("Watcher of kind %d: %d changes instead of %d."),
					int32(Watch->Kind), Watch->Net.Num(), Expected.Num()));
			}
			return true;
		}

		bool CheckHistory(const TArray<TMap<FString, FRow>>& Now, const TMap<int64, int32>& Tickets, const TArray<TSharedPtr<FReply>>& Replies)
		{
			TArray<TMap<FString, FString>> State;
			for (const auto& Table : Tables)
			{
				auto& Rows = State.AddDefaulted_GetRef();
				for (const auto& Pair : Table.Rows) Rows.Add(Pair.Key, Exact(Pair.Value));
			}
			const auto Log = Session->GetHistory(4096);
			for (int32 I = Log.Num() - 1; I >= 0; --I)
			{
				const auto& Change = Log[I].Change;
				const int32 Index = Tables.IndexOfByPredicate([&](const FTable& T){ return T.Name == Change.Table; });
				const int32* Ticket = Tickets.Find(Log[I].Ticket);
				if (Index == INDEX_NONE || !Ticket || !Replies[*Ticket]->bSuccess) return Fail(TEXT("History of an unknown or refused command."));
				const FString Id = PartsIdentity(Change.Key.Parts), Before = Exact(Change.Before), After = Exact(Change.After);
				if (State[Index].FindRef(Id) != Before) return Fail(FString::Printf(TEXT("History of %s starts at %s instead of %s."),
					*Change.Table, *Before, *State[Index].FindRef(Id)));
				if (After.IsEmpty()) State[Index].Remove(Id);
				else State[Index].Add(Id, After);
			}
			for (int32 I = 0; I < Tables.Num(); ++I)
			{
				bool bSame = State[I].Num() == Now[I].Num();
				for (const auto& Pair : Now[I]) bSame &= State[I].FindRef(Pair.Key) == Exact(Pair.Value);
				if (!bSame) return Fail(TEXT("Replayed history differs from the table ") + Tables[I].Name);
			}
			return true;
		}

		// The worker charges the budget on its own count. A drift would let the store outgrow it or refuse good writes.
		bool CheckBudget()
		{
			const int64 Budget = 256 * 1024;
			const auto Cost = [](int32 Size){ return ESQLResidentCost({Int(1), FESQLValue::Blob(TArray<uint8>())}, 1, 0) + 2LL * Size; };
			const int32 Fits = int32((Budget - Session->ResidentBytes() - Cost(0)) / 2);
			for (const int32 Size : {Fits + 1, Fits})
			{
				Sent = {FString::Printf(TEXT("INSERT INTO pad VALUES(1,zeroblob(%d))"), Size)};
				bool bStored = false;
				Session->Write(Command({Sent[0]}), [&](FESQLResult Result){ bStored = Result.IsSuccess(); });
				if (!Pump(*Session)) return Fail(TEXT("The queue never drained."));
				if (bStored != (Size == Fits)) return Fail(FString::Printf(TEXT("A row of %lld bytes was %s with %lld of %lld bytes in use."), Cost(Size),
					bStored ? TEXT("accepted") : TEXT("refused"), Session->ResidentBytes(), Budget));
			}
			return Session->ResidentBytes() <= Budget || Fail(TEXT("Over budget."));
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressCommittedModelTest, "UnrealExtendedSQL.Stress.Resident.CommittedModel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressCommittedModelTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	int64 Commands = 0, Refused = 0, Changed = 0, Calls = 0;
	const int32 First = Seed(), Worlds = 150 * Scale();
	for (int32 I = 0; I < Worlds; ++I)
	{
		FCommittedModel Model(First + I);
		const bool bPassed = Model.Run(24);
		Commands += Model.Commands;
		Refused += Model.Refused;
		Changed += Model.Changed;
		Calls += Model.Calls;
		if (!bPassed)
		{
			AddError(Model.Failure);
			return false;
		}
	}
	AddInfo(FString::Printf(TEXT("%d worlds from seed %d: %lld commands, %lld refused, %lld net row changes, %lld watcher calls"),
		Worlds, First, Commands, Refused, Changed, Calls));
	return TestTrue(TEXT("The model exercised commits, refusals and watchers"), Changed > Commands / 4 && Refused > Commands / 20 && Calls > Changed / 4);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FESQLStressSelfCascadeTest, "UnrealExtendedSQL.Stress.Resident.CascadeToSelf",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::CommandletContext | EAutomationTestFlags::ProductFilter)

bool FESQLStressSelfCascadeTest::RunTest(const FString&)
{
	using namespace ESQL::ResidentStress;
	// A crew leader leads itself. SQLite runs the cascade before it fires any AFTER trigger of the renaming statement.
	FESQLProfile Profile;
	Profile.Id = TEXT("cascade");
	Profile.InitialSchema = TEXT("CREATE TABLE pilot(id INTEGER PRIMARY KEY, tag INTEGER UNIQUE, leader INTEGER NOT NULL REFERENCES pilot(tag)")
		TEXT(" ON UPDATE CASCADE DEFERRABLE INITIALLY DEFERRED) STRICT;")
		TEXT("CREATE TABLE crew(id INTEGER PRIMARY KEY, lead INTEGER NOT NULL REFERENCES crew(id) ON UPDATE CASCADE) STRICT;")
		TEXT("INSERT INTO pilot VALUES(1,10,10); INSERT INTO crew VALUES(1,1);");
	Profile.Resident = {{TEXT("pilot"), {TEXT("tag")}, false}, {TEXT("crew"), {}, false}};
	const int64 CrewCost = ESQLResidentCost({Int(1), Int(1)}, 1, 0);
	Profile.MaxResidentBytes = 2 * ESQLResidentCost({Int(1), Int(1), Int(1)}, 1, 1) + 2 * CrewCost;
	TSharedPtr<FESQLSession> Session;
	if (!TestTrue(TEXT("Open crews"), FESQLSession::Open(Profile, Session).IsSuccess())) return false;
	const auto Write = [&](std::initializer_list<FString> Statements)
	{
		bool bCommitted = false;
		Session->Write(Command(Statements), [&](FESQLResult Result){ bCommitted = Result.IsSuccess(); });
		return Pump(*Session) && bCommitted;
	};
	const auto Pilot = [&]() { const auto* Row = Session->FindRow(TEXT("pilot"), IntKey(1)); return Row ? Exact(*Row) : FString(); };

	FString Seen;
	bool bLeft = false, bEntered = false;
	Session->WatchRow(TEXT("pilot"), IntKey(1), [&](int64, TConstArrayView<FESQLDelta> Changes)
	{
		Seen = Exact(Changes[0].Before) + TEXT(" -> ") + Exact(Changes[0].After) + FString::Printf(TEXT(" mask %llu"), Changes[0].Mask);
	});
	Session->WatchList(TEXT("pilot"), TEXT("tag"), Int(10), [&](int64, TConstArrayView<FESQLDelta> Changes) { bLeft = Changes[0].After.IsEmpty(); });
	Session->WatchList(TEXT("pilot"), TEXT("tag"), Int(20), [&](int64, TConstArrayView<FESQLDelta> Changes) { bEntered = Changes[0].Before.IsEmpty(); });
	TestTrue(TEXT("Rename a leader"), Write({TEXT("UPDATE pilot SET tag=20 WHERE id=1")}));
	TestEqual(TEXT("The change starts at the committed row and names both columns"), Seen, FString(TEXT("i1;i10;i10; -> i1;i20;i20; mask 6")));
	TestTrue(TEXT("The row leaves the list of its old tag and enters the list of the new one"), bLeft && bEntered);

	// The final row equals the state between the rename and its cascade. It is still a change of the committed row.
	TestTrue(TEXT("Hand the tag over"), Write({TEXT("UPDATE pilot SET tag=30 WHERE id=1"),
		TEXT("INSERT INTO pilot VALUES(2,20,20)"), TEXT("UPDATE pilot SET leader=20 WHERE id=1")}));
	TestEqual(TEXT("The resident row follows SQL"), Pilot(), FString(TEXT("i1;i30;i20;")));

	// Every rename must leave the worker's count at the same value, or the budget stops meaning anything.
	for (int32 I = 1; I <= 16; ++I)
		if (!TestTrue(TEXT("Rename a crew"), Write({FString::Printf(TEXT("UPDATE crew SET id=%d WHERE id=%d"), I + 1, I)}))) return false;
	TestTrue(TEXT("One more crew fits"), Write({TEXT("INSERT INTO crew VALUES(100,100)")}));
	TestFalse(TEXT("The next one exceeds the resident budget"), Write({TEXT("INSERT INTO crew VALUES(101,101)")}));
	TestTrue(FString::Printf(TEXT("%lld resident bytes stay within %lld"), Session->ResidentBytes(), Profile.MaxResidentBytes),
		Session->ResidentBytes() <= Profile.MaxResidentBytes);
	Session->Close();
	return !HasAnyErrors();
}

#endif
