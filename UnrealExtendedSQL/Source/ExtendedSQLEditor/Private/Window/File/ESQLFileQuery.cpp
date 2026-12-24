// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESQLFile.h"

/** The query page of an opened file. It is the page of the project with its own open queries. Only the answers come from here:
 * Tools/esql_file_query.py reads the version that is shown, with its unsaved edits. */
namespace ESQL::Window
{
using namespace File;

class FFileGuest::FQueries final : public IQuerySource
{
public:
	explicit FQueries(FFileGuest& In) : Guest(In) { Fill(); }
	virtual ~FQueries() override { for (const FString& Slot : Slots) Guest.W.Drop(Slot); }

	/** The tables of the shown version. A new revision tells the page that its answers are old. */
	void Fill()
	{
		Shown = FProject();
		Shown.Title = Guest.Title;
		Shown.SQLite = Guest.SQLite;
		Shown.Revision = FString::Printf(TEXT("file %d"), Guest.Now.Id);
		Shown.Json = MakeShared<FJsonObject>();
		for (const FRelation& From : Guest.Relations)
		{
			FTableInfo& To = Shown.Tables.AddDefaulted_GetRef();
			To.Name = From.Name;
			To.Reason = Locked();
			To.bWorld = true;
			To.Rows = static_cast<int32>(FMath::Clamp<int64>(From.Count, 0, MAX_int32));
			To.Keys = From.Keys;
			To.Json = MakeShared<FJsonObject>();
			for (const FColumn& Item : From.Columns)
			{
				FColumnInfo& Column = To.Columns.AddDefaulted_GetRef();
				Column.Name = Item.Name;
				Column.Type = Item.Type == TEXT("BLOB") && Item.Declared.IsEmpty() ? FString() : Item.Type; // It can hold anything.
				Column.Declared = Item.Declared;
				Column.bKey = Item.Key > 0;
				Column.bRequired = Item.bRequired || Item.Name.Equals(From.Alias, ESearchCase::CaseSensitive);
				Column.Json = MakeShared<FJsonObject>();
			}
			Refer(From, To);
		}
		if (!Shown.Table(Base)) Base = Guest.Now.View.Table;
	}

	virtual const FProject& Project() const override { return Shown; }

	virtual TSharedPtr<FJsonObject> Call(const FString& Action, const TSharedPtr<FJsonObject>& Request, FString* OutError) override
	{
		FString Error;
		TSharedPtr<FJsonObject> Reply;
		if (Guest.Bench.Run(TEXT("db_query"), Wrap(Action, Request), Reply, Error)) return Reply;
		if (OutError) *OutError = Error;
		else Guest.W.Fail(Error);
		return nullptr;
	}

	virtual void Later(const FString& Slot, const FString& Action, const TSharedRef<FJsonObject>& Request, FDone Done, double Delay) override
	{
		Slots.Add(Name(Slot));
		Guest.W.Later(Name(Slot), TEXT("db_query"), Wrap(Action, Request), MoveTemp(Done), Delay, false, &Guest.Bench);
	}

	virtual void Drop(const FString& Slot) override { Guest.W.Drop(Name(Slot)); }
	virtual FString Locked() const override { return TEXT("Belongs to a project"); }
	virtual bool IsShown() const override { return Guest.Tab == TEXT("query") && Guest.W.GetGuest().Get() == &Guest; }
	virtual void Show() override { Guest.Tab = TEXT("query"); Guest.Redraw(); }
	virtual FString& Query() override { return Open; }
	virtual FString& Table() override { return Base; }

private:
	FFileGuest& Guest;
	FProject Shown;
	FString Open, Base;
	TSet<FString> Slots;

	/** Every foreign key whose table exists, as in the overview of a project. One of a single column belongs to the column too. */
	void Refer(const FRelation& From, FTableInfo& To) const
	{
		TMap<int32, TArray<const FLink*>> Groups;
		for (const FLink& Link : From.Links) Groups.FindOrAdd(Link.Id).Add(&Link);
		FCells References;
		for (const auto& [Id, Group] : Groups)
		{
			const auto* Parent = Guest.Relations.FindByPredicate([&](const FRelation& Each) { return Each.Name.Equals(Group[0]->Target, ESearchCase::IgnoreCase); });
			if (!Parent) continue;
			TArray<FString> Columns, Target;
			for (const FLink* Link : Group)
			{
				Columns.Add(Link->From);
				Target.Add(!Link->To.IsEmpty() ? Link->To : Parent->Keys.IsValidIndex(Link->Seq) ? Parent->Keys[Link->Seq] : FString());
			}
			References.Add(MakeShared<FJsonValueObject>(Json({{TEXT("columns"), Columns}, {TEXT("table"), Parent->Name}, {TEXT("target"), Target}})));
			auto* Column = Columns.Num() > 1 ? nullptr : To.Columns.FindByPredicate([&](const FColumnInfo& Each) { return Each.Name.Equals(Columns[0], ESearchCase::CaseSensitive); });
			if (!Column) continue;
			Column->RefTable = Parent->Name;
			Column->RefColumn = Target[0];
		}
		To.Json->SetArrayField(TEXT("references"), References);
	}

	static FString Name(const FString& Slot) { return TEXT("db query ") + Slot; }

	TSharedRef<FJsonObject> Wrap(const FString& Action, const TSharedPtr<FJsonObject>& Request) const
	{
		return Guest.Ask({{TEXT("do"), Action}, {TEXT("ask"), Request ? Request.ToSharedRef() : MakeShared<FJsonObject>()}});
	}
};

IScreen& FFileGuest::QueryPage()
{
	if (!Queries)
	{
		Queries = MakeShared<FQueries>(*this);
		QueryScreen = MakeQueryScreen(W, Queries.ToSharedRef());
		QueryScreen->Opened();
	}
	return *QueryScreen;
}

void FFileGuest::RefreshQueries() { if (Queries) Queries->Fill(); }
}
