// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/ESQLWindow.h"

#include "ESQLCodegen.h"
#include "HAL/FileManager.h"
#include "Json/EFJsonLibrary.h"
#include "Misc/FileHelper.h"
#include "Window/ESQLWindowCanvas.h"
#include "Window/Screens/ESQLScreenBlueprintGraph.h"

namespace ESQL::Window
{
namespace
{
	/** The name and the colour of a pin type, as in the HTML. */
	struct FPinLook { const TCHAR* Title; const TCHAR* Color; };

	FPinLook LookOf(const FString& Kind)
	{
		static const TMap<FString, FPinLook> Known = {{TEXT("text"), {TEXT("String"), TEXT("#e990d0")}}, {TEXT("localized"), {TEXT("Text"), TEXT("#ed9f95")}},
			{TEXT("int64"), {TEXT("Int64"), TEXT("#79dbb0")}}, {TEXT("int32"), {TEXT("Int32"), TEXT("#4fd6ce")}}, {TEXT("double"), {TEXT("Double"), TEXT("#94db68")}},
			{TEXT("json"), {TEXT("JSON"), TEXT("#be99ef")}}, {TEXT("bool"), {TEXT("Boolean"), TEXT("#ed6f76")}}, {TEXT("bytes"), {TEXT("Bytes"), TEXT("#83b9fa")}},
			{TEXT("exec"), {TEXT(""), TEXT("#ffffff")}}, {TEXT("rows"), {TEXT(""), TEXT("#80c5ff")}}, {TEXT("result"), {TEXT(""), TEXT("#72aee5")}}};
		const auto* Found = Known.Find(Kind);
		return Found ? *Found : FPinLook{TEXT("Choose…"), TEXT("#9aa3b2")};
	}

	const TArray<FString>& AllKinds()
	{
		static const TArray<FString> Kinds = {TEXT("text"), TEXT("localized"), TEXT("int64"), TEXT("int32"), TEXT("double"), TEXT("json"), TEXT("bool"), TEXT("bytes")};
		return Kinds;
	}

	/** One output pin of the open query. */
	struct FOutput
	{
		TSharedPtr<FJsonObject> Spec;
		FString Id, Alias, Name, Kind, Base;
		TArray<FString> Choices;
		/** The query itself can return NULL here, so the pin must allow it. */
		bool bOptional = false;
		bool bNullable = false, bHidden = false;
	};

	class FBlueprintScreen final : public IScreen
	{
	public:
		explicit FBlueprintScreen(FWindow& In) : IScreen(In)
		{
			// The tool checks a query beside the editor and answers when it is ready.
			Listening = W.Queries.OnChanged.AddLambda([this](FOpenQuery& Query)
			{
				if (W.Tab != TEXT("bp") || W.Query != Query.Id) return;
				W.RedrawPart(TEXT("details"));
				Repaint();
			});
		}
		virtual ~FBlueprintScreen() override { W.Queries.OnChanged.Remove(Listening); }

		virtual void Reset() override { Node = TEXT("query"); Scale = 1; LimitBefore = 0; Uses.Reset(); Places.Reset(); }

		virtual FItems Tools() override
		{
			const auto Query = Current();
			if (!Query) return {Ic(TEXT("bp"), TEXT("blue")), Text(TEXT("Blueprint"), TEXT("title")), Grow()};
			const bool bBroken = !Issue().IsEmpty();
			return {Ic(TEXT("bp"), TEXT("blue")), Clip(Text(Query->Id, TEXT("title"))), Tag(TEXT("Event Graph")), Grow(),
				Btn(TEXT("bpAdd"), TEXT("Add to Blueprint"), TEXT("plus"), TEXT("primary"), TEXT("Place this query's node in a Blueprint")),
				Btn(TEXT("contract:preview"), TEXT("Preview contract"), TEXT("code"), TEXT("clear"), {}, bBroken),
				Btn(TEXT("zoomOut"), {}, TEXT("minus"), TEXT("clear"), TEXT("Zoom out")), Btn(TEXT("zoomFit"), FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Scale * 100)), {}, TEXT("clear"), TEXT("Reset graph")),
				Btn(TEXT("zoomIn"), {}, TEXT("plus"), TEXT("clear"), TEXT("Zoom in"))};
		}

		virtual FWidget Body() override
		{
			if (!Current())
				return Blank(W.Project.Queries.IsEmpty() ? TEXT("This project has no query yet.") : TEXT("Save this SQL as a query first. Then it gets a contract and a Blueprint node."),
					{Btn(TEXT("tab:query"), TEXT("Open Queries"), TEXT("code"), TEXT("primary"))});
			return W.Live(TEXT("bpCanvas"), [this] { return Drawing(); });
		}

		virtual FItems Foot() override
		{
			if (!Current()) return {};
			return {Clip(W.Live(TEXT("bpNotice"), [this] { return Status(); })), Grow(), Btn(TEXT("bpUses"), TEXT("Find uses"), TEXT("search"), TEXT("clear"), TEXT("Blueprints that use this query")),
				Btn(TEXT("visual"), TEXT("Edit query"), TEXT("code"))};
		}

		virtual FPanel Details() override
		{
			const auto Query = Current();
			if (!Query) return {TEXT("Node details")};
			return {TEXT("Node details"), {ContractSection(*Query), ParameterSection(*Query), OutputSection(*Query)}};
		}

		virtual bool Act(const FString& Name, const FString& Key, const FString& Sub) override
		{
			if (Name == TEXT("bpFrom")) { W.Query = Key; W.Go(TEXT("bp")); return true; }
			if (W.Tab != TEXT("bp")) return false;
			const auto Query = Current();
			if (!Query) return false;
			if (Name == TEXT("zoomIn") || Name == TEXT("zoomOut") || Name == TEXT("zoomFit"))
			{
				Scale = Name == TEXT("zoomFit") ? 1 : FMath::Clamp(Scale + (Name == TEXT("zoomIn") ? .1f : -.1f), .45f, 1.8f);
				W.Redraw();
			}
			else if (Name == TEXT("node"))
			{
				Node = Key;
				W.Redraw();
				if (Style::Below(745)) W.ShowSide(TEXT("right"), true);
			}
			else if (Name == TEXT("contract")) Contract(*Query, Key);
			else if (Name == TEXT("saveQuery")) Save(*Query);
			else if (Name == TEXT("vqVersion"))
			{
				Query->Edited().SetNumberField(TEXT("version"), VersionOf(*Query) + 1);
				Query->Changed();
				W.Redraw();
			}
			else if (Name == TEXT("pinUp") || Name == TEXT("pinDown")) Move(*Query, Key, Name == TEXT("pinUp") ? -1 : 1);
			else if (Name == TEXT("pinShow")) Show(*Query, Key);
			else if (Name == TEXT("bpAdd")) Add(*Query);
			else if (Name == TEXT("bpRegister")) RegisterProject(*Query);
			else if (Name == TEXT("bpInto")) Place(*Query, FCString::Atoi(*Key));
			else if (Name == TEXT("bpNew")) Create(*Query);
			else if (Name == TEXT("bpUses")) FindUses(*Query);
			else if (Name == TEXT("bpOpen")) OpenUse(FCString::Atoi(*Key));
			else return false;
			return true;
		}

		virtual void OnInput(const FString& Id, const FString& Value) override
		{
			const auto Query = Current();
			if (!Query) return;
			FString Part = Id;
			if (W.Queries.Take(Id, Value)) KeepDefault(*Query, Id.Mid(6));
			else if (!Part.RemoveFromStart(TEXT("bp:"))) return;
			else if (!Edit(*Query, Part, Value)) return;
			Repaint();
		}

		virtual void OnChange(const FString& Id, const FString& Value) override
		{
			const auto Query = Current();
			if (!Query || (!Id.StartsWith(TEXT("bp:")) && !Id.StartsWith(TEXT("param:")))) return;
			// The tool has the last word about types, names and budgets.
			Query->Changed();
			W.RedrawPart(TEXT("details"));
			Repaint();
		}

		virtual bool CanLeave(const FString& Command) override
		{
			// The copy of the query keeps its changes, so only Save draft has something to do.
			const auto Query = Current();
			return Command != TEXT("save") || !Query || !Query->IsPending() || Save(*Query);
		}

	private:
		FDelegateHandle Listening;
		FString Node = TEXT("query");
		float Scale = 1;
		int32 LimitBefore = 0;
		Graph::FModel Model;
		TArray<TWeakObjectPtr<UEdGraph>> Places;
		TArray<FESQLUse> Uses;

		/** The rows of the test values against the pins, for the query as RanFor describes it. */
		FString RanFor, Mismatch;

		/** Null for SQL that nobody has saved, because it has no contract. */
		TSharedPtr<FOpenQuery> Current() const
		{
			const auto Query = W.Queries.Open();
			return Query && (Query->Design || Query->Contract) ? Query : nullptr;
		}

		// The contract's facts, for a graph from its design and for handwritten SQL from its contract.

		static FString TitleOf(const FOpenQuery& Query)
		{
			const FString Own = Str(Query.Edited(), TEXT("node"));
			if (Query.Edited().HasField(TEXT("node"))) return Own;
			TArray<FString> Words;
			Query.Id.ParseIntoArray(Words, TEXT("_"));
			for (FString& Word : Words) Word = Word.Left(1).ToUpper() + Word.Mid(1);
			return FString::Join(Words, TEXT(" "));
		}
		static FString RowOf(const FOpenQuery& Query) { return Query.Edited().HasField(TEXT("row")) ? Str(Query.Edited(), TEXT("row")) : TEXT("F") + Pascal(Query.Id) + TEXT("Row"); }
		static int32 VersionOf(const FOpenQuery& Query) { return Query.Edited().HasField(TEXT("version")) ? Int(Query.Edited(), TEXT("version")) : 1; }
		static TSharedRef<FJsonObject> BudgetOf(const FOpenQuery& Query)
		{
			const auto Own = Member(Query.Edited(), TEXT("budget"));
			return Own ? Copy(*Own) : Json({{TEXT("class"), Query.bCommand ? TEXT("command") : TEXT("interaction")}, {TEXT("max_rows"), 100}});
		}
		static bool IsMany(const FOpenQuery& Query) { return Query.Contract && Str(*Query.Contract, TEXT("cardinality")) == TEXT("many"); }

		static TArray<FOutput> Outputs(const FOpenQuery& Query)
		{
			TArray<FOutput> Result;
			for (const auto& Item : Items(Query.Edited(), TEXT("columns")))
			{
				FOutput Out;
				Out.Spec = Item->AsObject();
				const auto& Spec = *Out.Spec;
				Out.Id = Str(Spec, TEXT("id"));
				Out.Alias = Str(Spec, TEXT("alias"));
				Out.Name = Spec.HasField(TEXT("member")) ? Str(Spec, TEXT("member")) : Query.IsVisual() ? Pascal(Out.Alias) : Out.Alias;
				if (!Query.IsVisual())
				{
					Out.Base = Str(Spec, TEXT("type"));
					Out.bNullable = Out.Base.RemoveFromEnd(TEXT("?"));
					Out.Choices = AllKinds();
				}
				else
				{
					const auto From = Query.Source(Spec);
					const FString Sum = Str(Spec, TEXT("aggregate"));
					const bool bCount = Sum == TEXT("COUNT"), bLength = Flag(Spec, TEXT("length"));
					Out.Base = bCount || bLength ? TEXT("int64") : Sum == TEXT("AVG") ? TEXT("double") : From.Kind;
					Out.bOptional = Sum.IsEmpty() ? From.bNullable || bLength : !bCount;
					Out.bNullable = Out.bOptional || Flag(Spec, TEXT("nullable"));
					Out.bHidden = Flag(Spec, TEXT("hidden"));
					if (Out.Base == TEXT("text")) Out.Choices = From.Column && From.Column->Type == TEXT("JSON") ? TArray<FString>{TEXT("json"), TEXT("text")} : TArray<FString>{TEXT("text"), TEXT("localized")};
					else if (Out.Base == TEXT("int64")) Out.Choices = {TEXT("int64"), TEXT("int32"), TEXT("bool")};
					else Out.Choices = {Out.Base};
				}
				const FString Pin = Str(Spec, TEXT("pin")), Type = Query.IsVisual() ? Str(Spec, TEXT("type")) : FString();
				Out.Kind = !Pin.IsEmpty() ? Pin : !Type.IsEmpty() ? Type : Out.Base;
				Result.Add(MoveTemp(Out));
			}
			return Result;
		}

		/** Why the contract cannot be used now. The checks that need no tool come first, so typing answers at once. */
		FString Issue()
		{
			const auto Query = Current();
			if (!Query) return {};
			if (!Query->Notice.IsEmpty()) return TEXT("The schema changed and this query was repaired. Check it in Queries and accept it first.");
			if (TitleOf(*Query).TrimStartAndEnd().IsEmpty()) return TEXT("Give the Blueprint node a display name.");
			if (VersionOf(*Query) < 1) return TEXT("Enter a positive whole number for the contract version.");
			const FString Struct = RowOf(*Query);
			bool bStruct = Struct.Len() > 1 && Struct[0] == 'F' && Struct[1] >= 'A' && Struct[1] <= 'Z';
			for (const TCHAR Letter : Struct) bStruct &= Letter < 128 && (FChar::IsAlnum(Letter) || Letter == '_');
			if (!bStruct) return TEXT("Use an Unreal struct name such as FMissionListRow.");
			const auto Budget = BudgetOf(*Query);
			if (Budget->HasField(TEXT("max_rows")) && Int(*Budget, TEXT("max_rows")) < 1) return TEXT("Enter a whole number of at least 1 as the row limit.");
			if (Str(*Budget, TEXT("class")) == TEXT("frame") && Int(*Budget, TEXT("max_rows")) > FrameRows) return FString::Printf(TEXT("A frame query may return at most %d rows."), FrameRows);
			TSet<FString> Names;
			for (const auto& Out : Outputs(*Query))
			{
				if (Out.bHidden) continue;
				bool bName = !Out.Name.IsEmpty() && Out.Name.Len() <= 64 && Out.Name[0] < 128 && FChar::IsAlpha(Out.Name[0]);
				for (const TCHAR Letter : Out.Name) bName &= Letter < 128 && (FChar::IsAlnum(Letter) || Letter == '_');
				if (!bName) return TEXT("Use a member name such as MissionTitle for ") + Out.Alias + TEXT(".");
				if (Names.Contains(Out.Name.ToLower())) return TEXT("Give each output a unique name. Pin names ignore case.");
				Names.Add(Out.Name.ToLower());
			}
			if (!Query->Problem.IsEmpty()) return Query->Problem;
			if (Query->Cost && Str(*Budget, TEXT("class")) == TEXT("frame"))
				if (const auto Costs = Strings(*Query->Cost, TEXT("problems")); !Costs.IsEmpty())
					return TEXT("The preview flags this frame query. ") + Costs[0] + (Member(*Query->Cost, TEXT("fix")) ? TEXT(" The cost check in Queries proposes an index.") : TEXT(""));
			FString Error;
			for (const auto& Input : Query->Inputs)
				if (!W.Queries.Bound(*Input, Error)) return Error;
			return RanFor == SignOf(*Query) ? Mismatch : FString();
		}

		static FString SignOf(const FOpenQuery& Query) { return Query.Signature() + (Query.Contract ? Compact(Query.Contract->TryGetField(TEXT("columns"))) : FString()); }

		/** The game refuses a query whose rows do not fit its pins, so run it once with the test values. */
		void Try()
		{
			const auto Query = Current();
			if (!Query || Query->bCommand || Query->IsChecking() || RanFor == SignOf(*Query) || !Issue().IsEmpty()) return;
			RanFor = SignOf(*Query);
			Mismatch.Reset();
			W.Later(TEXT("bp rows"), TEXT("query_preview"), Query->Request(), [this, Sign = RanFor](const TSharedPtr<FJsonObject>& Reply, const FString&)
			{
				const auto Wrong = Reply && Sign == RanFor ? Member(*Reply, TEXT("wrong")) : nullptr;
				if (!Wrong || Wrong->Values.IsEmpty()) return;
				Mismatch = Wrong->Values.CreateConstIterator()->Value->AsString();
				if (W.Tab == TEXT("bp")) Repaint();
			});
		}

		// Drawing

		FWidget Status()
		{
			const auto Query = Current();
			if (!Query) return None();
			const FString Error = Issue();
			if (!Error.IsEmpty()) return Text(Error, TEXT("gold clip"));
			const int32 Shown = Outputs(*Query).FilterByPredicate([](const FOutput& Out) { return !Out.bHidden; }).Num();
			return Text(FString::Printf(TEXT("Source · %s / %d output%s"), *Query->Id, Shown, Shown == 1 ? TEXT("") : TEXT("s")), TEXT("clip"));
		}

		void Repaint()
		{
			for (const TCHAR* Part : {TEXT("bpCanvas"), TEXT("bpNotice"), TEXT("bpIssue")}) W.RedrawPart(Part);
			const auto Query = Current();
			const bool bBroken = !Issue().IsEmpty();
			for (const TCHAR* Id : {TEXT("contract"), TEXT("contract:preview")}) W.SetDisabled(Id, bBroken);
			W.SetDisabled(TEXT("saveQuery"), bBroken || !Query || !Query->IsPending());
			Try();
		}

		/** The contract as the last valid edit left it, for the real node. */
		FString ContractJson(const FOpenQuery& Query) const
		{
			if (!Query.Contract) return {};
			const auto Shown = Copy(*Query.Contract);
			if (Query.IsVisual())
			{
				// Names follow the typing. Types and pins wait for the tool.
				for (const auto& Item : Items(*Shown, TEXT("columns")))
					if (const auto Spec = Query.Output(Str(*Item->AsObject(), TEXT("id"))); Spec && Spec->HasField(TEXT("member"))) Item->AsObject()->SetStringField(TEXT("member"), Str(*Spec, TEXT("member")));
				Shown->RemoveField(TEXT("visual"));
			}
			return UEFJsonLibrary::JsonObjectToString(FEFJsonObject(Shown));
		}

		FWidget Drawing()
		{
			const auto Query = Current();
			if (!Query) return None();
			FString Error;
			const auto& Pins = Model.Pins(W.Project.Profile, ContractJson(*Query), Error);
			const auto Side = [](const FString& Words, const FString& Kind, bool bRight) -> FItems
			{
				const FWidget Ball = Dot(LookOf(Kind).Color, 9);
				const FItem Name = Clip(Text(Words, TEXT("clip")));
				return bRight ? FItems{Name, Ball} : FItems{Ball, Name};
			};
			const auto Line = [](FItems Left, const FItems& Right)
			{
				Left.Add(Grow());
				Left.Append(Right);
				return Slot({}, Left);
			};
			const auto Box = [this](const TCHAR* Id, FVector2f At, float Width, const TCHAR* Bar, const FString& Title)
			{
				FNode Result;
				Result.Id = Id;
				Result.At = At;
				Result.Width = Width;
				Result.HeadColor = Style::Color(Bar);
				Result.Head = {Ic(TEXT("bp")), Clip(Text(Title, TEXT("bold clip")))};
				Result.Act = FString(TEXT("node:")) + Id;
				Result.bControl = true;
				Result.bPick = Node == Id;
				return Result;
			};

			FNode Start = Box(TEXT("start"), FVector2f(24, 64), 142, TEXT("#772936"), TEXT("Begin Play"));
			Start.Slots = {Line({}, Side(TEXT("Execute"), TEXT("exec"), true))};

			const bool bFrame = Str(*BudgetOf(*Query), TEXT("class")) == TEXT("frame");
			const FString Title = TitleOf(*Query).TrimStartAndEnd();
			FNode Call = Box(TEXT("query"), FVector2f(217, 64), 240, TEXT("#1b558c"), (Title.IsEmpty() ? TEXT("Untitled") : Title) + (bFrame ? TEXT(" · Immediate") : TEXT(" · Async")));
			TArray<const Graph::FPin*> Ins, Outs;
			for (const auto& Pin : Pins) (Pin.bInput ? Ins : Outs).Add(&Pin);
			int32 Done = 1, Rows = 3;
			for (int32 I = 0; I < FMath::Max(Ins.Num(), Outs.Num()); ++I)
			{
				FItems Left, Right;
				if (Ins.IsValidIndex(I))
				{
					FString Words = Ins[I]->Name;
					for (const auto& Input : Query->Inputs)
						if (!Ins[I]->bNull && Str(*Input, TEXT("name")) == Words) Words += TEXT(" · ") + W.Queries.Value(*Input).Get(TEXT("NULL"));
					Left = Side(Words, Ins[I]->Kind, false);
				}
				if (Outs.IsValidIndex(I))
				{
					if (Outs[I]->Name == TEXT("On Success")) Done = I;
					if (Outs[I]->Kind == TEXT("rows")) Rows = I;
					Right = Side(Outs[I]->Name + (Outs[I]->bArray ? TEXT(" [ ]") : TEXT("")), Outs[I]->Kind, true);
				}
				Call.Slots.Add(Line(Left, Right));
			}

			FCanvas Data;
			Data.Id = TEXT("bpCanvas");
			Data.Scale = Scale;
			Data.bCenter = true;
			Data.Nodes = {Start, Call};
			const auto Middle = [](int32 Slot) { return 113.f + 28 * Slot; };
			TArray<FWire> Wires;
			const auto Wire = [&Wires](TArray<FVector2f> Path, const TCHAR* Color) { FWire New; New.Path = MoveTemp(Path); New.Color = Style::Color(Color); New.Width = 2.4f; Wires.Add(New); };
			Wire({{151, 113}, {180, 113}, {200, 113}, {232, 113}}, TEXT("#eee"));
			if (IsMany(*Query))
			{
				FNode Loop = Box(TEXT("loop"), FVector2f(535, 64), 180, TEXT("#535967"), TEXT("For Each Loop"));
				Loop.Slots = {Line(Side(TEXT("Exec"), TEXT("exec"), false), Side(TEXT("Loop Body"), TEXT("exec"), true)), Line(Side(TEXT("Array"), TEXT("rows"), false), {}),
					Line({}, Side(TEXT("Element"), TEXT("rows"), true)), Line({}, Side(TEXT("Completed"), TEXT("exec"), true))};
				FNode Row = Box(TEXT("row"), FVector2f(500, 250), 247, TEXT("#19746f"), TEXT("Break ") + RowOf(*Query));
				Row.Slots = {Line(Side(TEXT("Row"), TEXT("rows"), false), {})};
				for (const auto& Pin : Pins)
				{
					if (Pin.bInput || Pin.Id.IsEmpty() || Pin.bNull) continue;
					const bool bNull = Pins.ContainsByPredicate([&Pin](const Graph::FPin& Other) { return Other.bNull && Other.Id == Pin.Id; });
					FItems Member = {Grow(), Colored(FString(LookOf(Pin.Kind).Title) + (bNull ? TEXT("?") : TEXT("")), LookOf(Pin.Kind).Color)};
					Member.Append(Side(Pin.Name, Pin.Kind, true));
					Row.Slots.Add(Slot({}, Member));
				}
				Data.Nodes.Append({Loop, Row});
				Wire({{442, Middle(Done)}, {504, Middle(Done)}, {488, 113}, {550, 113}}, TEXT("#eee"));
				Wire({{442, Middle(Rows)}, {504, Middle(Rows)}, {488, 141}, {550, 141}}, TEXT("#80c5ff"));
				Wire({{700, 169}, {758, 169}, {758, 232}, {700, 232}, {640, 232}, {575, 232}, {515, 232}, {470, 232}, {470, 299}, {515, 299}}, TEXT("#80c5ff"));
			}
			float Bottom = 0;
			for (const FNode& One : Data.Nodes) Bottom = FMath::Max(Bottom, One.At.Y + NodeHeight(One.Slots.Num()));
			Data.Size = FVector2f(754, FMath::Max(490.f, Bottom + 40));
			Data.Wires = [Wires] { return Wires; };
			return Canvas(Data);
		}

		static FWidget Colored(const FString& Words, const TCHAR* Color)
		{
			FFlex Shape;
			Shape.Ink = Style::Color(Color);
			Shape.Gap = 0;
			return Flex({Text(Words, TEXT("small"))}, Shape);
		}

		// The right panel

		FWidget ContractSection(const FOpenQuery& Query)
		{
			const auto Budget = BudgetOf(Query);
			const FString Class = Str(*Budget, TEXT("class")), Error = const_cast<FBlueprintScreen*>(this)->Issue();
			FInput Short;
			Short.MaxLength = 64;
			FInput Raise;
			Raise.Label = TEXT("Contract version");
			Raise.Tip = TEXT("Increment for a breaking change");
			FInput Fixed;
			Fixed.bDisabled = Query.bCommand;
			Fixed.Tip = Query.bCommand ? TEXT("A command always has the command budget.") : TEXT("");
			TArray<FOption> Classes = {{TEXT("frame"), TEXT("Frame")}, {TEXT("interaction"), TEXT("Interaction")}, {TEXT("background"), TEXT("Background")}};
			if (Query.bCommand) Classes = {{TEXT("command"), TEXT("Command")}};
			static const TMap<FString, FString> About = {{TEXT("start"), TEXT("Begin when the session is ready.")},
				{TEXT("query"), TEXT("These are the pins of the real node. No matches return empty arrays.")},
				{TEXT("loop"), TEXT("Read one row at a time after the query completes.")},
				{TEXT("row"), TEXT("Make a struct with these members and put Map SQL Row to Struct before it. A ? marks a value that can be NULL.")}};
			return Section(TEXT("Blueprint contract"), {
				Field(TEXT("Node name"), Input(TEXT("bp:name"), TitleOf(Query), Short)), Field(TEXT("Row struct"), Input(TEXT("bp:row"), RowOf(Query), Short)),
				Field(TEXT("Version"), Number(TEXT("bp:version"), VersionOf(Query) > 0 ? LexToString(VersionOf(Query)) : FString(), Raise)),
				Field(TEXT("Budget"), Select(TEXT("bp:budget"), Classes, Class, Fixed)),
				Field(TEXT("Row limit"), Number(TEXT("bp:maxRows"), Int(*Budget, TEXT("max_rows")) > 0 ? LexToString(Int(*Budget, TEXT("max_rows"))) : FString())),
				Btn(TEXT("saveQuery"), TEXT("Save query"), TEXT("save"), TEXT("primary"), TEXT("Write this query and its contract into the draft"), !Error.IsEmpty() || !Query.IsPending()),
				Bar({Btn(TEXT("contract"), TEXT("Export contract"), TEXT("download"), TEXT(""), {}, !Error.IsEmpty()), Btn(TEXT("contract:reset"), TEXT("Reset"), TEXT("undo"), TEXT("clear"), TEXT("Reset node and output mapping"))}),
				W.Live(TEXT("bpIssue"), [this]() -> FWidget
				{
					const FString Now = Issue();
					if (Now.IsEmpty()) return None();
					return Now.Contains(TEXT("Raise the version")) ? Col({Notice(Now, TEXT("warn")), Btn(TEXT("vqVersion"), TEXT("Raise the version"), TEXT("plus"), TEXT(""))}, 11) : Notice(Now, TEXT("warn"));
				}),
				P(About.FindRef(Node), TEXT("small mute"))});
		}

		FWidget ParameterSection(const FOpenQuery& Query)
		{
			FItems Lines;
			for (const auto& Input : Query.Inputs)
			{
				const FString Name = Str(*Input, TEXT("name"));
				const auto Spec = Query.Param(Name);
				FInput Tick;
				if (Str(*Input, TEXT("type")) == TEXT("bytes")) { Tick.bDisabled = true; Tick.Tip = TEXT("Bytes cannot have a default."); }
				Lines.Add(Field(TEXT(":") + Name, W.Queries.Control(*Input)));
				Lines.Add(Check(TEXT("bp:default:") + Name, TEXT("Export as default"), Spec && Spec->HasField(TEXT("default")), Tick));
			}
			if (Lines.IsEmpty()) Lines.Add(P(TEXT("This query has no inputs. Choose a filter in Queries."), TEXT("small mute")));
			else Lines.Add(P(TEXT("These values test the query. A value becomes the pin’s default only when it is ticked."), TEXT("small mute")));
			return Section(TEXT("Parameters"), Lines);
		}

		FWidget OutputSection(const FOpenQuery& Query)
		{
			FItems Lines;
			const auto List = Outputs(Query);
			const FString Why = Query.IsVisual() ? FString() : FString(TEXT("The SQL decides which outputs there are and their order."));
			for (int32 I = 0; I < List.Num(); ++I)
			{
				const FOutput& Out = List[I];
				const auto Tool = [&](const TCHAR* Act, const TCHAR* Icon, const TCHAR* Tip, bool bOff) { return Btn(FString(Act) + Out.Alias, {}, Icon, TEXT("clear icon mini"), Why.IsEmpty() ? FString(Tip) : Why, bOff || !Why.IsEmpty()); };
				FInput Null;
				Null.Label = Out.Alias + TEXT(" nullable");
				Null.bDisabled = Out.bOptional;
				Null.Tip = Out.bOptional ? TEXT("This column can be NULL.") : TEXT("");
				FItems Head = {Clip(Text(Out.Alias, Out.bHidden ? TEXT("mono small mute clip") : TEXT("mono small clip"))), Grow(), Tool(TEXT("pinUp:"), TEXT("up"), TEXT("Move up"), !I),
					Tool(TEXT("pinDown:"), TEXT("down"), TEXT("Move down"), I == List.Num() - 1), Tool(TEXT("pinShow:"), TEXT("eye"), Out.bHidden ? TEXT("Show this output") : TEXT("Hide this output"), false)};
				if (Out.bHidden)
				{
					Head.Add(Tag(TEXT("Hidden")));
					Lines.Add(Row(Head, 4));
					continue;
				}
				Head.Add(Check(TEXT("bp:nullable:") + Out.Alias, TEXT("Nullable"), Out.bNullable, Null));
				FInput Name;
				Name.Label = Out.Alias + TEXT(" pin name");
				Name.MaxLength = 64;
				FInput Kind;
				Kind.Label = Out.Alias + TEXT(" pin type");
				TArray<FOption> Kinds;
				for (const FString& Choice : Out.Choices) Kinds.Add({Choice, LookOf(Choice).Title});
				Lines.Add(Col({Row(Head, 4), Row({Grow(Input(TEXT("bp:pin:") + Out.Alias, Out.Name, Name)), Fixed(Select(TEXT("bp:type:") + Out.Alias, Kinds, Out.Kind, Kind), 88)})}, 7));
			}
			if (List.IsEmpty()) Lines.Add(P(TEXT("This command returns no rows."), TEXT("small mute")));
			Lines.Add(P(Query.IsVisual() ? TEXT("Each SQL alias maps to a typed member. Edit the visual query to change its projection. Scratch SQL stays separate.") :
				TEXT("Each SQL alias maps to a typed member. The SQL decides which outputs there are and their order."), TEXT("small mute")));
			return Section(TEXT("Output pins"), Lines);
		}

		// Editing

		/** Changes the open copy. The control's name says what: "name", "type:credits", "default:minimum". */
		bool Edit(FOpenQuery& Query, const FString& Part, const FString& Value)
		{
			FString What = Part, Of;
			Part.Split(TEXT(":"), &What, &Of);
			auto& Doc = Query.Edited();
			if (What == TEXT("name")) Doc.SetStringField(TEXT("node"), Value.TrimStartAndEnd());
			else if (What == TEXT("row")) Doc.SetStringField(TEXT("row"), Value.TrimStartAndEnd());
			else if (What == TEXT("version"))
			{
				const int32 Version = FCString::Atoi(*Value);
				if (Version == 1 && Query.IsVisual()) Doc.RemoveField(TEXT("version"));
				else Doc.SetNumberField(TEXT("version"), Version);
			}
			else if (What == TEXT("maxRows"))
			{
				const auto Budget = BudgetOf(Query);
				Budget->SetNumberField(TEXT("max_rows"), FCString::Atoi(*Value));
				Doc.SetObjectField(TEXT("budget"), Budget);
				LimitBefore = 0;
			}
			else if (What == TEXT("budget")) SetBudget(Query, Value);
			else if (What == TEXT("default")) SetDefault(Query, Of, Value == TEXT("true"));
			else
			{
				const auto All = Outputs(Query);
				const auto* Out = All.FindByPredicate([&Of](const FOutput& Item) { return Item.Alias == Of; });
				if (!Out) return false;
				if (What == TEXT("pin")) SetName(Query, *Out, Value);
				else if (What == TEXT("type")) SetKind(Query, *Out, Value);
				else if (What == TEXT("nullable")) SetNullable(Query, *Out, Value == TEXT("true"));
				else return false;
			}
			return true;
		}

		static void SetName(const FOpenQuery& Query, const FOutput& Out, const FString& Name)
		{
			if (Name.Equals(Query.IsVisual() ? Pascal(Out.Alias) : Out.Alias, ESearchCase::CaseSensitive)) Out.Spec->RemoveField(TEXT("member"));
			else Out.Spec->SetStringField(TEXT("member"), Name);
		}

		static void SetKind(const FOpenQuery& Query, const FOutput& Out, const FString& Kind)
		{
			const bool bFiner = Kind == TEXT("localized") || Kind == TEXT("json");
			if (bFiner) Out.Spec->SetStringField(TEXT("pin"), Kind);
			else Out.Spec->RemoveField(TEXT("pin"));
			if (!Query.IsVisual()) Out.Spec->SetStringField(TEXT("type"), (bFiner ? FString(TEXT("text")) : Kind) + (Out.bNullable ? TEXT("?") : TEXT("")));
			else if (bFiner || Kind == Out.Base) Out.Spec->RemoveField(TEXT("type"));
			else Out.Spec->SetStringField(TEXT("type"), Kind);
		}

		static void SetNullable(const FOpenQuery& Query, const FOutput& Out, bool bNullable)
		{
			if (!Query.IsVisual()) Out.Spec->SetStringField(TEXT("type"), Out.Base + (bNullable ? TEXT("?") : TEXT("")));
			else if (bNullable) Out.Spec->SetBoolField(TEXT("nullable"), true);
			else Out.Spec->RemoveField(TEXT("nullable"));
		}

		/** A frame query is measured with one set of values on every build. The test values are that set. */
		void SetBudget(FOpenQuery& Query, const FString& Class)
		{
			const auto Budget = BudgetOf(Query);
			const int32 Limit = Int(*Budget, TEXT("max_rows"));
			Budget->SetStringField(TEXT("class"), Class);
			const bool bFrame = Class == TEXT("frame");
			if (bFrame && Limit > FrameRows) LimitBefore = Limit;
			if (!bFrame)
			{
				if (LimitBefore) Budget->SetNumberField(TEXT("max_rows"), LimitBefore);
				LimitBefore = 0;
				Budget->RemoveField(TEXT("fixtures"));
			}
			Query.Edited().SetObjectField(TEXT("budget"), Budget);
			FString Error;
			if (bFrame && !Query.UseFixture(Error)) W.Fail(Error);
			W.SetValue(TEXT("bp:maxRows"), LexToString(Int(*BudgetOf(Query), TEXT("max_rows"))));
		}

		void SetDefault(FOpenQuery& Query, const FString& Name, bool bOn)
		{
			const auto Spec = Query.Param(Name);
			if (!Spec) return;
			// The value in the field stays, also when the default that filled it goes away.
			const auto* Input = Query.Inputs.FindByPredicate([&Name](const auto& Item) { return Str(*Item, TEXT("name")) == Name; });
			if (Input && !W.Queries.Values.Contains(Name)) W.Queries.Values.Add(Name, W.Queries.Value(**Input));
			Spec->RemoveField(TEXT("default"));
			if (bOn) StoreDefault(Query, Name, *Spec);
		}

		void KeepDefault(FOpenQuery& Query, const FString& Name)
		{
			if (const auto Spec = Query.Param(Name); Spec && Spec->HasField(TEXT("default"))) StoreDefault(Query, Name, *Spec);
		}

		void StoreDefault(FOpenQuery& Query, const FString& Name, FJsonObject& Spec)
		{
			const auto* Input = Query.Inputs.FindByPredicate([&Name](const auto& Item) { return Str(*Item, TEXT("name")) == Name; });
			FString Error;
			const auto Cell = Input ? W.Queries.Bound(**Input, Error) : nullptr;
			if (!Cell) { if (!Error.IsEmpty()) W.Fail(Error); return; }
			const FString Type = Str(*Cell, TEXT("type")), Value = Str(*Cell, TEXT("value"));
			if (Type == TEXT("null")) Spec.SetField(TEXT("default"), MakeShared<FJsonValueNull>());
			else if (Type == TEXT("text")) Spec.SetStringField(TEXT("default"), Value);
			else if (Str(**Input, TEXT("type")) == TEXT("bool")) Spec.SetBoolField(TEXT("default"), Value == TEXT("1"));
			else Spec.SetField(TEXT("default"), MakeShared<FJsonValueNumberString>(Value));
		}

		void Move(FOpenQuery& Query, const FString& Alias, int32 Way)
		{
			FCells List = Items(Query.Edited(), TEXT("columns"));
			const int32 At = List.IndexOfByPredicate([&Alias](const auto& Item) { return Str(*Item->AsObject(), TEXT("alias")) == Alias; });
			if (!Query.IsVisual() || !List.IsValidIndex(At) || !List.IsValidIndex(At + Way)) return;
			List.Swap(At, At + Way);
			Query.Edited().SetArrayField(TEXT("columns"), List);
			Query.Changed();
			W.Redraw();
		}

		void Show(FOpenQuery& Query, const FString& Alias)
		{
			for (const FOutput& Out : Outputs(Query))
			{
				if (Out.Alias != Alias) continue;
				if (!Query.ShowOutput(Out.Id, Out.bHidden)) { W.Fail(TEXT("The query needs at least one output field.")); return; }
				Query.Changed();
				W.Redraw();
				return;
			}
		}

		bool Save(FOpenQuery& Query)
		{
			const FString Error = Issue();
			if (!Error.IsEmpty()) { W.Fail(Error); return false; }
			if (!Query.Save()) return false;
			W.Redraw();
			W.Tell(FString::Printf(TEXT("Saved %s in the draft."), *Query.Id));
			return true;
		}

		void Contract(FOpenQuery& Query, const FString& What)
		{
			if (What == TEXT("reset"))
			{
				auto& Doc = Query.Edited();
				for (const TCHAR* Part : {TEXT("node"), TEXT("row")}) Doc.RemoveField(Part);
				if (Query.IsVisual()) Doc.RemoveField(TEXT("budget"));
				// Nothing but the contract knows the types of handwritten SQL, so they stay.
				for (const auto& Item : Items(Doc, TEXT("columns")))
					for (const TCHAR* Part : {TEXT("member"), TEXT("pin"), TEXT("type"), TEXT("nullable")})
						if (Query.IsVisual() || FCString::Strcmp(Part, TEXT("type"))) Item->AsObject()->RemoveField(Part);
				for (const auto& Item : Items(Doc, Query.IsVisual() ? TEXT("filters") : TEXT("parameters"))) Item->AsObject()->RemoveField(TEXT("default"));
				Query.Changed();
				W.Redraw();
				return;
			}
			const FString Error = Issue();
			if (!Error.IsEmpty()) { W.Fail(Error); return; }
			const auto Reply = W.Call(TEXT("contract_text"), Json({{TEXT("contract"), Query.Contract.ToSharedRef()}}));
			if (!Reply) return;
			const FString Code = Str(*Reply, TEXT("text"));
			if (What == TEXT("preview"))
			{
				W.Modal(TEXT("Blueprint contract · ") + Query.Id, {P(TEXT("Read-only preview of the query and its pin mapping. The SQL is a separate file. Use Export query in Queries to save it."), TEXT("small mute")),
					Pre(Code.TrimEnd()), Btn(TEXT("contract"), TEXT("Export contract"), TEXT("download"), TEXT("primary"))}, TEXT("wide"));
				return;
			}
			FString Path;
			if (!W.Outside.SaveFile(TEXT("Export contract"), FPaths::ProjectSavedDir(), Query.Id + TEXT(".contract.json"), TEXT("Contract (*.contract.json)|*.contract.json"), Path)) return;
			if (FFileHelper::SaveStringToFile(Code, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) W.Tell(TEXT("Exported ") + FPaths::GetCleanFilename(Path) + TEXT("."));
			else W.Fail(TEXT("Could not write ") + Path + TEXT("."));
		}

		// Unreal's Blueprint editor

		void Add(FOpenQuery& Query)
		{
			FString Reason;
			const FString Title = TEXT("Add to Blueprint"), Json = Query.Contract ? UEFJsonLibrary::JsonObjectToString(FEFJsonObject(Query.Contract)) : FString();
			const auto Ready = Query.IsPending() ? Graph::EReady::NotPublished : Graph::Check(W.Bench.GetSourceDirectory(), W.Project.Profile, Query.Id, Json, Reason);
			if (Query.IsPending()) Reason = TEXT("A Blueprint uses the published query. Save and publish your changes first.");
			if (Ready == Graph::EReady::NotRegistered)
			{
				W.Modal(Title, {P(Reason), Wrap({Btn(TEXT("dismiss"), TEXT("Cancel")), Btn(TEXT("bpRegister"), TEXT("Register project"), TEXT("link"), TEXT("primary"))})});
				return;
			}
			if (Ready == Graph::EReady::NotPublished)
			{
				W.Modal(Title, {P(Reason), Wrap({Btn(TEXT("dismiss"), TEXT("Cancel")), Btn(TEXT("tab:sync"), TEXT("Review changes"), TEXT("fork"), TEXT("primary"))})});
				return;
			}
			Places.Reset();
			TArray<TPair<FString, UEdGraph*>> Open;
			for (UEdGraph* One : W.Outside.OpenGraphs ? W.Outside.OpenGraphs() : Graph::OpenGraphs())
				Open.Add({One->GetTypedOuter<UBlueprint>()->GetName() + TEXT(" · ") + FName::NameToDisplayString(One->GetName(), false), One});
			Open.Sort([](const auto& A, const auto& B) { return A.Key < B.Key; });
			FItems Lines;
			if (Open.IsEmpty()) Lines.Add(P(TEXT("No Blueprint is open. Open one in Unreal, or create a new one here."), TEXT("small mute")));
			else Lines.Add(P(TEXT("Choose a graph that is open in Unreal."), TEXT("small mute")));
			for (const auto& One : Open) Lines.Add(LinkRow(FString::Printf(TEXT("bpInto:%d"), Places.Add(One.Value)), One.Key, TEXT("bp")));
			Lines.Add(Field(TEXT("New Blueprint"), Input(TEXT("#bpName"), TEXT("BP_") + Pascal(Query.Id))));
			Lines.Add(Field(TEXT("Folder"), Input(TEXT("#bpFolder"), W.Recall(TEXT("bp folder"), TEXT("/Game/Blueprints")))));
			Lines.Add(P(TEXT("The new Actor Blueprint runs the query on Begin Play."), TEXT("small mute")));
			Lines.Add(ModalBtns(TEXT("bpNew"), TEXT("Create Blueprint")));
			W.Modal(Title, Lines);
		}

		void RegisterProject(FOpenQuery& Query)
		{
			FString Error;
			if (!Graph::Register(W.Bench.GetSourceDirectory(), Error)) { W.Fail(Error); return; }
			W.CloseModal();
			Add(Query);
		}

		void ShowNode(const UObject& New) { W.Outside.ShowNode ? W.Outside.ShowNode(New) : Graph::Show(New); }

		void Placed(const FOpenQuery& Query, UEdGraphNode* New, const FString& Error)
		{
			if (!New) { W.Fail(Error); return; }
			W.CloseModal();
			ShowNode(*New);
			const auto* Blueprint = New->GetTypedOuter<UBlueprint>();
			W.Tell(FString::Printf(TEXT("Added %s to %s."), *TitleOf(Query), Blueprint ? *Blueprint->GetName() : TEXT("the graph")));
		}

		void Place(const FOpenQuery& Query, int32 Index)
		{
			auto* Target = Places.IsValidIndex(Index) ? Places[Index].Get() : nullptr;
			if (!Target) { W.Fail(TEXT("This Blueprint is closed. Open it and try again.")); return; }
			FString Error;
			Placed(Query, Graph::Place(*Target, W.Project.Profile, Query.Id, Error), Error);
		}

		void Create(const FOpenQuery& Query)
		{
			const FString Folder = W.Value(TEXT("#bpFolder"));
			FString Error;
			auto* New = Graph::Create(Folder, W.Value(TEXT("#bpName")), W.Project.Profile, Query.Id, Error);
			if (New) W.Remember(TEXT("bp folder"), Folder);
			Placed(Query, New, Error);
		}

		void FindUses(const FOpenQuery& Query)
		{
			W.Busy(TEXT("Searching Blueprints"), [this, Id = Query.Id]
			{
				FString Error;
				UESQLCodegen::FindSQLUses(W.Project.Profile, Id, Uses, Error);
				FItems Lines;
				if (Uses.IsEmpty()) Lines.Add(P(TEXT("No Blueprint and no generated C++ struct uses this query. Names that a graph computes at run time cannot be found."), TEXT("small mute")));
				for (int32 I = 0; I < Uses.Num(); ++I)
				{
					const auto& Use = Uses[I];
					if (Use.Graph.IsEmpty()) Lines.Add(Row({Ic(TEXT("code")), Clip(Text(Use.Title, TEXT("mono small clip"))), Grow(), Tag(TEXT("C++"))}));
					else Lines.Add(LinkRow(FString::Printf(TEXT("bpOpen:%d"), I), Use.Asset.GetAssetName() + TEXT(" · ") + FName::NameToDisplayString(Use.Graph, false), TEXT("bp"), Use.Asset.ToString()));
				}
				if (!Error.IsEmpty()) Lines.Add(Notice(Error, TEXT("warn")));
				Lines.Add(Wrap({Btn(TEXT("dismiss"), TEXT("Done"), {}, TEXT("primary"))}));
				W.Modal(TEXT("Uses · ") + Id, Lines);
			});
		}

		void OpenUse(int32 Index)
		{
			if (!Uses.IsValidIndex(Index)) return;
			const UObject* Target = Uses[Index].Node.Get();
			if (!Target) { W.Fail(TEXT("This node is gone. Search again.")); return; }
			W.CloseModal();
			ShowNode(*Target);
		}
	};

	const FScreenEntry BlueprintEntry(TEXT("bp"), [](FWindow& W) { return MakeShared<FBlueprintScreen>(W); });
}
}
