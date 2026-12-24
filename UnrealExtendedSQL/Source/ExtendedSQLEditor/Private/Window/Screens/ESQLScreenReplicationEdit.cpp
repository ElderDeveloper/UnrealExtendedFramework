// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "Window/Screens/ESQLScreenReplication.h"

#include "Async/ParallelFor.h"
#include "Dom/JsonObject.h"
#include "ESQLAudiences.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace ESQL::Window
{
namespace
{
	int32 CompareNames(const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive); }

	/** Parents before their children, "[]" before "*" before names, names by their letters. */
	bool Before(const FGrant& A, const FGrant& B)
	{
		for (int32 I = 0; I < FMath::Min(A.Path.Num(), B.Path.Num()); ++I)
		{
			const FPathPart &X = A.Path[I], &Y = B.Path[I];
			if (X == Y) continue;
			const auto Rank = [](const FPathPart& Part) { return Part.Kind == FPathPart::EKind::Item ? 0 : Part.Kind == FPathPart::EKind::Any ? 1 : 2; };
			return Rank(X) != Rank(Y) ? Rank(X) < Rank(Y) : CompareNames(X.Name, Y.Name) < 0;
		}
		return A.Path.Num() != B.Path.Num() ? A.Path.Num() < B.Path.Num() : CompareNames(A.Type, B.Type) < 0;
	}

	const TCHAR* TypeName(const FJsonValue& Value)
	{
		switch (Value.Type)
		{
		case EJson::Object: return TEXT("object");
		case EJson::Array: return TEXT("array");
		case EJson::Number: return TEXT("number");
		case EJson::Boolean: return TEXT("boolean");
		case EJson::Null: return TEXT("null");
		default: return TEXT("string");
		}
	}

	TSharedPtr<FJsonValue> ParseCell(const FESQLValue& Value)
	{
		TArray<TSharedPtr<FJsonValue>> Root;
		if (Value.Type != EESQLType::Text || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("[") + Value.TextValue + TEXT("]")), Root) || Root.Num() != 1) return nullptr;
		return Root[0];
	}

	/** Walks one JSON value and names every place in it. Where the rule says "any key", all keys share one place. */
	class FPlaces
	{
	public:
		FPlaces(const FString& Column, const FRule& Rule)
		{
			At.Column = Column;
			for (const FGrant& Grant : Rule.Grants)
			{
				if (Grant.Column != Column) continue;
				FGrant Prefix{Column};
				for (const FPathPart& Part : Grant.Path)
				{
					if (Part.Kind == FPathPart::EKind::Any) AnyKey.Add(PathName(Prefix.Path));
					Prefix.Path.Add(Part);
				}
			}
		}

		void Walk(const FJsonValue& Value, TFunctionRef<void(const FGrant&)> Visit)
		{
			At.Type = TypeName(Value);
			Visit(At);
			if (Value.Type == EJson::Array)
			{
				At.Path.Add(FPathPart::Item());
				for (const auto& Item : Value.AsArray()) Walk(*Item, Visit);
				At.Path.Pop();
			}
			else if (Value.Type == EJson::Object)
			{
				const bool bAny = !AnyKey.IsEmpty() && AnyKey.Contains(PathName(At.Path));
				for (const auto& Pair : Value.AsObject()->Values)
				{
					At.Path.Add(bAny ? FPathPart::Any() : FPathPart::Key(FString(Pair.Key)));
					Walk(*Pair.Value, Visit);
					At.Path.Pop();
				}
			}
		}

	private:
		FGrant At;
		TSet<FString> AnyKey;
	};

	/** The root and the objects in an array have no line of their own, unless the rule limits them. */
	bool HasLine(const FGrant& Place) { return !Place.IsLimit() || (!Place.Path.IsEmpty() && (Place.Type == TEXT("array") || Place.Path.Last().Kind != FPathPart::EKind::Item)); }
}

TArray<FFieldLine> FindFields(const FVisibility& From, const FString& Table, const TArray<FString>& Columns, const FRule& Rule, bool& bOutCut)
{
	TArray<FFieldLine> Result;
	const auto* Image = From.Rows(Table);
	bOutCut = false;
	if (!Image || From.IsPublic(Table)) return Result;
	for (const FString& Column : Columns)
	{
		TSet<FString> Ids;
		TArray<FFieldLine> Lines;
		const auto Add = [&](const FGrant& Place)
		{
			bool bNew = false;
			Ids.FindOrAdd(Place.Id(), &bNew);
			if (!bNew) Lines.Add({FGrant{Place.Column, Place.Path, Place.Type}});
		};
		for (const FGrant& Grant : Rule.Grants) if (Grant.Column == Column) Add(Grant);
		const int32 Index = Image->Columns.IndexOfByKey(Column);
		FPlaces Places(Column, Rule);
		for (int32 Row = 0; Index != INDEX_NONE && Row < FMath::Min(Image->Rows.Num(), FieldRows); ++Row)
			if (const auto Value = ParseCell(Image->Rows[Row][Index])) Places.Walk(*Value, [&](const FGrant& Place) { if (HasLine(Place)) Add(Place); });
		Lines.Sort([](const FFieldLine& A, const FFieldLine& B) { return Before(A.Place, B.Place); });
		Result.Append(MoveTemp(Lines));
		bOutCut = Image->Rows.Num() > FieldRows;
	}
	return Result;
}

TMap<FString, int32> CountFields(const FSeen& Seen, const FRule& Rule)
{
	TMap<FString, int32> Result;
	for (int32 Index = 0; Index < Seen.Columns.Num(); ++Index)
	{
		if (!Seen.Json[Index]) continue;
		TArray<TMap<FString, int32>> Parts;
		Parts.SetNum(FMath::DivideAndRoundUp(Seen.Rows.Num(), PartRows));
		ParallelFor(Parts.Num(), [&](int32 Part)
		{
			FPlaces Places(Seen.Columns[Index], Rule);
			for (int32 I = Part * PartRows; I < FMath::Min(Seen.Rows.Num(), (Part + 1) * PartRows); ++I)
			{
				const auto Value = Seen.Rows[I].IsShown(Index) ? ParseCell(Seen.Rows[I].Values[Index]) : nullptr;
				if (!Value) continue;
				TSet<FString> Here;
				Places.Walk(*Value, [&Here](const FGrant& Place) { if (!Place.IsLimit()) Here.Add(Place.Id()); });
				for (const FString& Id : Here) ++Parts[Part].FindOrAdd(Id);
			}
		});
		for (const auto& Part : Parts) for (const auto& Item : Part) Result.FindOrAdd(Item.Key) += Item.Value;
	}
	return Result;
}

FString RuleValue(const FString& Id, const FString& Version, const TArray<FString>& Inputs)
{
	return Id.IsEmpty() ? FString() : Id + TEXT("|") + Version + TEXT("|") + FString::Join(Inputs, TEXT(","));
}

bool FReplicationScreen::Act(const FString& Name, const FString& Key, const FString& Sub)
{
	if (Name == TEXT("rulesFor")) { Show(Key); return true; }
	if (Name == TEXT("policy")) { if (CanLeave(TEXT("policy:") + Key)) Show(Key); return true; }
	if (W.Tab != TEXT("net")) return false;
	if (Name == TEXT("net-format")) { bGrid = Key == TEXT("Table"); W.RedrawPart(TEXT("body")); return true; }
	if (Name == TEXT("net-fold"))
	{
		const FString Id = W.PolicyTable + (Sub.IsEmpty() ? Key : Key + TEXT(":") + Sub);
		if (!Folded.Remove(Id)) Folded.Add(Id);
		Search.Reset();
		W.SetValue(TEXT("#pathSearch"), FString());
		W.RedrawPart(TEXT("net fields"));
		return true;
	}
	if (Name == TEXT("policyExport")) { Export(); return true; }
	if (Name == TEXT("policyText")) { ShowText(); return true; }
	if (Name == TEXT("policyTextSave")) { SaveText(); return true; }
	if (Name == TEXT("resetPolicy")) { Drop(); Save(Visible->Published(W.PolicyTable)); return true; }
	if (Name == TEXT("ruleDiscard")) { Drop(); W.CloseModal(); W.Dispatch(Next); return true; }
	if (Name == TEXT("viewerSetup")) { Chosen = Visible->Source(); ShowViewers(); return true; }
	if (Name == TEXT("viewerGroup"))
	{
		const FString Group = W.Value(TEXT("#viewerGroupName")).TrimStartAndEnd();
		if (Group.IsEmpty() || Chosen.Groups.ContainsByPredicate([&Group](const auto& Item) { return Item.Key == Group; })) { W.Fail(TEXT("Enter the name of a new group, for example guild.")); return true; }
		Chosen.Groups.Emplace(Group, FString());
		W.SetValue(TEXT("#viewerGroupName"), FString());
		ShowViewers();
		return true;
	}
	if (Name == TEXT("viewerSave"))
	{
		Chosen.Groups.RemoveAll([](const auto& Item) { return Item.Value.IsEmpty(); });
		if (!Visible->SetSource(Chosen)) { W.Fail(TEXT("Choose a table with players and the column with their IDs.")); return true; }
		W.Remember(TEXT("viewers ") + W.Project.Profile, Chosen.Write());
		Viewer = Visible->Person(TEXT("?")).Id;
		Forget();
		W.CloseModal();
		W.Redraw();
		return true;
	}
	return false;
}

void FReplicationScreen::OnInput(const FString& Id, const FString& Value)
{
	if (Id != TEXT("#pathSearch")) return;
	Search = Value;
	W.RedrawPart(TEXT("net fields"));
}

void FReplicationScreen::OnChange(const FString& Id, const FString& Value)
{
	FString Kind = Id, Name;
	Id.Split(TEXT(":"), &Kind, &Name);
	const bool bOn = Value == TEXT("true");
	if (Id == TEXT("bind:viewer"))
	{
		Viewer = Value;
		W.Remember(TEXT("viewer ") + W.Project.Profile, Value);
		Heavy([this] { Forget(); W.RedrawPart(TEXT("body")); });
	}
	else if (Id == TEXT("bind:policyTable"))
	{
		if (CanLeave(TEXT("policy:") + Value)) Show(Value);
		else W.RedrawPart(TEXT("details")); // The list shows the open table again.
	}
	else if (Id == TEXT("bind:viewerTable")) { Chosen = Visible->Suggest(W, Value); ShowViewers(); }
	else if (Id == TEXT("bind:viewerId")) Chosen.Id = Value;
	else if (Id == TEXT("bind:viewerName")) Chosen.Name = Value;
	else if (Id.StartsWith(TEXT("bind:viewerGroup:")))
	{
		const FString Group = Id.Mid(17);
		if (auto* Found = Chosen.Groups.FindByPredicate([&Group](const auto& Item) { return Item.Key == Group; })) Found->Value = Value;
	}
	if (IsLocked() || W.HasModal()) return;
	TArray<FString> Order;
	for (const FColumnInfo& Column : Table()->Columns) Order.Add(Column.Name);
	const auto* Column = Table()->Column(Name);
	const bool bJson = Column && Column->Type == TEXT("JSON");
	if (Id == TEXT("bind:scope")) Edit([&](FRule& Rule) { Rule.Audience = Value; });
	else if (Id == TEXT("bind:rule")) Edit([&](FRule& Rule)
	{
		TArray<FString> Parts;
		Value.ParseIntoArray(Parts, TEXT("|"), false);
		Rule.RuleId = Parts.IsValidIndex(0) ? Parts[0] : FString();
		Rule.RuleVersion = Parts.IsValidIndex(1) ? Parts[1] : FString(TEXT("1"));
		Rule.RuleInputs.Reset();
		if (Parts.IsValidIndex(2)) Parts[2].ParseIntoArray(Rule.RuleInputs, TEXT(","));
	});
	else if (Id == TEXT("bind:follow")) Edit([&](FRule& Rule) { Rule.Parent = Value; Rule.ParentColumn.Reset(); });
	else if (Id == TEXT("bind:followBy")) Edit([&](FRule& Rule) { Rule.ParentColumn = Value; });
	else if (Id == TEXT("bind:rowRule")) Edit([&](FRule& Rule) { Rule.Rows = Value; });
	else if (Kind == TEXT("net-map")) Edit([&](FRule& Rule) { if (Name == TEXT("owner")) Rule.Owner = Value; else Rule.SetGroup(Name, Value); });
	else if (Id == TEXT("net-version")) Edit([&](FRule& Rule) { Rule.Version = Value.TrimStartAndEnd(); });
	else if (Kind == TEXT("allowed") || Kind == TEXT("net-enable")) Edit([&](FRule& Rule) { Rule.SetGate(Name, bOn ? TEXT("everyone") : ServerOnly, Order, bJson); });
	else if (Kind == TEXT("net-column")) Edit([&](FRule& Rule) { Rule.SetGate(Name, Value, Order, bJson); });
	else if (Kind == TEXT("net-path") || Kind == TEXT("net-grant") || Kind == TEXT("net-parent"))
	{
		const auto* Line = Known.Fields.FindByPredicate([&Name](const FFieldLine& Item) { return Item.Place.Id().Equals(Name, ESearchCase::CaseSensitive); });
		if (!Line) return;
		FGrant Grant = Line->Place;
		Grant.Audience = Kind != TEXT("net-path") ? Value : bOn ? FString(TEXT("everyone")) : FString(ServerOnly);
		Edit([&](FRule& Rule) { Rule.SetGrant(Grant); });
	}
}

/** Fills in the column of an owner or a group that the rule now needs, when only one column of the table can be it. The user sees it beside the audience. */
void FReplicationScreen::Complete(FRule& Rule) const
{
	const FPeopleSource& Players = Visible->Source();
	const FTableInfo& Info = *Table();
	TSet<FString> Used = {Rule.Audience};
	for (const auto& Gate : Rule.Gates) Used.Add(Gate.Value);
	for (const FGrant& Grant : Rule.Grants) Used.Add(Grant.Audience);
	const auto Ready = [&Info](const FColumnInfo& Column) { return Column.Type == TEXT("TEXT") && (Column.bIndexed || Column.bUnique || (!Info.Keys.IsEmpty() && Info.Keys[0] == Column.Name)); };
	const auto Only = [&](TFunctionRef<bool(const FColumnInfo&)> Fits)
	{
		FString Found;
		for (const FColumnInfo& Column : Info.Columns)
		{
			if (!Ready(Column) || !Fits(Column)) continue;
			if (!Found.IsEmpty()) return FString();
			Found = Column.Name;
		}
		return Found;
	};
	if (Rule.Audience == TEXT("same_as"))
	{
		if (Rule.ParentColumn.IsEmpty() && !Rule.Parent.IsEmpty())
			for (const FColumnInfo& Column : Info.Columns) if (Column.RefTable == Rule.Parent && Rule.ParentColumn.IsEmpty()) Rule.ParentColumn = Column.Name;
		return;
	}
	const auto IsOwner = [&](const FColumnInfo& Column) { return Info.Name == Players.Table ? Column.Name == Players.Id : Column.RefTable == Players.Table && Column.RefColumn == Players.Id; };
	for (const FString& Group : Visible->GroupNames())
	{
		if (!Used.Contains(Group) || !Rule.Group(Group).IsEmpty()) continue;
		const auto* Source = Players.Groups.FindByPredicate([&Group](const auto& Item) { return Item.Key == Group; });
		FString Column = Source ? Only([&](const FColumnInfo& Item) { return Item.Name == Source->Value; }) : FString();
		// Without a column of its own the row belongs to the group of its owner.
		if (Column.IsEmpty() && !(Rule.Owner.IsEmpty() ? Only(IsOwner) : Rule.Owner).IsEmpty()) { Column = TEXT("$owner"); Used.Add(TEXT("owner")); }
		Rule.SetGroup(Group, Column);
	}
	if (Used.Contains(TEXT("owner")) && Rule.Owner.IsEmpty()) Rule.Owner = Only(IsOwner);
}

/** Does the work now, or behind a label when the open table is so large that the user would wonder. */
void FReplicationScreen::Heavy(TFunction<void()> Work)
{
	if (bWorking || !Table() || Table()->Rows <= 5 * PartRows) { Work(); return; }
	W.Busy(TEXT("Working out what arrives"), [this, Work = MoveTemp(Work)]
	{
		TGuardValue<bool> Guard(bWorking, true);
		Work();
	});
}

void FReplicationScreen::Edit(TFunctionRef<void(FRule&)> Change)
{
	FRule New = Rule();
	Change(New);
	Complete(New);
	const FString Text = New.Write();
	int32 Version = 0;
	FESQLPolicyIssue Issue;
	// Anything but a number would break the file's JSON, and its place would be lost.
	if (!LexTryParseString(Version, *New.Version) || Version < 1 || LexToString(Version) != New.Version) Issue = {W.PolicyTable, TEXT("version"), TEXT("Enter a whole number from 1.")};
	else Issue = Visible->Check(W.PolicyTable, Text);
	Drop();
	if (!Known.bRule && Text.Equals(Default().Write(), ESearchCase::CaseSensitive)) { W.Redraw(); return; } // Nothing was said about this table yet.
	if (!Issue.Reason.IsEmpty())
	{
		// The change can break a table that follows this one. Say its name.
		if (Issue.Table != W.PolicyTable) Issue.Reason = Issue.Table + TEXT(": ") + Issue.Reason;
		Pending = MoveTemp(New);
		Problem = MoveTemp(Issue);
		W.Redraw();
		return;
	}
	Heavy([this, New, Text]
	{
		if (!Save(Text)) { Pending = New; Problem = {W.PolicyTable, FString(), W.Message()}; W.Redraw(); }
	});
}

/** One undo step. An empty text removes the file. */
bool FReplicationScreen::Save(const FString& Text)
{
	const FString Table = W.PolicyTable, Old = Visible->Text(Table);
	if (Text.Equals(Old, ESearchCase::CaseSensitive)) { Forget(); W.Redraw(); return true; }
	const auto Nullable = [](const FString& Words) -> TSharedRef<FJsonValue> { return Words.IsEmpty() ? StaticCastSharedRef<FJsonValue>(MakeShared<FJsonValueNull>()) : MakeShared<FJsonValueString>(Words); };
	const auto Request = Json({{TEXT("path"), TEXT("policies/") + Table + TEXT(".policy.json")}, {TEXT("table"), Table}, {TEXT("limit"), 1}});
	Request->SetField(TEXT("text"), Nullable(Text));
	Request->SetField(TEXT("expected"), Nullable(Old));
	const auto Reply = W.Call(TEXT("file_save"), Request);
	if (!Reply) return false;
	Visible->SetText(Table, Text, Str(*Reply, TEXT("revision")));
	Forget();
	W.Redraw();
	return true;
}

void FReplicationScreen::Drop()
{
	Pending.Reset();
	Problem = {};
	Forget();
}

void FReplicationScreen::Show(const FString& NewTable)
{
	W.CloseModal();
	Drop();
	Search.Reset();
	W.PolicyTable = NewTable;
	Heavy([this] { W.Go(TEXT("net")); });
}

bool FReplicationScreen::CanLeave(const FString& Command)
{
	if (!Pending) return true;
	if (Command == TEXT("save")) { W.Fail(Problem.Reason); return false; }
	Next = Command;
	W.Modal(TEXT("Discard unfinished rule?"), {P(TEXT("The rule of ") + W.PolicyTable + TEXT(" is not complete, so it was not saved. ") + Problem.Reason),
		Row({Grow(), Btn(TEXT("dismiss"), TEXT("Stay")), Btn(TEXT("ruleDiscard"), TEXT("Discard rule"), {}, TEXT("danger"))})});
	return false;
}

void FReplicationScreen::ShowText()
{
	const FString Text = Pending || !Known.bRule ? Rule().Write() : Visible->Text(W.PolicyTable);
	FInput Options;
	Options.Label = TEXT("Rule as text");
	Options.Class = TEXT("nowrap");
	W.Modal(TEXT("Rule as text · ") + W.PolicyTable, {P(TEXT("The game reads exactly this file. An empty text removes the rule."), TEXT("mute")),
		TextArea(TEXT("#policyText"), Text, 20, Options), ModalBtns(TEXT("policyTextSave"), TEXT("Save rule"))}, TEXT("wide"));
}

void FReplicationScreen::SaveText()
{
	FString Text = W.Value(TEXT("#policyText")).Replace(TEXT("\r\n"), TEXT("\n"));
	if (Text.TrimStartAndEnd().IsEmpty()) Text.Reset();
	else
	{
		if (!Text.EndsWith(TEXT("\n"))) Text.AppendChar('\n');
		FRule Read;
		FString Error;
		const bool bRead = FRule::Read(Text, Read, Error);
		if (bRead && Read.Table != W.PolicyTable) { W.Fail(TEXT("The rule must name its own table, ") + W.PolicyTable + TEXT(".")); return; }
		const FESQLPolicyIssue Issue = Visible->Check(W.PolicyTable, Text);
		if (!Issue.Reason.IsEmpty() || !bRead)
		{
			W.Fail(Issue.Reason.IsEmpty() ? Error : (Issue.Table == W.PolicyTable || Issue.Table.IsEmpty() ? FString() : Issue.Table + TEXT(" · ")) + (Issue.Field.IsEmpty() ? FString() : Issue.Field + TEXT(": ")) + Issue.Reason);
			return;
		}
	}
	const auto OldPending = Pending;
	const auto OldProblem = Problem;
	Drop();
	if (Save(Text)) { W.CloseModal(); return; }
	Pending = OldPending;
	Problem = OldProblem;
}

void FReplicationScreen::ShowViewers()
{
	TArray<FOption> Tables, Columns, Names = {{FString(), TEXT("Same as the ID")}};
	for (const FTableInfo& Item : W.Project.Tables) Tables.Add(Item.Name);
	if (const auto* Info = W.Project.Table(Chosen.Table)) for (const FColumnInfo& Column : Info->Columns) if (Column.Type != TEXT("JSON")) Columns.Add(Column.Name);
	Names.Append(Columns);
	FItems Items = {P(TEXT("The preview looks at the draft as one of your players. Choose where they are. The rules themselves do not change."), TEXT("mute")),
		Field(TEXT("Players"), Select(TEXT("bind:viewerTable"), Tables, Chosen.Table)), Field(TEXT("Player ID"), Select(TEXT("bind:viewerId"), Columns, Chosen.Id)),
		Field(TEXT("Shown name"), Select(TEXT("bind:viewerName"), Names, Chosen.Name))};
	for (const FString& Group : Visible->GroupNames())
		if (!Chosen.Groups.ContainsByPredicate([&Group](const auto& Item) { return Item.Key == Group; })) Chosen.Groups.Emplace(Group, FString());
	TArray<FOption> Groups = {{FString(), TEXT("No column")}};
	Groups.Append(Columns);
	for (const auto& Group : Chosen.Groups) Items.Add(Field(TEXT("Group ") + Group.Key, Select(TEXT("bind:viewerGroup:") + Group.Key, Groups, Group.Value)));
	FInput Options;
	Options.Hint = TEXT("guild");
	Options.Label = TEXT("New group");
	Items.Add(Field(TEXT("New group"), Row({Grow(Input(TEXT("#viewerGroupName"), W.Value(TEXT("#viewerGroupName")), Options)), Btn(TEXT("viewerGroup"), TEXT("Add"), TEXT("plus"), TEXT(""))})));
	Items.Add(ModalBtns(TEXT("viewerSave"), TEXT("Use these players")));
	W.Modal(TEXT("Test viewers"), Items);
}

void FReplicationScreen::Export()
{
	FString Path;
	const FString Text = Visible->Text(W.PolicyTable);
	if (Text.IsEmpty() || !W.Outside.SaveFile(TEXT("Export rule"), FPaths::ProjectSavedDir(), W.PolicyTable + TEXT(".policy.json"), TEXT("Replication rule (*.policy.json)|*.policy.json"), Path)) return;
	if (FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) W.Tell(TEXT("Exported ") + Path);
	else W.Fail(TEXT("Could not write ") + Path);
}
}
