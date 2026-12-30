// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindow.h"

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Window/ESQLWindowStyle.h"
#include "Window/ESQLWindowTree.h"

namespace ESQL::Window
{
namespace
{
	/** One JSON value of one row. Edits change the text here. Apply JSON writes the whole text to the draft as one step. */
	class FJsonScreen final : public IScreen
	{
		using EKind = JsonText::EKind;
		using FPath = JsonText::FPath;
		using FStep = JsonText::FStep;

	public:
		using IScreen::IScreen;

		virtual void Reset() override
		{
			Now = FState();
			Names = FNames();
			Gone = TEXT("Open a JSON value in Data.");
		}

		virtual FItems Tools() override
		{
			Sync();
			if (Now.Table.IsEmpty()) return {Btn(TEXT("tab:data"), TEXT("Data"), TEXT("left"), TEXT("clear"), TEXT("Return to row")), Grow()};
			const FString Tip = Lock().IsEmpty() ? FString(TEXT("Write to the current draft")) : Lock();
			return {Btn(TEXT("jBack"), Now.Table, TEXT("left"), TEXT("clear"), TEXT("Return to row")), Ic(TEXT("right"), TEXT("mute")), Clip(Text(Now.Column, TEXT("h3"))),
				Seg({Btn(TEXT("jTree"), TEXT("Tree"), TEXT("schema"), Now.bRaw ? TEXT("clear") : TEXT("active"), {}, !Now.Error.IsEmpty()),
					Btn(TEXT("jRaw"), TEXT("Raw"), TEXT("code"), Now.bRaw ? TEXT("active") : TEXT("clear"))}), Grow(),
				Btn(TEXT("jUndo"), {}, TEXT("undo"), TEXT("clear"), TEXT("Undo JSON change"), Now.Past.IsEmpty() && !Now.bField),
				Btn(TEXT("jRedo"), {}, TEXT("redo"), TEXT("clear"), TEXT("Redo JSON change"), Now.Future.IsEmpty()),
				Btn(TEXT("jApply"), TEXT("Apply JSON"), TEXT("check"), TEXT("primary"), Tip, !CanApply())};
		}

		virtual FWidget Body() override
		{
			if (Now.Table.IsEmpty()) return Blank(Gone);
			TArray<FOption> Tables, Rows, Columns;
			for (const FTableInfo& Item : W.Project.Tables) if (Item.Rows && FirstColumn(Item)) Tables.Add(Item.Name);
			for (int32 I = 0; I < Names.Keys.Num(); ++I) Rows.Emplace(LexToString(Names.First + I), KeyName(Names.Keys[I]));
			if (const auto* Info = W.Project.Table(Now.Table)) for (const FColumnInfo& Item : Info->Columns) if (Item.Type == TEXT("JSON")) Columns.Add(Item.Name);
			FItems Picks = {Select(TEXT("bind:jTable"), Tables, Now.Table, Named(TEXT("Table"))), Select(TEXT("bind:jRow"), Rows, LexToString(Now.Row), Named(TEXT("Row"))),
				Select(TEXT("bind:jColumn"), Columns, Now.Column, Named(TEXT("JSON column"))), Grow()};
			if (!Now.bRaw)
			{
				Picks.Append({Btn(TEXT("jExpand"), TEXT("Expand all")), Btn(TEXT("jCollapse"), TEXT("Collapse"))});
				return Col({Brow({}, Picks), Grow(W.Live(TEXT("json tree"), [this] { return JsonLines(Now.Tree, TreeId); }))}, 0);
			}
			Picks.Append({Btn(TEXT("jFormat"), TEXT("Format"), TEXT("code"), TEXT("clear"), {}, !CanEdit()), Btn(TEXT("jMin"), TEXT("Minify"), {}, TEXT("clear"), {}, !CanEdit())});
			FInput Options = Named(TEXT("Raw JSON"));
			Options.Class = TEXT("sql json nowrap");
			Options.bReadOnly = !Lock().IsEmpty();
			return Col({Brow({}, Picks), Grow(TextArea(TEXT("#jText"), Now.Text, 3, Options))}, 0);
		}

		virtual FItems Foot() override
		{
			if (Now.Table.IsEmpty()) return {};
			FItems Words;
			if (!Now.Error.IsEmpty()) Words.Add(Clip(P(Now.Error, TEXT("red small"))));
			else
			{
				const TCHAR* State = Now.bField ? TEXT(" · Pending value") : Dirty() ? TEXT(" · Edited") : Now.bNull ? TEXT(" · SQL NULL until applied") : TEXT("");
				Words.Append({Ic(TEXT("valid"), TEXT("green")), Text(TEXT("Valid JSON"), TEXT("green small")), Small(FString::Printf(TEXT(" · %d bytes%s"), JsonText::Bytes(Now.Text), State))});
			}
			if (!Lock().IsEmpty()) Words.Add(Clip(P(TEXT(" · ") + Lock(), TEXT("gold small"))));
			return {Clip(Row(Words, 0)), Row({Btn(TEXT("jDiscard"), TEXT("Reset"), TEXT("undo")), Btn(TEXT("jDownload"), TEXT("Export"), TEXT("download")), Btn(TEXT("jBack"), TEXT("Row"), TEXT("table"))})};
		}

		virtual FPanel Details() override
		{
			if (Now.Table.IsEmpty()) return {TEXT("JSON value")};
			const auto* Info = Column();
			const bool bRequired = !Info || Info->bRequired;
			const FWidget Document = Section(TEXT("Document"), {Field(TEXT("Table"), Text(Now.Table)), Field(TEXT("Column"), Mono(Now.Column)), Field(TEXT("Row"), Mono(KeyName(Now.Key))),
				Btn(TEXT("jImport"), TEXT("Import JSON"), TEXT("file"), TEXT(""), {}, !Lock().IsEmpty()),
				Btn(TEXT("jNull"), TEXT("Set SQL NULL"), {}, TEXT(""), bRequired ? TEXT("This column needs a value") : TEXT("Remove the value from the row. JSON null is a value of its own"),
					!Lock().IsEmpty() || Now.bNull || bRequired),
				P(TEXT("Apply JSON writes to the row in the draft."), TEXT("mute small"))});
			if (Now.bRaw)
				return {TEXT("JSON document"), {Document, Section(TEXT("Input"), {P(TEXT("Paste an object, array or scalar. Duplicate keys, unsafe integers and invalid JSON are rejected. ")
					TEXT("Format and Minify change whitespace. A value holds up to 1 MiB."), TEXT("mute small"))})}};
			return {TEXT("JSON value"), {Section(TEXT("Selected path"), Selected()),
				Section(TEXT("SQLite"), {Btn(TEXT("jQuery"), TEXT("Query this path"), TEXT("code"), TEXT("")), P(TEXT("Inspect the value and its SQLite JSON type after applying your edits."), TEXT("mute small"))}), Document}};
		}

		virtual bool Act(const FString& Name, const FString& Id, const FString& Sub) override
		{
			if (Name == TEXT("jsonField")) { Open(W.Table, W.Key, Id); return true; }
			if (W.Tab != TEXT("json") || Now.Table.IsEmpty() || Name.Len() < 2 || Name[0] != 'j' || !FChar::IsUpper(Name[1])) return false;
			FPath Target = Now.Tree->Place(Id);
			Now.bTyping = false;
			if (Name == TEXT("jKeep") || Name == TEXT("jLeave"))
			{
				if (Name == TEXT("jLeave")) Discard();
				else if (!Apply()) return true;
				W.CloseModal();
				W.Dispatch(Next);
				return true;
			}
			if (Name == TEXT("jUndo") || Name == TEXT("jRedo")) { Step(Name == TEXT("jRedo")); return true; }
			if (Name == TEXT("jDiscard")) { Reload(); return true; }
			// A value that is typed but not taken over yet belongs to what the user wants to keep.
			if (Now.bField && Name != TEXT("jUpdate") && !Update(&Target)) return true;
			if (!bAnnounced && Now.Text.Len() > LongText && (Name == TEXT("jRaw") || Name == TEXT("jFormat") || Name == TEXT("jMin")))
			{
				// Slate needs seconds to lay out a text of this size. Say so first.
				W.Busy(TEXT("Preparing the text"), [this, Name, Id] { TGuardValue<bool> Guard(bAnnounced, true); Act(Name, Id, {}); });
				return true;
			}
			if (Name == TEXT("jBack") || Name == TEXT("jQuery") || Name == TEXT("jTable") || Name == TEXT("jRow") || Name == TEXT("jColumn")) Leave(Name, Id);
			else if (Name == TEXT("jApply")) Apply();
			else if (Name == TEXT("jDownload")) Export();
			else if (Name == TEXT("jTree") || Name == TEXT("jRaw")) { Now.bRaw = Name == TEXT("jRaw"); Now.Tree->Path.Reset(); W.Redraw(); }
			else if (Name == TEXT("jExpand") || Name == TEXT("jCollapse")) { Now.Tree->Fold(Name == TEXT("jCollapse")); W.Redraw(); }
			else if (Name == TEXT("jSelect")) Pick(Target);
			else if (Name == TEXT("jFold"))
			{
				Now.Tree->Toggle(Target);
				W.RedrawPart(TEXT("json tree"));
				W.RedrawPart(TEXT("details")); // Its buttons name lines of the tree.
			}
			else if (Lock().IsEmpty()) Edit(Name, Target);
			return true;
		}

		virtual void OnInput(const FString& Id, const FString& Value) override
		{
			if (Now.Table.IsEmpty()) return;
			if (Id == TEXT("#jText"))
			{
				// Everything typed in a row is one step of the local undo.
				Take(Value, Now.bTyping);
				Now.bTyping = true;
				Status();
			}
			else if (Id == TEXT("#jKey") || Id == TEXT("#jVal") || Id == TEXT("bind:jBool")) { Now.bField = true; Status(); }
		}

		virtual void OnChange(const FString& Id, const FString& Value) override
		{
			if (Now.Table.IsEmpty()) return;
			if (Id == TEXT("bind:jTable") || Id == TEXT("bind:jRow") || Id == TEXT("bind:jColumn")) W.Dispatch(Id.Mid(5) + TEXT(":") + Value);
			else if (Id == TEXT("bind:jType"))
			{
				Now.bField = true;
				Now.Kind = Value;
				W.RedrawPart(TEXT("details"));
				Status();
			}
			else if (Id == TEXT("bind:chooseKind")) { Now.AddKind = Value; ShowAdd(false); }
		}

		virtual bool OnKey(const FKeyEvent& Event, const FString& Id) override
		{
			if (Now.Table.IsEmpty()) return false;
			const bool bCtrl = Event.IsControlDown() || Event.IsCommandDown();
			const auto Control = W.Find(Id);
			const bool bText = Control && Control->Kind == TEXT("text"), bInput = Control && Control->Kind == TEXT("input");
			if (Event.GetKey() == EKeys::Enter && !bCtrl && bInput && (Id == TEXT("#jKey") || Id == TEXT("#jVal") || Id.StartsWith(TEXT("#addj"))))
			{
				W.Dispatch(Id.StartsWith(TEXT("#addj")) ? TEXT("jInsert") : TEXT("jUpdate"));
				return true;
			}
			if (Event.GetKey() == EKeys::Enter && bCtrl && !W.HasModal())
			{
				W.Dispatch(Id == TEXT("#jVal") || Id == TEXT("#jKey") ? TEXT("jUpdate") : TEXT("jApply"));
				return true;
			}
			if (!bCtrl || W.HasModal() || bText || bInput) return false;
			const bool bRedo = Event.GetKey() == EKeys::Y || (Event.GetKey() == EKeys::Z && Event.IsShiftDown());
			if (!bRedo && Event.GetKey() != EKeys::Z) return false;
			// The changes of this value come first. Without any the keys work on the steps of the draft again.
			if (bRedo ? Now.Future.IsEmpty() : (Now.Past.IsEmpty() && !Now.bField)) return false;
			Step(bRedo);
			return true;
		}

		virtual bool HasLocalEdits() const override { return !Now.Table.IsEmpty() && Dirty(); }
		virtual bool CanLeave(const FString& Command) override
		{
			if (Now.Table.IsEmpty()) return true;
			if (Now.bField && !Update()) return false;
			if (!Dirty()) return true;
			if (Command == TEXT("save")) return Apply();
			Ask(Command);
			return false;
		}

	private:
		struct FState
		{
			FString Table, Column;
			FCells Key;
			/** The place of the row in its table. */
			int32 Row = 0;
			/** The text in the draft, or the one offered for SQL NULL. */
			FString Original;
			bool bNull = false;

			FString Text, Error;
			/** The last text that could be read, the chosen line and what is folded. */
			TSharedRef<FJsonTree> Tree = MakeShared<FJsonTree>();
			bool bRaw = false, bTyping = false;
			TArray<FString> Past, Future;

			/** Something in the details panel is typed and not yet taken over. */
			bool bField = false;
			/** The type chosen there. Empty for the type of the value. */
			FString Kind;

			/** The open dialog adds an entry here. */
			FPath AddTo;
			FString AddKind;
		};

		/** The rows that the picker offers, some hundred around the open one. */
		struct FNames
		{
			FString Table, Revision;
			int32 First = 0;
			TArray<FCells> Keys;
		};

		static constexpr int32 RowStep = 500, MaxSteps = 50, LongText = 200000;
		bool bAnnounced = false;
		FState Now;
		FNames Names;
		const FString TreeId = TEXT("#jTreeView");
		FString Next, Seen, Gone = TEXT("Open a JSON value in Data.");

		// What the project says

		const FColumnInfo* Column() const
		{
			const auto* Info = W.Project.Table(Now.Table);
			return Info ? Info->Column(Now.Column) : nullptr;
		}

		static const FColumnInfo* FirstColumn(const FTableInfo& Info) { return Info.Columns.FindByPredicate([](const FColumnInfo& Item) { return Item.Type == TEXT("JSON"); }); }

		/** Why the row is read-only, or nothing. */
		FString Lock() const { const auto* Info = W.Project.Table(Now.Table); return Info ? Info->Reason : FString(); }
		bool CanEdit() const { return Lock().IsEmpty() && Now.Error.IsEmpty(); }
		bool Dirty() const { return Now.bField || !Now.Text.Equals(Now.Original, ESearchCase::CaseSensitive); }
		bool CanApply() const { return CanEdit() && (Dirty() || Now.bNull) && !W.Project.Conflicts; }

		/** The kind that columns/<table>.json asks for, or nothing. */
		static FString Shape(const FColumnInfo* Info)
		{
			const auto Meta = Info ? Member(*Info->Json, TEXT("meta")) : nullptr;
			return Meta ? Str(*Meta, TEXT("shape")) : FString();
		}

		/** Reads a text by all rules of this column. */
		static FString Problem(const FColumnInfo* Info, const FString& Text, JsonText::FDocument& Tree)
		{
			FString Error;
			if (!Tree.Read(Text, Error)) return Error;
			const FString Wanted = Shape(Info);
			return Wanted.IsEmpty() || Wanted == JsonText::KindName(Tree.Node(0).Kind) ? FString() : TEXT("Expected a JSON ") + Wanted;
		}

		// Reading

		void Open(const FString& Table, const FCells& Key, const FString& Column)
		{
			const auto* Info = W.Project.Table(Table);
			if (!Info) { W.Tell(TEXT("A view shows the rows of its tables.")); return; }
			const auto* First = Column.IsEmpty() ? FirstColumn(*Info) : Info->Column(Column);
			if (!First) { W.Tell(TEXT("This table has no structured fields.")); return; }
			if (!Info->Rows) { W.Tell(TEXT("Add a record before opening a structured field.")); return; }
			FState Fresh;
			Fresh.Table = Table;
			Fresh.Column = First->Name;
			Fresh.Key = Key;
			if (!Load(Fresh)) return;
			Now = MoveTemp(Fresh);
			W.Table = Now.Table;
			W.Key = Now.Key;
			W.Remember(TEXT("json column"), Now.Column, false);
			Seen = W.Project.Revision;
			W.Go(TEXT("json"));
			if (!Style::Below(745)) W.ShowSide(TEXT("right"), true);
		}

		/** Finds the row, its neighbours and its value. */
		bool Load(FState& State)
		{
			const auto* Info = W.Project.Table(State.Table);
			const auto In = [&State](const FNames& List) { return List.Keys.IndexOfByPredicate([&State](const FCells& Key) { return SameCells(Key, State.Key); }); };
			const bool bCached = Names.Table.Equals(State.Table, ESearchCase::CaseSensitive) && Names.Revision == W.Project.Revision;
			FNames Fresh = bCached ? Names : FNames();
			int32 At = State.Key.IsEmpty() ? INDEX_NONE : In(Fresh);
			if (At == INDEX_NONE)
			{
				const auto Request = Json({{TEXT("table"), State.Table}, {TEXT("limit"), RowStep}, {TEXT("only"), Info->Keys}});
				if (!State.Key.IsEmpty()) Request->SetArrayField(TEXT("find"), State.Key);
				const auto Reply = W.Call(TEXT("page"), Request);
				if (!Reply) return false;
				Fresh = {State.Table, W.Project.Revision, Int(*Reply, TEXT("offset"))};
				for (const auto& Row : Items(*Reply, TEXT("rows"))) Fresh.Keys.Add(Row->AsArray());
				At = State.Key.IsEmpty() ? 0 : In(Fresh);
			}
			if (!Fresh.Keys.IsValidIndex(At)) { W.Tell(TEXT("This row no longer exists.")); return false; }
			State.Key = Fresh.Keys[At];
			State.Row = Fresh.First + At;
			const auto Reply = W.Call(TEXT("page"), Json({{TEXT("table"), State.Table}, {TEXT("limit"), 1}, {TEXT("find"), State.Key}, {TEXT("only"), TArray<FString>{State.Column}}}));
			if (!Reply || Int(*Reply, TEXT("found")) < 0 || Items(*Reply, TEXT("rows")).IsEmpty()) return false;
			const auto Stored = Items(*Reply, TEXT("rows"))[0]->AsArray()[0]->AsObject();
			State.bNull = IsNull(*Stored);
			State.Original = State.bNull ? Offer(*Info->Column(State.Column)) : Str(*Stored, TEXT("value"));
			State.Text = State.Original;
			State.Tree->Root = State.Column;
			State.Tree->bLocked = !Info->bEditable;
			State.Error = Problem(Info->Column(State.Column), State.Text, State.Tree->Doc);
			State.bRaw = !State.Error.IsEmpty();
			Names = MoveTemp(Fresh);
			return true;
		}

		/** The text to start from when the row has none. */
		static FString Offer(const FColumnInfo& Info) { return Info.bDefault ? Info.Default : JsonBlank(Shape(&Info)); }

		FState Again() const
		{
			FState Fresh;
			Fresh.Table = Now.Table;
			Fresh.Column = Now.Column;
			Fresh.Key = Now.Key;
			return Fresh;
		}

		/** Follows a change of the draft that was made elsewhere, such as undo. Unsaved input stays. */
		void Sync()
		{
			if (Now.Table.IsEmpty() || Seen == W.Project.Revision) return;
			Seen = W.Project.Revision;
			const bool bThere = Column() != nullptr;
			if (bThere && Dirty()) return;
			FState Fresh = Again();
			if (!bThere || !Load(Fresh))
			{
				Now = FState();
				Gone = TEXT("The row of this value no longer exists.");
				return;
			}
			Fresh.bRaw |= Now.bRaw;
			Fresh.Tree->Folded = MoveTemp(Now.Tree->Folded);
			if (Fresh.Text.Equals(Now.Text, ESearchCase::CaseSensitive)) { Fresh.Tree->Path = Now.Tree->Path; Fresh.Past = MoveTemp(Now.Past); Fresh.Future = MoveTemp(Now.Future); }
			Now = MoveTemp(Fresh);
		}

		// Local editing

		/** Makes this the text, valid or not, as one step of the local undo. bSameStep joins it with the step before. */
		void Take(const FString& New, bool bSameStep = false)
		{
			if (!New.Equals(Now.Text, ESearchCase::CaseSensitive))
			{
				if (!bSameStep) Now.Past.Add(Now.Text);
				if (Now.Past.Num() > MaxSteps) Now.Past.RemoveAt(0);
				Now.Future.Reset();
			}
			Show(New);
		}

		void Show(const FString& New)
		{
			Now.Text = New;
			Now.Error = Problem(Column(), New, Now.Tree->Doc);
			if (!Now.Error.IsEmpty()) Now.bRaw = true;
			Now.bField = false;
			Now.Kind.Reset();
			if (Now.Tree->Doc.Find(Now.Tree->Path) == INDEX_NONE) Now.Tree->Path.Reset();
		}

		/** Takes over the result of an edit, or says why not and changes nothing. */
		bool Commit(const FString& New, const FPath& Path)
		{
			JsonText::FDocument Doc;
			const FString Error = Problem(Column(), New, Doc);
			if (!Error.IsEmpty()) { W.Fail(Error); return false; }
			Now.Tree->Path = Path;
			Take(New);
			return true;
		}

		/** A redraw keeps a text that somebody is typing. This one shall go. */
		void Forget()
		{
			for (const TCHAR* Id : {TEXT("#jKey"), TEXT("#jVal"), TEXT("#jText")})
				if (const auto Control = W.Find(Id); Control && Control->Set) Control->Set(FString(Control->Initial));
			Now.bField = false;
			Now.Kind.Reset();
		}

		void Step(bool bRedo)
		{
			const bool bTyped = Now.bField && !bRedo;
			Forget();
			auto& From = bRedo ? Now.Future : Now.Past;
			auto& To = bRedo ? Now.Past : Now.Future;
			if (!bTyped && !From.IsEmpty()) // The first undo takes back what stands in the details panel.
			{
				To.Add(Now.Text);
				Show(From.Pop());
			}
			W.Redraw();
		}

		void Status()
		{
			W.RedrawPart(TEXT("tools"));
			W.RedrawPart(TEXT("foot"));
			W.SetDisabled(TEXT("jFormat"), !CanEdit());
			W.SetDisabled(TEXT("jMin"), !CanEdit());
		}

		void Pick(const FPath& Path)
		{
			Now.Tree->Path = Path;
			W.ShowSide(TEXT("right"), true);
			W.RedrawPart(TEXT("json tree"));
			W.RedrawPart(TEXT("details"));
		}

		/** The kind of the selected value, or the one chosen for it in the details panel. */
		FString Chosen() const { return Now.Kind.IsEmpty() ? JsonText::KindName(Now.Tree->Doc.Node(Now.Tree->Doc.Find(Now.Tree->Path)).Kind) : Now.Kind; }

		/** Update value. Target is a place that a command wants to use afterwards. It follows a renamed key. */
		bool Update(FPath* Target = nullptr)
		{
			const FPath Old = Now.Tree->Path;
			FPath Path;
			FString New;
			if (!Lock().IsEmpty() || !JsonUpdated(W, *Now.Tree, Chosen(), TEXT("#jVal"), TEXT("#jKey"), New, Path)) return false;
			if (!Commit(New, Path)) return false;
			bool bUnder = Target && !Old.IsEmpty() && Target->Num() >= Old.Num();
			for (int32 I = 0; bUnder && I < Old.Num(); ++I) bUnder = (*Target)[I] == Old[I];
			if (bUnder) (*Target)[Old.Num() - 1] = Path.Last();
			W.Redraw();
			return true;
		}

		void Edit(const FString& Name, const FPath& Target)
		{
			if (Name == TEXT("jUpdate")) { Update(); return; }
			if (Name == TEXT("jImport")) { Import(); return; }
			if (Name == TEXT("jNull")) { SetNull(); return; }
			if (Name == TEXT("jInsert")) { Insert(); return; }
			if (!CanEdit()) return;
			if (Name == TEXT("jFormat") || Name == TEXT("jMin")) { if (Commit(Now.Tree->Doc.Formatted(Name == TEXT("jFormat")), {})) W.Redraw(); return; }
			const auto& Doc = Now.Tree->Doc;
			const int32 At = Doc.Find(Target);
			if (At == INDEX_NONE) return;
			const auto& Item = Doc.Node(At);
			if (Name == TEXT("jAdd"))
			{
				if (!Item.IsContainer()) return;
				Now.AddTo = Target;
				Now.AddKind = TEXT("string");
				ShowAdd(true);
				return;
			}
			if (Target.IsEmpty()) return;
			FPath Path = Target;
			FString New;
			if (Name == TEXT("jDelete")) { Path.Pop(); New = Doc.Removed(At); }
			else if (Name == TEXT("jCopy"))
			{
				FStep& Last = Path.Last();
				if (Last.Index != INDEX_NONE) ++Last.Index;
				else do Last.Name += TEXT("_copy"); while (Doc.Child(Item.Parent, Last) != INDEX_NONE);
				New = Doc.Copied(At, Last.Name);
			}
			else if (Name == TEXT("jUp") || Name == TEXT("jDown"))
			{
				const int32 Other = Item.Index + (Name == TEXT("jUp") ? -1 : 1);
				if (Path.Last().Index == INDEX_NONE || Other < 0 || Other >= Doc.Node(Item.Parent).Count) return;
				Path.Last().Index = Other;
				New = Doc.Moved(Name == TEXT("jUp") ? Doc.Child(Item.Parent, Other) : At);
			}
			else return;
			if (Commit(New, Path)) { W.Redraw(); JsonReveal(W, *Now.Tree, TreeId); }
		}

		void ShowAdd(bool bFresh)
		{
			const int32 At = Now.Tree->Doc.Find(Now.AddTo);
			if (At == INDEX_NONE) return;
			const bool bArray = Now.Tree->Doc.Node(At).Kind == EKind::Array;
			FItems Items = {Pre(JsonText::PathText(Now.AddTo))};
			FInput Options = Named(TEXT("Key"));
			Options.Hint = TEXT("field_name");
			if (!bArray) Items.Add(Field(TEXT("Key"), Input(TEXT("#addjKey"), bFresh ? FString() : W.Value(TEXT("#addjKey")), Options)));
			Items.Add(Field(TEXT("Type"), Select(TEXT("bind:chooseKind"), JsonKinds(), Now.AddKind, Named(TEXT("Value type")))));
			Items.Add(JsonValue(Now.AddKind, JsonBlank(Now.AddKind), 0, TEXT("#addjVal")));
			Items.Add(ModalBtns(TEXT("jInsert"), TEXT("Add")));
			W.Modal(bArray ? TEXT("Append array item") : TEXT("Add object field"), Items);
		}

		void Insert()
		{
			const int32 At = Now.Tree->Doc.Find(Now.AddTo);
			if (At == INDEX_NONE || !W.HasModal()) return;
			const auto& Parent = Now.Tree->Doc.Node(At);
			FPath Path = Now.AddTo;
			FString Name, Raw;
			if (Parent.Kind == EKind::Object)
			{
				Name = W.Value(TEXT("#addjKey"));
				if (Name.IsEmpty() || Now.Tree->Doc.Child(At, Name) != INDEX_NONE) { W.Fail(TEXT("Use a unique nonempty name.")); return; }
				Path.Add(Name);
			}
			else Path.Add(Parent.Count);
			if (!JsonRead(W, Now.AddKind, {}, TEXT("#addjVal"), Raw) || !Commit(Now.Tree->Doc.Added(At, Name, Raw), Path)) return;
			Now.Tree->Folded.Remove(JsonText::PathText(Now.AddTo));
			W.CloseModal();
			W.Redraw();
			JsonReveal(W, *Now.Tree, TreeId);
		}

		// Files

		void Export() const
		{
			FString Path;
			if (!W.Outside.SaveFile(TEXT("Export JSON"), FPaths::ProjectDir(), Now.Table + TEXT("-") + Now.Column + TEXT(".json"), TEXT("JSON files|*.json|All files|*.*"), Path)) return;
			if (FFileHelper::SaveStringToFile(Now.Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) W.Tell(TEXT("Saved ") + Path);
			else W.Fail(TEXT("Could not write ") + Path);
		}

		void Import()
		{
			FString Path;
			if (!W.Outside.PickFile(TEXT("Import JSON"), FPaths::ProjectDir(), TEXT("JSON files|*.json|All files|*.*"), Path)) return;
			TArray<uint8> Data;
			if (IFileManager::Get().FileSize(*Path) > JsonText::MaxBytes + 3) { W.Fail(TEXT("JSON must be text up to 1 MiB")); return; }
			if (!FFileHelper::LoadFileToArray(Data, *Path)) { W.Fail(TEXT("Could not read ") + Path); return; }
			if (Data.Num() > 2 && Data[0] == 0xEF && Data[1] == 0xBB && Data[2] == 0xBF) Data.RemoveAt(0, 3);
			const FUTF8ToTCHAR Wide(reinterpret_cast<const ANSICHAR*>(Data.GetData()), Data.Num());
			const FString New(Wide.Length(), Wide.Get());
			// Bytes of another encoding would become question marks. Write the text back and compare.
			const FTCHARToUTF8 Back(*New, New.Len());
			if (Data.Contains(0) || Back.Length() != Data.Num() || FMemory::Memcmp(Back.Get(), Data.GetData(), Data.Num())) { W.Fail(TEXT("The file is not UTF-8 text.")); return; }
			Now.Tree->Path.Reset();
			Now.bRaw = true;
			Take(New);
			W.Redraw();
		}

		// The draft

		bool Write(const TSharedRef<FJsonObject>& Value)
		{
			const auto Expected = MakeShared<FJsonObject>(), Values = MakeShared<FJsonObject>();
			Expected->SetObjectField(Now.Column, Now.bNull ? Cell(TEXT("null"), {}) : Cell(TEXT("text"), Now.Original));
			Values->SetObjectField(Now.Column, Value);
			FString Error;
			if (W.Call(TEXT("row_apply"), Json({{TEXT("table"), Now.Table}, {TEXT("op"), TEXT("update")}, {TEXT("key"), Now.Key}, {TEXT("expected"), Expected}, {TEXT("values"), Values},
				{TEXT("limit"), 1}, {TEXT("find"), Now.Key}, {TEXT("only"), TArray<FString>{Now.Column}}}), &Error)) return true;
			if (Error.Contains(TEXT("changed since the row was loaded"))) Error = TEXT("This value changed meanwhile. Reset loads the new one, and undo then brings back yours.");
			W.Fail(Error);
			return false;
		}

		bool Apply()
		{
			if ((Now.bField && !Update()) || !CanApply() || !Write(Cell(TEXT("text"), Now.Text))) return false;
			Now.Original = Now.Text;
			Now.bNull = false;
			Now.Past.Reset();
			Now.Future.Reset();
			Settle();
			W.Tell(FString::Printf(TEXT("Applied %s to the draft."), *Now.Column));
			return true;
		}

		void SetNull()
		{
			const auto* Info = Column();
			if (!Info || Info->bRequired || Now.bNull || !Write(Cell(TEXT("null"), {}))) return;
			Forget();
			Now.bNull = true;
			Now.Original = Offer(*Info);
			Now.Tree->Path.Reset();
			Take(Now.Original); // The old text stays in the local undo.
			Settle();
			W.Tell(FString::Printf(TEXT("%s is SQL NULL now."), *Now.Column));
		}

		/** The draft has changed through this screen, so there is nothing to load again. */
		void Settle()
		{
			W.Refresh();
			Seen = Names.Revision = W.Project.Revision;
			W.Redraw();
		}

		void Discard()
		{
			Forget();
			Now.Tree->Path.Reset();
			Show(Now.Original);
			Now.Past.Reset();
			Now.Future.Reset();
		}

		/** Reset. What the draft holds now comes back, and the own text stays in the local undo. */
		void Reload()
		{
			FState Fresh = Again();
			if (!Load(Fresh)) return;
			Forget();
			Now.Original = Fresh.Original;
			Now.bNull = Fresh.bNull;
			Now.Tree->Path.Reset();
			Take(Fresh.Original);
			W.Redraw();
		}

		// Leaving

		void Ask(const FString& Command)
		{
			Next = Command;
			W.Modal(TEXT("Keep your JSON edits?"), {P(FString::Printf(TEXT("You have changes in %s that have not reached the row yet."), *Now.Column)),
				Wrap({Btn(TEXT("dismiss"), TEXT("Stay")), Btn(TEXT("jLeave"), TEXT("Discard changes"), {}, TEXT("")),
					Btn(TEXT("jKeep"), TEXT("Apply and continue"), TEXT("check"), TEXT("primary"), {}, !CanApply())})});
		}

		void Leave(const FString& Name, const FString& Id)
		{
			if (Dirty())
			{
				W.Redraw(); // The pickers show the open value again.
				Ask(Id.IsEmpty() ? Name : Name + TEXT(":") + Id);
				return;
			}
			const int32 At = FCString::Atoi(*Id) - Names.First;
			if (Name == TEXT("jBack")) W.OpenTable(Now.Table, Now.Key);
			else if (Name == TEXT("jQuery")) Query();
			else if (Name == TEXT("jTable")) Open(Id, {}, {});
			else if (Name == TEXT("jColumn")) Open(Now.Table, Now.Key, Id);
			else if (Names.Keys.IsValidIndex(At)) Open(Now.Table, FCells(Names.Keys[At]), Now.Column);
		}

		void Query() const
		{
			const auto Name = [](const FString& Id) { return TEXT("\"") + Id.Replace(TEXT("\""), TEXT("\"\"")) + TEXT("\""); };
			const FString Path = TEXT("'") + JsonText::PathText(Now.Tree->Path).Replace(TEXT("'"), TEXT("''")) + TEXT("'"), Field = Name(Now.Column);
			FString Keys;
			for (const FString& Key : W.Project.Table(Now.Table)->Keys) Keys += (Keys.IsEmpty() ? TEXT("") : TEXT(", ")) + Name(Key);
			W.Remember(TEXT("query text"), FString::Printf(TEXT("SELECT %s,\n       json_type(%s, %s) AS value_type,\n       json_extract(%s, %s) AS value\nFROM %s;"),
				*Keys, *Field, *Path, *Field, *Path, *Name(Now.Table)), false);
			W.Dispatch(TEXT("queryText:json_path"));
		}

		// Drawing

		static FInput Named(const TCHAR* Label)
		{
			FInput Options;
			Options.Label = Label;
			return Options;
		}

		FItems Selected()
		{
			const auto& Doc = Now.Tree->Doc;
			const auto& Path = Now.Tree->Path;
			const int32 At = Doc.Find(Path);
			FItems Items;
			if (At == INDEX_NONE) return Items;
			const auto& Item = Doc.Node(At);
			const FString Was = JsonText::KindName(Item.Kind), Kind = Chosen(), Number = LexToString(Now.Tree->Chosen());
			const bool bLocked = !Lock().IsEmpty(), bRoot = Path.IsEmpty();
			FInput Key = Named(TEXT("Key")), Type = Named(TEXT("Value type"));
			Key.bReadOnly = Type.bDisabled = bLocked;
			Items.Add(Pre(JsonText::PathText(Path), TEXT("gold path")));
			if (Item.KeyStart != INDEX_NONE)
			{
				const FWidget Name = JsonWords(TEXT("#jKey"), Path.Last().Name, Key, true);
				Items.Add(JsonText::NeedsEscapes(Path.Last().Name, true) ? Name : Field(TEXT("Key"), Name));
			}
			Items.Add(Field(TEXT("Type"), Select(TEXT("bind:jType"), JsonKinds(), Kind, Type)));
			Items.Add(JsonValue(Kind, Kind == Was ? Doc.Raw(At) : JsonBlank(Kind), Kind == Was ? Item.Count : 0, TEXT("#jVal"), bLocked));
			Items.Add(Btn(TEXT("jUpdate"), TEXT("Update value"), TEXT("check"), TEXT("primary"), {}, bLocked));
			if (Item.IsContainer()) Items.Add(Btn(TEXT("jAdd:") + Number, Item.Kind == EKind::Array ? TEXT("Add item") : TEXT("Add key"), TEXT("plus"), TEXT(""), {}, bLocked));
			if (!bRoot && Item.KeyStart == INDEX_NONE)
				Items.Add(Row({Btn(TEXT("jUp"), TEXT("Up"), TEXT("up"), TEXT("clear"), TEXT("Move up"), bLocked || !Item.Index),
					Btn(TEXT("jDown"), TEXT("Down"), TEXT("down"), TEXT("clear"), TEXT("Move down"), bLocked || Item.Next == INDEX_NONE)}));
			if (!bRoot)
				Items.Add(Wrap({Btn(TEXT("jCopy:") + Number, TEXT("Duplicate"), TEXT("copy"), TEXT("clear"), {}, bLocked), Btn(TEXT("jDelete:") + Number, TEXT("Remove"), TEXT("trash"), TEXT("clear"), {}, bLocked)}));
			Items.Add(P(TEXT("Changing a container’s type replaces its children. Use the local undo arrow to step back."), TEXT("mute small")));
			return Items;
		}
	};

	const FScreenEntry JsonEntry(TEXT("json"), [](FWindow& W) { return MakeShared<FJsonScreen>(W); });
}
}
