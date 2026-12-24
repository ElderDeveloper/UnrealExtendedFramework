// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindow.h"

#include "HAL/FileManager.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SCompoundWidget.h"
#include "Window/ESQLVisibility.h"
#include "Window/ESQLWindowGrid.h"
#include "Window/ESQLWindowStyle.h"
#include "Window/Screens/ESQLScreenInspectorCopies.h"

namespace ESQL::Window
{
namespace
{
	using namespace Play;

	constexpr int32 LiveRows = 200, HistorySize = 1024;

	/** Asks its screen a few times per second whether the game has something new. */
	class SPulse final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SPulse) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&, const FWidget& Content, TFunction<void()> InBeat)
		{
			Beat = MoveTemp(InBeat);
			SetCanTick(true);
			ChildSlot[Content];
		}

		virtual void Tick(const FGeometry&, double Time, float) override
		{
			if (Time < Next) return;
			Next = Time + .25;
			const auto Self = AsShared(); // The beat can redraw the page and drop this widget.
			Beat();
		}

	private:
		TFunction<void()> Beat;
		double Next = 0;
	};

	class FInspectorScreen final : public IScreen
	{
	public:
		explicit FInspectorScreen(FWindow& In) : IScreen(In), Copies(In) {}

		virtual void Opened() override { Find(); LoadTables(); }
		virtual void Reset() override { Copies.Reset(); Picked = INDEX_NONE; }

		virtual FItems Tools() override
		{
			const auto Page = [this](const TCHAR* Act, const TCHAR* Label, const TCHAR* Icon, const TCHAR* Which) { return Btn(Act, Label, Icon, Mode == Which ? TEXT("active") : TEXT("clear")); };
			const FWidget State = Mode == TEXT("diff") ? Tag(TEXT("Read-only"), TEXT("info")) : Mode != TEXT("live") ? Tag(TEXT("Simulated"), TEXT("warn")) : Player() ? Tag(TEXT("Running"), TEXT("ok")) : Tag(TEXT("Not running"));
			FItems Result = {Ic(TEXT("pulse"), TEXT("green")), Text(TEXT("Play In Editor"), TEXT("h3")), State, Grow(), Page(TEXT("pieLive"), TEXT("Live"), TEXT("play"), TEXT("live")),
				Page(TEXT("pieDiff"), TEXT("Compare copies"), TEXT("fork"), TEXT("diff")), Page(TEXT("pieCompare"), TEXT("Recipients"), TEXT("net"), TEXT("recipients")),
				Page(TEXT("pieExample"), TEXT("Late join example"), TEXT("history"), TEXT("example"))};
			if (Mode == TEXT("example"))
				Result.Add(Select(TEXT("bind:pieRole"), {FOption(TEXT("server"), TEXT("Server")), FOption(TEXT("ada"), TEXT("Client 1 · Ada")), FOption(TEXT("bo"), TEXT("Client 2 · Bo"))}, Role, Named(TEXT("Viewer"))));
			return Result;
		}

		virtual FWidget Body() override
		{
			if (Mode == TEXT("example")) return ExamplePage();
			if (Mode == TEXT("recipients")) return RecipientsPage();
			return SNew(SPulse, Mode == TEXT("diff") ? Copies.Page(Player()) : LivePage(), [this] { Beat(); });
		}

		virtual FItems Foot() override
		{
			if (Mode == TEXT("example"))
				return {Small(TEXT("Read-only demonstration")), Grow(), Btn(FString::Printf(TEXT("stage:%d"), (Stage + 1) % 6), Stage == 5 ? TEXT("Restart") : TEXT("Next event"), TEXT("right"))};
			if (Mode == TEXT("recipients")) return {Small(TEXT("Read-only projection · no live network")), Grow(), Btn(TEXT("tab:net"), TEXT("Edit policy"), TEXT("net"))};
			return {W.Live(TEXT("pieNote"), [this] { return Small(Mode == TEXT("diff") ? Copies.Note() : LiveNote()); })};
		}

		virtual FPanel Details() override
		{
			if (Mode == TEXT("diff")) return {TEXT("Comparison details"), Copies.Details()};
			return {TEXT("Session details"), Mode == TEXT("example") ? ExampleDetails() : Mode == TEXT("recipients") ? RecipientsDetails() : LiveDetails()};
		}

		virtual bool Act(const FString& Name, const FString& Key, const FString& Sub) override
		{
			static const TMap<FString, FString> Pages = {{TEXT("pieLive"), TEXT("live")}, {TEXT("pieDiff"), TEXT("diff")}, {TEXT("pieCompare"), TEXT("recipients")}, {TEXT("pieExample"), TEXT("example")}};
			if (const FString* Page = Pages.Find(Name))
			{
				Mode = *Page;
				if (Mode == TEXT("live")) Opened();
				W.Go(TEXT("pie"));
				return true;
			}
			if (W.Tab != TEXT("pie")) return false;
			if (Name == TEXT("stage")) { Stage = FMath::Clamp(FCString::Atoi(*Key), 0, 5); W.Redraw(); }
			else if (Name == TEXT("pieView")) { View = Key; Picked = INDEX_NONE; if (View == TEXT("rows")) LoadRows(); W.Redraw(); }
			else if (Name == TEXT("pieRecord")) Record(Key);
			else if (Name == TEXT("pieTake")) Copies.Capture(Key == TEXT("b"), Player());
			else if (Name == TEXT("pieApply")) AskApply();
			else if (Name == TEXT("pieApplyDraft")) ApplyDraft();
			else if (Name == TEXT("pieApplyFile")) ApplyFile();
			else if (Name == TEXT("row")) Pick(FCString::Atoi(*Key));
			else return Copies.Act(Name, Key);
			return true;
		}

		virtual void OnInput(const FString& Id, const FString& Value) override
		{
			if (Id == TEXT("#pieFind")) { Search = Value; LoadRows(); }
			else if (Id == TEXT("#pieFilter")) { Filter = Value; Picked = INDEX_NONE; W.RedrawPart(TEXT("pieView")); W.RedrawPart(TEXT("pieNote")); }
			else if (Id == TEXT("#pieSql")) Copies.SetSql(Value);
		}

		virtual void OnChange(const FString& Id, const FString& Value) override
		{
			if (Id == TEXT("bind:pieRole")) { Role = Value; W.Redraw(); }
			else if (Id == TEXT("bind:pieSession")) { Current = Value; Forget(); LoadTables(); W.Redraw(); }
			else if (Id == TEXT("bind:pieLiveTable")) { Table = Value; Picked = INDEX_NONE; Rows = FESQLResult(); LoadRows(); W.Redraw(); }
			else if (Id == TEXT("bind:pieTable")) { W.PolicyTable = Value; W.Redraw(); }
		}

		virtual bool OnKey(const FKeyEvent& Event, const FString& Id) override
		{
			if (Id != TEXT("#pieSql") || Event.GetKey() != EKeys::Enter || !Event.IsControlDown()) return false;
			Copies.ReadBoth();
			return true;
		}

	private:
		/** live diff recipients example */
		FString Mode = TEXT("live");
		/** rows changes costs */
		FString View = TEXT("rows");

		// The running game
		TArray<FPlayer> Players;
		FString Current, Table, Search, Filter, Problem;
		/** The tables of the session with the database they are in. */
		TArray<TPair<FString, FString>> Tables;
		FESQLResult Rows;
		/** The session has named its tables. A game that does not update a session never does. */
		bool bListed = false;
		int64 Total = 0, SeenRevision = -2, SeenHistory = -2, SeenGeneration = -1;
		int32 SeenCalls = -1;
		/** Counts the requests, so a late answer to an old one is not shown. */
		uint32 Serial = 0;
		bool bRunning = false;
		int32 Picked = INDEX_NONE;
		/** The game can answer after the window is gone. */
		TSharedRef<bool> Alive = MakeShared<bool>(true);

		FCopies Copies;

		// Late join example
		FString Role = TEXT("ada");
		int32 Stage = 0;

		static FInput Named(const TCHAR* Label) { FInput Options; Options.Label = Label; return Options; }
		const FPlayer* Player() const { return Players.FindByPredicate([this](const FPlayer& Item) { return Item.Id() == Current; }); }
		TSharedPtr<FESQLSession> Session() const
		{
			const auto* Item = Player();
			const auto Pinned = Item ? Item->Session.Pin() : nullptr;
			return Pinned && Pinned->IsOpen() ? Pinned : nullptr;
		}

		// The running game

		void Forget()
		{
			++Serial;
			Table.Reset();
			Tables.Reset();
			bListed = false;
			Problem.Reset();
			Rows = FESQLResult();
			Total = 0;
			Picked = INDEX_NONE;
			SeenRevision = SeenHistory = -2;
			SeenGeneration = SeenCalls = -1;
		}

		/** Looks for sessions. True when the list is not what it was. */
		bool Find()
		{
			const auto Mark = [this] { FString Text = bRunning ? TEXT("+") : TEXT("-"); for (const auto& Item : Players) Text += Item.Id() + Item.Role + TEXT("|"); return Text; };
			const FString Before = Mark();
			const auto Old = Session();
			Players = FindPlayers();
			bRunning = IsGameRunning();
			if (!Player()) Current = Players.IsEmpty() ? FString() : Players[0].Id();
			// A restarted game has a new session under the old name.
			const bool bOther = Session() != Old;
			if (bOther) Forget();
			return bOther || Mark() != Before;
		}

		void Beat()
		{
			if (W.HasModal()) return;
			if (Find())
			{
				LoadTables();
				W.Redraw();
				return;
			}
			const auto Live = Session();
			if (!Live || Mode != TEXT("live")) return;
			const auto& Info = Player()->Info;
			if (Info.Revision != SeenRevision || Info.CatalogGeneration != SeenGeneration)
			{
				SeenRevision = Info.Revision;
				SeenGeneration = Info.CatalogGeneration;
				if (View == TEXT("rows")) LoadRows();
				W.RedrawPart(TEXT("details"));
			}
			int32 Calls = 0;
			for (const auto& Cost : Info.Queries) Calls += Cost.Calls;
			const bool bNew = View == TEXT("costs") ? Calls != SeenCalls : View == TEXT("changes") && Live->GetHistoryVersion() != SeenHistory;
			SeenCalls = Calls;
			SeenHistory = Live->GetHistoryVersion();
			if (!bNew) return;
			W.RedrawPart(TEXT("pieView"));
			W.RedrawPart(TEXT("pieNote"));
		}

		static FString Quote(const FString& Name) { return TEXT("\"") + Name.Replace(TEXT("\""), TEXT("\"\"")) + TEXT("\""); }

		/** Reads in the queue of the game. */
		void Ask(FESQLStatement Statement, TFunction<void(FESQLResult)> Take)
		{
			const auto Live = Session();
			if (!Live) return;
			FESQLPIE::Read(*Live, MoveTemp(Statement), [this, Weak = Alive.ToWeakPtr(), Now = Serial, Take = MoveTemp(Take)](FESQLResult Result)
			{
				if (Weak.IsValid() && Now == Serial) Take(MoveTemp(Result));
			});
		}

		void LoadTables()
		{
			++Serial;
			const auto* Item = Player();
			if (!Item) return;
			const FString Own = TEXT(" WHERE type='table' AND name NOT GLOB 'sqlite_*' AND name NOT GLOB 'esql_*'");
			FESQLStatement Query;
			Query.Sql = TEXT("SELECT 'main',name FROM main.sqlite_schema") + Own;
			if (!Item->Info.Catalog.IsEmpty()) Query.Sql += TEXT(" UNION ALL SELECT 'catalog',name FROM catalog.sqlite_schema") + Own;
			Query.Sql += TEXT(" ORDER BY 1 DESC,2");
			Ask(MoveTemp(Query), [this](FESQLResult Result)
			{
				Problem = Result.IsSuccess() ? FString() : Result.Message;
				bListed = true;
				Tables.Reset();
				for (const auto& Line : Result.Rows) Tables.Add({Line[1].TextValue, Line[0].TextValue});
				if (!Tables.ContainsByPredicate([this](const auto& Known) { return Known.Key == Table; })) Table = Tables.IsEmpty() ? FString() : Tables[0].Key;
				LoadRows();
				if (W.Tab == TEXT("pie")) W.Redraw();
			});
		}

		void LoadRows()
		{
			const auto* Place = Tables.FindByPredicate([this](const auto& Known) { return Known.Key == Table; });
			if (!Place) return;
			++Serial;
			const FString From = TEXT(" FROM ") + Place->Value + TEXT(".") + Quote(Table);
			// The first answer names the columns. Until then the project does, but a replica has columns of its own.
			TArray<FString> Columns = Rows.Columns, Keys;
			const auto* Known = Player()->Info.bReplica ? nullptr : W.Project.Table(Table);
			if (Known)
			{
				if (Columns.IsEmpty()) for (const auto& Column : Known->Columns) Columns.Add(Column.Name);
				for (const FString& Key : Known->Keys) if (Columns.Contains(Key)) Keys.Add(Quote(Key));
			}
			FESQLStatement Query, Count;
			FString Where;
			const FString Wanted = Search.TrimStartAndEnd();
			if (!Wanted.IsEmpty() && !Columns.IsEmpty())
			{
				TArray<FString> Tests;
				for (const FString& Column : Columns) Tests.Add(TEXT("instr(lower(") + Quote(Column) + TEXT("),lower(:find))>0"));
				Where = TEXT(" WHERE ") + FString::Join(Tests, TEXT(" OR "));
				Query.Parameters.Add(TEXT("find"), FESQLValue::Text(Wanted));
				Count.Parameters = Query.Parameters;
			}
			Count.Sql = TEXT("SELECT count(*)") + From + Where;
			Query.Sql = TEXT("SELECT *") + From + Where + (Keys.IsEmpty() ? FString() : TEXT(" ORDER BY ") + FString::Join(Keys, TEXT(","))) + FString::Printf(TEXT(" LIMIT %d"), LiveRows);
			Ask(MoveTemp(Count), [this](FESQLResult Result) { Total = Result.IsSuccess() && Result.Rows.Num() ? Result.Rows[0][0].IntegerValue : 0; });
			Ask(MoveTemp(Query), [this](FESQLResult Result)
			{
				Problem = Result.IsSuccess() ? FString() : Result.Message;
				if (Result.IsSuccess()) Rows = MoveTemp(Result);
				if (!Rows.Rows.IsValidIndex(Picked)) Picked = INDEX_NONE;
				if (W.Tab != TEXT("pie") || Mode != TEXT("live")) return;
				for (const TCHAR* Part : {TEXT("pieView"), TEXT("pieNote"), TEXT("details")}) W.RedrawPart(Part);
			});
		}

		void Record(const FString& What)
		{
			const auto Live = Session();
			if (!Live) return;
			if (What == TEXT("clear")) Live->ClearHistory();
			else Live->SetHistoryCapacity(What == TEXT("on") ? HistorySize : 0);
			Picked = INDEX_NONE;
			W.Redraw();
		}

		TArray<FESQLHistoryEntry> History() const
		{
			const auto Live = Session();
			auto Result = Live ? Live->GetHistory(HistorySize) : TArray<FESQLHistoryEntry>();
			const FString Wanted = Filter.TrimStartAndEnd();
			if (!Wanted.IsEmpty()) Result.RemoveAll([&Wanted](const FESQLHistoryEntry& Entry) { return !Entry.Change.Table.Contains(Wanted) && !Entry.Command.Contains(Wanted); });
			return Result;
		}

		void Pick(int32 Index)
		{
			Picked = Index;
			Copies.Pick(Index);
			W.Redraw();
			if (Style::Below(745)) W.ShowSide(TEXT("right"), true);
		}

		FWidget SessionBar()
		{
			const auto* Item = Player();
			TArray<FOption> Options;
			for (const auto& Known : Players) Options.Add({Known.Id(), Known.Role + TEXT(" · ") + (Known.Info.bReplica ? FString(TEXT("replica")) : Known.Info.Profile)});
			if (Options.IsEmpty()) Options.Add({FString(), bRunning ? TEXT("No SQL session is open") : TEXT("No game is running")});
			FInput Look = Named(TEXT("Session"));
			Look.bDisabled = !Item;
			const auto Tool = [Item](const TCHAR* Act, const TCHAR* Label, const TCHAR* Icon, const TCHAR* Tip) { return Btn(Act, Label, Icon, TEXT(""), Item ? Tip : TEXT("Start a game first"), !Item); };
			return Bar({Row({Text(TEXT("Session"), TEXT("small mute")), Select(TEXT("bind:pieSession"), Options, Current, Look)}),
				Wrap({Tool(TEXT("pieTake:a"), TEXT("Capture A"), TEXT("copy"), TEXT("Freeze a copy of this session as A")), Tool(TEXT("pieTake:b"), TEXT("Capture B"), TEXT("copy"), TEXT("Freeze a copy of this session as B")),
					Tool(TEXT("pieApply"), TEXT("Apply catalog…"), TEXT("right"), TEXT("Replace the catalog of this session while the game runs"))})});
		}

		FWidget LivePage()
		{
			const FWidget Head = Pad(FMargin(18, 14, 18, 10), SessionBar());
			if (!Player())
			{
				FFlex Middle;
				Middle.bColumn = true;
				Middle.Align = EAlign::Center;
				Middle.Justify = EJustify::Center;
				Middle.Gap = 11;
				Middle.Pad = FMargin(25);
				return Col({Head, Grow(Flex({Text(bRunning ? TEXT("The game has no open SQL session") : TEXT("No game is running"), TEXT("h3")),
					SNew(SBox).MaxDesiredWidth(560)[P(bRunning ? TEXT("Open a profile in the game, for example with Open SQL Durable Profile. It appears here at once.") :
						TEXT("Press Play in the Unreal Editor. Every SQL session of the game then appears here with its role, costs, rows and changes."), TEXT("mute"))],
					Wrap({Btn(TEXT("pieDiff"), TEXT("Compare copies"), TEXT("fork"), TEXT("primary")), Btn(TEXT("pieCompare"), TEXT("Recipients"), TEXT("net"), TEXT("")), Btn(TEXT("pieExample"), TEXT("Late join example"), TEXT("history"), TEXT(""))})}, Middle))}, 0);
			}
			const auto Part = [this](const TCHAR* Key, const TCHAR* Label, const TCHAR* Icon) { return Btn(FString(TEXT("pieView:")) + Key, Label, Icon, View == Key ? TEXT("active") : TEXT("clear")); };
			FItems Line = {Seg({Part(TEXT("rows"), TEXT("Rows"), TEXT("table")), Part(TEXT("changes"), TEXT("Changes"), TEXT("history")), Part(TEXT("costs"), TEXT("Costs"), TEXT("pulse"))}), Grow()};
			if (View == TEXT("rows"))
			{
				TArray<FOption> Names;
				for (const auto& Known : Tables) Names.Add({Known.Key, Known.Key + (Known.Value == TEXT("catalog") ? TEXT(" · catalog") : TEXT(""))});
				if (Names.IsEmpty()) Names.Add(FOption(TEXT("")));
				Line.Append({Select(TEXT("bind:pieLiveTable"), Names, Table, Named(TEXT("Table"))), Window::Find(TEXT("#pieFind"), TEXT("Find a value"), Search)});
			}
			else if (View == TEXT("changes"))
			{
				const auto Live = Session();
				const bool bOn = Live && Live->GetHistoryCapacity() > 0;
				Line.Append({Window::Find(TEXT("#pieFilter"), TEXT("Table or command"), Filter), Btn(TEXT("pieRecord:clear"), TEXT("Clear"), TEXT("trash"), TEXT("clear"), {}, !bOn),
					bOn ? Btn(TEXT("pieRecord:off"), TEXT("Stop recording"), TEXT("close"), TEXT("")) : Btn(TEXT("pieRecord:on"), TEXT("Record changes"), TEXT("play"), TEXT("primary"))});
			}
			return Col({Head, Pad(FMargin(18, 0, 18, 10), Row(Line)), Grow(W.Live(TEXT("pieView"), [this] { return LiveView(); }))}, 0);
		}

		FWidget LiveView()
		{
			if (!Player()) return None();
			return View == TEXT("changes") ? ChangesView() : View == TEXT("costs") ? CostsView() : RowsView();
		}

		FGrid NewGrid(const TCHAR* Id, int32 Count) const
		{
			FGrid Data;
			Data.Id = Id;
			Data.Rows = Count;
			Data.bClick = true;
			Data.Selected = [this](int32 Index) { return Index == Picked; };
			Data.Number = [](int32 Index) { return Text(LexToString(Index + 1), TEXT("small mute")); };
			return Data;
		}

		static void AddHead(FGrid& Data, const FString& Name, bool bRight = false)
		{
			FGridColumn Column;
			Column.Id = Name;
			Column.Head = {Text(Name)};
			Column.bRight = bRight;
			Data.Columns.Add(Column);
		}

		FWidget RowsView()
		{
			if (!Problem.IsEmpty()) return Pad(FMargin(18, 0), Notice(Problem, TEXT("warn")));
			if (Rows.Rows.IsEmpty()) return Blank(!bListed ? TEXT("Waiting for the game to answer.") : Table.IsEmpty() ? TEXT("This session has no tables.") : Search.IsEmpty() ? TEXT("This table is empty.") : TEXT("No row holds this text."));
			FGrid Data = NewGrid(TEXT("#pieRows"), Rows.Rows.Num());
			for (int32 I = 0; I < Rows.Columns.Num(); ++I) AddHead(Data, Rows.Columns[I], Rows.Rows[0][I].Type == EESQLType::Integer || Rows.Rows[0][I].Type == EESQLType::Real);
			Data.Cell = [this](int32 Row, int32 Column) -> FWidget
			{
				// A new answer can be shorter than the page that is still on the screen.
				if (!Rows.Rows.IsValidIndex(Row) || !Rows.Rows[Row].IsValidIndex(Column)) return None();
				const auto& Value = Rows.Rows[Row][Column];
				return Text(Short(Value), Value.Type == EESQLType::Null ? TEXT("mute clip") : TEXT("clip"));
			};
			return Grid(Data);
		}

		FWidget ChangesView()
		{
			const auto Live = Session();
			if (!Live || !Live->GetHistoryCapacity()) return Blank(TEXT("Record changes to see every committed row with its old and new values. The values stay in this session."));
			const auto Entries = MakeShared<TArray<FESQLHistoryEntry>>(History());
			if (Entries->IsEmpty()) return Blank(Filter.IsEmpty() ? TEXT("Recording. Nothing has changed yet.") : TEXT("No recorded change matches this text."));
			FGrid Data = NewGrid(TEXT("#pieHistory"), Entries->Num());
			AddHead(Data, TEXT("Revision"), true);
			for (const TCHAR* Name : {TEXT("Change"), TEXT("Table"), TEXT("Key"), TEXT("Values"), TEXT("Command")}) AddHead(Data, Name);
			Data.Cell = [Entries, Weak = Live.ToWeakPtr()](int32 Row, int32 Column) -> FWidget
			{
				const auto& Entry = (*Entries)[Row];
				const auto& Change = Entry.Change;
				if (Column == 0) return Text(LexToString(Entry.Revision));
				if (Column == 1) return ChangeTag(Change.Before.IsEmpty() ? EESQLRowChange::Added : Change.After.IsEmpty() ? EESQLRowChange::Removed : EESQLRowChange::Changed);
				if (Column == 2) return Text(Change.Table);
				if (Column == 5) return Text(FString::Printf(TEXT("%s #%lld"), *Entry.Command, Entry.Ticket).TrimStart(), TEXT("mute"));
				if (Column == 3)
				{
					TArray<FString> Parts;
					for (const auto& Part : Change.Key.Parts) Parts.Add(Short(Part, 64));
					return Text(FString::Join(Parts, TEXT(" / ")), TEXT("clip"));
				}
				const auto Session = Weak.Pin();
				const auto* Columns = Session ? Session->ChangeColumns(Change.Table) : nullptr;
				return Text(Columns ? Story(*Columns, Change.Before, Change.After, {}) : FString(), TEXT("clip"));
			};
			return Grid(Data);
		}

		FWidget CostsView()
		{
			const auto& Queries = Player()->Info.Queries;
			if (Queries.IsEmpty()) return Blank(TEXT("The game has read nothing in the last minute."));
			TArray<TArray<FCell>> Lines;
			for (const auto& Cost : Queries)
				Lines.Add({FCell(Cost.Name), FCell(LexToString(Cost.Calls)), FCell(FString::Printf(TEXT("%.2f ms"), Cost.TotalMs)), FCell(FString::Printf(TEXT("%.2f ms"), Cost.SlowestMs)), FCell(LexToString(Cost.MaxSteps)), FCell(LexToString(Cost.Failures))});
			return Window::Page(TEXT("costs"), {Card({Text(TEXT("Reads by total time"), TEXT("h3"))}, {SimpleGrid({TEXT("Query"), TEXT("Calls"), TEXT("Total"), TEXT("Slowest"), TEXT("Most steps"), TEXT("Failed")}, Lines)})});
		}

		FString LiveNote() const
		{
			const auto Live = Session();
			if (!Live) return TEXT("Nothing is connected");
			if (View == TEXT("costs")) return TEXT("Last minute, up to 1,024 reads");
			if (View == TEXT("changes"))
				return Live->GetHistoryCapacity() ? FString::Printf(TEXT("Recording · %d shown · the newest %d are kept"), History().Num(), Live->GetHistoryCapacity()) : FString(TEXT("Not recording"));
			const int32 Count = Rows.Rows.Num();
			if (Total > Count) return FString::Printf(TEXT("The first %d of %s rows"), Count, *FText::AsNumber(Total).ToString());
			return FString::Printf(TEXT("%d row%s"), Count, Count == 1 ? TEXT("") : TEXT("s"));
		}

		FItems LiveDetails()
		{
			const auto* Item = Player();
			if (!Item) return {Section(TEXT("Connection"), {Field(TEXT("Status"), Tag(bRunning ? TEXT("No session") : TEXT("Not running")))}), Copies.Summary(true)};
			const auto& Info = Item->Info;
			FItems Lines = {Field(TEXT("Role"), Tag(Item->Role, TEXT("info"))), Field(TEXT("Status"), Tag(TEXT("Ready"), TEXT("ok"))), Field(TEXT("Profile"), Small(Info.bReplica ? FString(TEXT("Replica of the host")) : Info.Profile)),
				Field(TEXT("Revision"), Small(LexToString(Info.Revision))), Field(TEXT("Queue"), Small(FString::Printf(TEXT("%d / %d"), Info.Pending, Info.Capacity)))};
			if (!Info.Catalog.IsEmpty()) Lines.Add(Field(TEXT("Catalog"), Small(FPaths::GetCleanFilename(Info.Catalog)), Info.Catalog));
			if (Info.CatalogGeneration) Lines.Add(Field(TEXT("Replaced"), Small(FString::Printf(TEXT("%lld time%s"), Info.CatalogGeneration, Info.CatalogGeneration == 1 ? TEXT("") : TEXT("s")))));
			FItems Result = {Section(TEXT("Connection"), Lines)};
			if (View == TEXT("rows") && Rows.Rows.IsValidIndex(Picked))
			{
				FItems Values;
				const auto& Line = Rows.Rows[Picked];
				for (int32 I = 0; I < Rows.Columns.Num(); ++I) Values.Add(Field(Rows.Columns[I], P(Short(Line[I], 4000), Line[I].Type == EESQLType::Null ? TEXT("small mute") : TEXT("small"))));
				Result.Add(Section(TEXT("Row"), Values));
			}
			if (View == TEXT("changes"))
			{
				const auto Entries = History();
				const auto Live = Session();
				const auto* Columns = Live && Entries.IsValidIndex(Picked) ? Live->ChangeColumns(Entries[Picked].Change.Table) : nullptr;
				if (Columns) Result.Add(Section(TEXT("Row"), {BeforeAfter(*Columns, Entries[Picked].Change.Before, Entries[Picked].Change.After, TEXT("Before"), TEXT("After"))}));
			}
			Result.Add(Copies.Summary(true));
			return Result;
		}

		// A new catalog for the running game

		void AskApply()
		{
			const auto* Item = Player();
			if (!Item) { W.Fail(TEXT("Start a game first.")); return; }
			W.Modal(TEXT("Apply catalog"), {P(FString::Printf(TEXT("Only %s changes, and only until it closes its session. New values reach the game at once. A changed table, column or key needs a restart of the game."), *Item->Role)),
				LinkRow(TEXT("pieApplyDraft"), TEXT("Current draft"), TEXT("db"), TEXT("The catalog with all your unpublished changes")), LinkRow(TEXT("pieApplyFile"), TEXT("Catalog file…"), TEXT("file")), Wrap({Btn(TEXT("dismiss"), TEXT("Cancel"))})});
		}

		void Swap(const FString& Path, const FString& From, TFunction<void()> Done = nullptr)
		{
			const auto Live = Session();
			W.CloseModal();
			if (!Live)
			{
				if (Done) Done();
				W.Fail(TEXT("This session has ended."));
				return;
			}
			FESQLPIE::SwapCatalog(*Live, Path, [this, Weak = Alive.ToWeakPtr(), Who = Player()->Role, From, Done = MoveTemp(Done)](FESQLResult Result)
			{
				if (Done) Done();
				if (!Weak.IsValid()) return;
				if (Result.IsSuccess()) W.Tell(FString::Printf(TEXT("%s now plays with %s."), *Who, *From));
				else W.Fail(Result.Message);
			});
		}

		void ApplyDraft()
		{
			// The session reads the file in its own time, so it is removed after the answer.
			const FString Path = FPaths::ConvertRelativePathToFull(FPaths::CreateTempFilename(FPlatformProcess::UserTempDir(), TEXT("ESQL-Catalog-"), TEXT(".db")));
			if (!W.Call(TEXT("export_file"), Json({{TEXT("what"), TEXT("draft_catalog")}, {TEXT("path"), Path}}))) return;
			Swap(Path, TEXT("the current draft"), [Path] { IFileManager::Get().Delete(*Path, false, true, true); });
		}

		void ApplyFile()
		{
			FString Path;
			if (W.Outside.PickFile(TEXT("Choose a catalog"), FPaths::ProjectContentDir(), TEXT("SQLite (*.db)|*.db"), Path)) Swap(FPaths::ConvertRelativePathToFull(Path), FPaths::GetCleanFilename(Path));
		}

		// Recipients

		/** The rows of the draft as each player would get them. The rules are those of the Replication tab. */
		FWidget RecipientsPage()
		{
			const auto Seen = VisibilityOf(W);
			FString Error;
			if (!Seen->Load(W, Error)) return Window::Page(TEXT("recipients"), {Notice(Error, TEXT("warn"))});
			const FString Name = W.PolicyTable;
			const auto* All = Seen->Rows(Name);
			const int32 Count = All ? All->Rows.Num() : 0;
			TArray<FOption> Options;
			for (const auto& Known : W.Project.Tables) Options.Add(FOption(Known.Name));
			const auto Box = [](const FString& Title, const FWidget& Mark, const TArray<FString>& Lines)
			{
				return Card({Text(Title, TEXT("h3")), Grow(), Mark}, {SNew(SBox).MaxDesiredHeight(285)[Pre(JsonList(Lines), TEXT("json bare"))]});
			};
			FItems Result = {Row({Text(TEXT("Compare delivery"), TEXT("h3")), Select(TEXT("bind:pieTable"), Options, Name, Named(TEXT("Table"))), Grow()}),
				Notice(Seen->IsPublic(Name) ? TEXT("Catalog · all recipients get the same public data.") : TEXT("Current draft · compare the server record with each permitted projection. Hidden values are omitted before the client preview.")),
				Box(TEXT("Server · ") + Name, Tag(FString::Printf(TEXT("%d row%s"), Count, Count == 1 ? TEXT("") : TEXT("s"))), Seen->ServerLines(Name, PreviewRows))};
			for (const auto& Person : Seen->People())
			{
				const FSeen Got = Seen->See(Name, Person);
				if (!Got.Problem.IsEmpty()) { Result.Add(Notice(Person.Title() + TEXT(" · ") + Got.Problem, TEXT("warn"))); continue; }
				TArray<FString> Lines;
				for (int32 I = 0; I < FMath::Min(Got.Rows.Num(), PreviewRows); ++I) Lines.Add(Got.Line(I));
				Result.Add(Box(Person.Title(), Tag(FString::Printf(TEXT("%d / %d rows"), Got.Rows.Num(), Got.Total), Got.Rows.Num() ? TEXT("info") : TEXT("")), Lines));
			}
			return Window::Page(TEXT("recipients ") + Name, Result);
		}

		FItems RecipientsDetails()
		{
			const auto Seen = VisibilityOf(W);
			FString Error;
			if (!Seen->Load(W, Error)) return {};
			const FString Name = W.PolicyTable;
			FItems Lines;
			for (const auto& Person : Seen->People())
			{
				const FSeen Got = Seen->See(Name, Person);
				Lines.Add(Field(Person.Id, Text(Got.Problem.IsEmpty() ? FString::Printf(TEXT("%d row%s"), Got.Rows.Num(), Got.Rows.Num() == 1 ? TEXT("") : TEXT("s")) : FString(TEXT("Broken rule")))));
			}
			Lines.Add(P(TEXT("This comparison uses the active rules. Late join is a separate fixed scenario."), TEXT("mute small")));
			return {Section(TEXT("Visibility"), {Field(TEXT("Source"), Text(TEXT("Draft rows"))), Field(TEXT("Audience"), Text(Seen->Audience(Name))), Field(TEXT("Table"), Text(Name)),
				Btn(TEXT("tab:net"), TEXT("Edit policy"), TEXT("net"), TEXT("primary")), Btn(TEXT("browse:") + Name, TEXT("Browse data"), TEXT("table"), TEXT(""))}), Section(TEXT("Recipients"), Lines)};
		}

		// Late join example

		FWidget ExamplePage()
		{
			static const TCHAR* Stages[] = {TEXT("Join"), TEXT("Partial batch"), TEXT("Commit"), TEXT("Ownership moves"), TEXT("Lost connection"), TEXT("Reconnected")};
			static const TCHAR* Notes[] = {TEXT("Receive a baseline at one consistent revision."), TEXT("Ada is missing part of the transaction. Her replica keeps the last complete values."),
				TEXT("The full transaction is visible. A repeated batch number has no effect."), TEXT("The owner changed. Remove Ada’s record and send the new row to Bo."),
				TEXT("Ada’s connection dropped. Her replica keeps its last complete state, marked as stale."),
				TEXT("Ada resumes from her last applied batch. She sees nine wins. Bo keeps the beacon record and the audit stays on the server.")};
			// The wins of the crew and the beacon record, for the server, Ada and Bo.
			struct FSeen { const TCHAR* Wins; const TCHAR* Beacon; };
			static const FSeen Values[6][3] = {{{TEXT("6"), TEXT("Ada · 2")}, {TEXT("6"), TEXT("2")}, {TEXT("6"), nullptr}}, {{TEXT("7"), TEXT("Ada · 3")}, {TEXT("6"), TEXT("2")}, {TEXT("7"), nullptr}},
				{{TEXT("7"), TEXT("Ada · 3")}, {TEXT("7"), TEXT("3")}, {TEXT("7"), nullptr}}, {{TEXT("7"), TEXT("Bo · 3")}, {TEXT("7"), nullptr}, {TEXT("7"), TEXT("3")}},
				{{TEXT("9"), TEXT("Bo · 3")}, {TEXT("7 · stale"), nullptr}, {TEXT("9"), TEXT("3")}}, {{TEXT("9"), TEXT("Bo · 3")}, {TEXT("9"), nullptr}, {TEXT("9"), TEXT("3")}}};
			const FSeen& Now = Values[Stage][Role == TEXT("server") ? 0 : Role == TEXT("ada") ? 1 : 2];
			FItems Buttons, Lines;
			for (int32 I = 0; I < 6; ++I) Buttons.Add(Btn(FString::Printf(TEXT("stage:%d"), I), FString::Printf(TEXT("%d · %s"), I + 1, Stages[I]), {}, I == Stage ? TEXT("active") : TEXT("")));
			for (int32 I = 0; I <= Stage; ++I) Lines.Add(Row({Text(FString::Printf(TEXT("0%d"), I + 1), TEXT("mono blue")), Clip(P(Notes[I]))}, 10));
			const TArray<TArray<FCell>> Seen = {{FCell(TEXT("crew_state")), FCell(TEXT("orion")), FCell(Now.Wins)}, {FCell(TEXT("progress")), FCell(TEXT("beacon")), FCell(Now.Beacon ? Now.Beacon : TEXT("No visible record"))},
				{FCell(TEXT("audit_log")), FCell(TEXT("server only")), FCell(Role == TEXT("server") ? TEXT("Visible") : TEXT("Excluded"))}};
			return Window::Page(TEXT("example"), {Text(TEXT("Late join and ownership transfer"), TEXT("h2")), Wrap(Buttons), Notice(Notes[Stage]),
				Card({Text(TEXT("Visible state · ") + Role, TEXT("h3"))}, {SimpleGrid({TEXT("Relation"), TEXT("Key"), TEXT("Value")}, Seen)}), Card({Text(TEXT("Session history"), TEXT("h3"))}, {Fields(Lines)})});
		}

		FItems ExampleDetails()
		{
			const bool bWait = Role == TEXT("ada") && (Stage == 1 || Stage == 4);
			return {Section(TEXT("Connection"), {Field(TEXT("Role"), Tag(Role, TEXT("info"))), Field(TEXT("Status"), Tag(!bWait ? TEXT("Ready") : Stage == 4 ? TEXT("Stale") : TEXT("Buffering"), bWait ? TEXT("warn") : TEXT("ok"))), Field(TEXT("Scope"), Text(TEXT("Owner only")))}),
				Section(TEXT("Scenario"), {P(TEXT("Fixed scenario using the research fixture. No live world, network session or gameplay save is connected."), TEXT("mute small")), Btn(TEXT("tab:net"), TEXT("Edit policies"), TEXT("net"), TEXT(""))})};
		}
	};

	const FScreenEntry InspectorEntry(TEXT("pie"), [](FWindow& W) { return MakeShared<FInspectorScreen>(W); });
}
}
