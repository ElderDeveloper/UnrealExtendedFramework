// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#include "ESGContent.h"
#include "ESGContentInstall.h"
#include "ESGWorkbench.h"
#include "ESQLSession.h"
#include "Misc/SecureHash.h"

namespace ESG::Content
{
	// Guards the readers while a worker uses them. A module that leaves waits for it.
	static FRWLock ReaderLock;
	static TMap<FString,FReader>& Readers()
	{
		static TMap<FString,FReader> All;
		return All;
	}

	bool Register(const FString& Feature, const FReader& Reader)
	{
		check(IsInGameThread());
		if (!Id(Feature) || !Reader.Tables || !Reader.Read || Readers().Contains(Feature)) return false;
		for (const FKind& Kind : Reader.Kinds)
			if (!Kind.Name || !Kind.Install || !Kind.Has || Find(Kind.Name))
			{
				UE_LOG(LogExtendedSQLGameplay,Error,TEXT("%s registers a kind of content that is incomplete or belongs to another feature."),*Feature);
				return false;
			}
		FWriteScopeLock Lock(ReaderLock);
		Readers().Add(Feature,Reader);
		return true;
	}
	void Unregister(const FString& Feature)
	{
		check(IsInGameThread());
		FWriteScopeLock Lock(ReaderLock);
		Readers().Remove(Feature);
	}
	const FKind* Find(const FString& Kind)
	{
		for (const auto& Pair : Readers())
			for (const FKind& Known : Pair.Value.Kinds) if (Kind.Equals(Known.Name,ESearchCase::CaseSensitive)) return &Known;
		return nullptr;
	}
	TArray<const FKind*> Kinds()
	{
		TArray<const FKind*> All;
		for (const auto& Pair : Readers()) for (const FKind& Kind : Pair.Value.Kinds) All.Add(&Kind);
		All.Sort([](const FKind& L, const FKind& R) { return L.Order != R.Order ? L.Order < R.Order : FCString::Strcmp(L.Name,R.Name) < 0; });
		return All;
	}

	// ---- Records

	static FString Digest(const void* Bytes, int32 Size)
	{
		uint8 Hash[16];
		FMD5 Md5;
		Md5.Update(static_cast<const uint8*>(Bytes),Size);
		Md5.Final(Hash);
		return BytesToHex(Hash,8).ToLower();
	}

	TSharedRef<FRow> FRecord::Body() const
	{
		const FUTF8ToTCHAR Text(Stored.GetData(),Stored.Num());
		return Parse(FString(Text.Length(),Text.Get()));
	}

	FPlace FRecord::Find(const FString& Path) const
	{
		const TPair<FString,FPlace>* Best = nullptr;
		for (const auto& Part : Parts)
			if (Path.StartsWith(Part.Key,ESearchCase::CaseSensitive) && (!Best || Part.Key.Len() > Best->Key.Len()) &&
				(Path.Len() == Part.Key.Len() || FString(TEXT(".[| ")).Contains(Path.Mid(Part.Key.Len(),1)))) Best = &Part;
		FPlace Out = Best ? Best->Value : Place;
		FString Rest = Best ? Path.Mid(Best->Key.Len()) : Path;
		if (Out.Field.IsEmpty()) Rest.RemoveFromStart(TEXT("."));
		else if (!Best && !Rest.IsEmpty()) Rest = TEXT(".") + Rest;
		Out.Field += Rest;
		return Out;
	}

	FList FContent::Summary() const
	{
		struct FGroup { FString Table, Field, Reason; TArray<FString> Keys; int32 Count = 0; };
		TArray<FGroup> Groups;
		TMap<FString,int32> Known;
		for (const FNotice& Notice : Notices)
		{
			// The same column of many rows is one line. Positions in lists say nothing here.
			FString Field;
			bool bIndex = false;
			for (const TCHAR Ch : Notice.Place.Field)
			{
				bIndex |= Ch == TEXT('[');
				if (!bIndex) Field += Ch;
				if (Ch == TEXT(']')) { bIndex = false; Field += TEXT("[]"); }
			}
			const FString Line = Notice.Place.Table + TEXT("/") + Field + TEXT("/") + Notice.Reason;
			int32* At = Known.Find(Line);
			if (!At)
			{
				At = &Known.Add(Line,Groups.Num());
				Groups.Add({Notice.Place.Table,Field,Notice.Reason});
			}
			FGroup& Group = Groups[*At];
			++Group.Count;
			if (Group.Keys.Num() < 8) Group.Keys.AddUnique(Notice.Place.Key);
		}
		FList Out;
		for (const FGroup& Group : Groups)
		{
			auto Row = MakeShared<FRow>();
			Row->SetStringField(TEXT("table"),Group.Table);
			if (!Group.Field.IsEmpty()) Row->SetStringField(TEXT("field"),Group.Field);
			Row->SetStringField(TEXT("reason"),Group.Reason);
			Row->SetNumberField(TEXT("count"),Group.Count);
			FList Keys;
			for (const FString& Key : Group.Keys) Keys.Add(MakeShared<FJsonValueString>(Key));
			Row->SetArrayField(TEXT("keys"),Keys);
			Out.Add(MakeShared<FJsonValueObject>(Row));
		}
		return Out;
	}

	// ---- Rows

	bool IsEmpty(const FRow& Row, const TCHAR* Field)
	{
		const auto V = Row.TryGetField(Field);
		if (!V || V->Type == EJson::Null) return true;
		return (V->Type == EJson::String && V->AsString().IsEmpty()) || (V->Type == EJson::Array && V->AsArray().IsEmpty()) ||
			(V->Type == EJson::Object && V->AsObject()->Values.IsEmpty());
	}
	void Copy(const FRow& From, FRow& To, const TCHAR* Fields)
	{
		TArray<FString> Names;
		FString(Fields).ParseIntoArrayWS(Names);
		for (const FString& Name : Names)
		{
			FString Mine = Name, Theirs = Name;
			Name.Split(TEXT(">"),&Mine,&Theirs);
			if (!IsEmpty(From,*Mine)) To.SetField(Theirs,Clone(From.TryGetField(Mine)));
		}
	}

	int64 RevisionOf(const FJsonObject& Root, const TCHAR* Feature, const TCHAR* Family, const FString& Id)
	{
		const auto* Row = Held(Root,Feature,Family,Id);
		return Row ? Int(*Row,TEXT("revision")) : 0;
	}
	const TCHAR* Audience(const FRow& Row)
	{
		const FString Seen = Str(Row,TEXT("seen_by"));
		return Seen == TEXT("owner") ? TEXT("holder") : Seen == TEXT("server") ? TEXT("host") : TEXT("all");
	}
	FString Flat(const FString& Text, const TCHAR* Default)
	{
		FString Out;
		for (const TCHAR Ch : Text.ToLower())
			if ((Ch >= TEXT('a') && Ch <= TEXT('z')) || (Ch >= TEXT('0') && Ch <= TEXT('9'))) Out += Ch;
			else if (!Out.IsEmpty() && !Out.EndsWith(TEXT("_"))) Out += TEXT('_');
		while (Out.RemoveFromEnd(TEXT("_"))) {}
		Out.LeftInline(64);
		return Id(Out) ? Out : FString(Default);
	}
	FString SubjectOf(const FString& Event)
	{
		static const TMap<FString,FString> Wholes = {{TEXT("dialogue_started"),TEXT("dialogue")},{TEXT("dialogue_ended"),TEXT("dialogue")},{TEXT("dialogue_completed"),TEXT("dialogue")},
			{TEXT("dialogue_option_selected"),TEXT("dialogue")},{TEXT("dialogue_rolled"),TEXT("dialogue")},{TEXT("quest_step_done"),TEXT("quest_id")},{TEXT("quest_step_skipped"),TEXT("quest_id")},
			{TEXT("quest_rewarded"),TEXT("quest_id")},{TEXT("quest_reward_paid"),TEXT("quest_id")},{TEXT("object_used"),TEXT("definition")},{TEXT("state_changed"),TEXT("definition")}};
		const FString* Whole = Wholes.Find(Event);
		return Whole ? *Whole : FString(TEXT("subject"));
	}
	void SetSubject(const FRow& Authored, FRow& Pattern, bool bFilter)
	{
		if (IsEmpty(Authored,TEXT("subject"))) return;
		const FString Field = SubjectOf(Str(Authored,TEXT("event")));
		(bFilter || Field != TEXT("subject") ? Ensure(Pattern,TEXT("filter")) : Pattern).SetField(Field,Authored.TryGetField(TEXT("subject")));
	}
	static bool AboutMembers(const FRow& Row) { return Json(Row).Contains(TEXT("\"@member\""),ESearchCase::CaseSensitive); }
	FList ForMembers(FList Steps, const TCHAR* Group)
	{
		// A step about the world stays between them. It must not happen once for every member.
		FList Out;
		TSharedPtr<FRow> Each;
		for (const FValue& Step : Steps)
		{
			if (Step->Type != EJson::Object || !AboutMembers(*Step->AsObject()))
			{
				Out.Add(Step);
				Each.Reset();
				continue;
			}
			if (!Each)
			{
				Each = MakeShared<FRow>();
				Each->SetStringField(TEXT("do"),TEXT("rule_each"));
				Each->SetStringField(TEXT("group"),Group);
				Each->SetBoolField(TEXT("skip_refused"),true);
				Out.Add(MakeShared<FJsonValueObject>(Each));
			}
			FList Own = Arr(*Each,TEXT("steps"));
			Own.Add(Step);
			Each->SetArrayField(TEXT("steps"),Own);
		}
		return Out;
	}
	TSharedPtr<FRow> ForAnyMember(const TSharedPtr<FRow>& When, const TCHAR* Group)
	{
		if (!When || !AboutMembers(*When)) return When;
		auto Any = MakeShared<FRow>();
		Any->SetObjectField(TEXT("each"),When);
		Any->SetStringField(TEXT("group"),Group);
		Any->SetNumberField(TEXT("at_least"),1);
		return Any;
	}
	FValue Branch(const TSharedRef<FRow>& When, FList Then, FList Else)
	{
		auto Row = MakeShared<FRow>();
		Row->SetObjectField(TEXT("when"),When);
		Row->SetArrayField(TEXT("then"),MoveTemp(Then));
		if (Else.Num()) Row->SetArrayField(TEXT("else"),MoveTemp(Else));
		return MakeShared<FJsonValueObject>(Row);
	}

	FScribe::FTable& FScribe::Table(const TCHAR* Name) { return Tables.FindOrAdd(Name); }
	const TArray<TSharedRef<FRow>>& FScribe::Rows(const TCHAR* Name) { return Table(Name).Rows; }
	const TArray<const FRow*>& FScribe::Index(const TCHAR* Name, const TCHAR* Column, const FString& Value)
	{
		static const TArray<const FRow*> None;
		FTable& Known = Table(Name);
		auto* By = Known.By.Find(Column);
		if (!By)
		{
			By = &Known.By.Add(Column);
			for (const auto& Row : Known.Rows)
				if (Row->HasTypedField<EJson::String>(Column)) By->FindOrAdd(Row->GetStringField(Column)).Add(&*Row);
			for (auto& Pair : *By) Pair.Value.StableSort([](const FRow& L, const FRow& R) { return Num(L,TEXT("sort")) < Num(R,TEXT("sort")); });
		}
		const auto* Found = By->Find(Value);
		return Found ? *Found : None;
	}
	const FRow* FScribe::Find(const TCHAR* Name, const TCHAR* Column, const FString& Value)
	{
		const auto& Found = Index(Name,Column,Value);
		return Found.IsEmpty() ? nullptr : Found[0];
	}
	TArray<const FRow*> FScribe::Of(const TCHAR* Name, const TCHAR* Column, const FString& Value) { return Index(Name,Column,Value); }

	// ---- Definitions

	/** A column that this build cannot read. */
	static const TCHAR* Broken = TEXT("_broken");

	void FScribe::At(const TCHAR* InTable, const FString& Key, const FString& Field)
	{
		// The place before this one belongs to the present definition. This one can be the row of the next.
		Look();
		Place = {InTable,Key,Field};
	}
	void FScribe::Look()
	{
		const FTable* Known = Tables.Find(Place.Table);
		const FRow* const* Row = Known ? Known->Whole.Find(Place.Key) : nullptr;
		if (!Body || !Row || Looked.Contains(Place.Table + TEXT("/") + Place.Key)) return;
		Looked.Add(Place.Table + TEXT("/") + Place.Key);
		TGuardValue<FString> Whole(Place.Field,FString());
		if (const FString Column = Str(**Row,Broken); !Column.IsEmpty()) Refuse(TEXT("unreadable"),Column);
		Follow(**Row);
	}
	void FScribe::Follow(const FRow& Row, bool bNames)
	{
		for (const auto& Pair : Row.Values)
		{
			FInside Deeper(*this,FString(*Pair.Key));
			Follow(Pair.Value,bNames ? FString() : FString(*Pair.Key));
		}
	}
	void FScribe::Follow(const FValue& V, const FString& Field)
	{
		// These hold the words of the project. A field there can be called like anything.
		static const TSet<FString> Lists = {TEXT("words"),TEXT("inputs"),TEXT("calculates"),TEXT("speakers"),TEXT("roles")}, Free = {TEXT("filter"),TEXT("data"),TEXT("desk"),TEXT("shows"),TEXT("display"),TEXT("traits"),TEXT("was"),TEXT("_broken")};
		if (!V || Free.Contains(Field)) return;
		if (V->Type == EJson::Array)
		{
			for (int32 I = 0; I < V->AsArray().Num(); ++I)
			{
				FInside Deeper(*this,I);
				Follow(V->AsArray()[I],V->AsArray()[I] && V->AsArray()[I]->Type == EJson::String ? Field : FString());
			}
		}
		// In these the author has made up the names, and what they stand for is looked at.
		else if (V->Type == EJson::Object) Follow(*V->AsObject(),Lists.Contains(Field));
		else if (const FNamed* Meant = V->Type == EJson::String ? Named.Find(Field) : nullptr) Need(*Meant,V->AsString());
	}
	void FScribe::FollowNames(const FRow& Authored)
	{
		for (const auto& Pair : Authored.Values)
			if (const FNamed* Meant = Pair.Value && Pair.Value->Type == EJson::String ? Named.Find(FString(*Pair.Key)) : nullptr)
			{
				FInside Deeper(*this,FString(*Pair.Key));
				Need(*Meant,Pair.Value->AsString());
			}
	}
	void FScribe::Names(const TCHAR* As, const FString& Id, const FString& Field)
	{
		FInside Deeper(*this,Field);
		if (const FNamed* Meant = Named.Find(As)) Need(*Meant,Id);
	}
	void FScribe::Need(const FNamed& Meant, const FString& Id)
	{
		// The players together and the world are groups that nobody defines.
		if (!Body || Id.IsEmpty() || Looked.Contains(Place.Text()) || (Meant.Kind == TEXT("group") && (Id == TEXT("party") || Id == TEXT("world")))) return;
		Looked.Add(Place.Text());
		if (!Find(*Meant.Table,*Meant.Column,Id)) Content->Records.Last().Needs.Add({Meant.Kind,Id,Place});
	}
	FScribe::FInside::FInside(FScribe& In, const FString& Field) : Scribe(In), Before(In.Place.Field.Len())
	{
		if (Before && !Field.IsEmpty() && Field[0] != TEXT('[')) Scribe.Place.Field += TEXT(".");
		Scribe.Place.Field += Field;
	}
	FScribe::FInside::~FInside() { Scribe.Place.Field.LeftInline(Before,EAllowShrinking::No); }

	FRow& FScribe::Define(const TCHAR* Kind, const FString& Id, const FRow& Row)
	{
		Store();
		Looked.Reset();
		FRecord& Record = Content->Records.AddDefaulted_GetRef();
		Record.Kind = Kind;
		Record.Id = Id;
		Record.Place = Place;
		TArray<FString> Lives;
		for (const auto& Name : Arr(Row,TEXT("was")))
			if (FString Former; Name && Name->TryGetString(Former) && ESG::Id(Former) && (Lives.IsEmpty() || Lives.Last() != Former)) Lives.Add(Former);
		while (Lives.Num() && Lives.Last() == Id) Lives.Pop();
		Lives.Add(Id);
		TArray<FString> Until;
		for (const FString& Name : Lives) { Until.Add(Name); Record.Was.Add({Name,LifeOf(Until)}); }
		Record.Life = Record.Was.Pop().Life;
		Body = MakeShared<FRow>();
		Look();
		return *Body;
	}
	FString LifeOf(const TArray<FString>& Ids)
	{
		if (Ids.Num() < 2) return {};
		const FTCHARToUTF8 Text(*FString::Join(Ids,TEXT("/")));
		return Digest(Text.Get(),Text.Length()).Left(6);
	}
	void FScribe::Formerly(const TArray<FFormer>& Names, const FString& Life)
	{
		if (!Body) return;
		FRecord& Record = Content->Records.Last();
		Record.Was = Names;
		Record.Life = Life;
	}
	void FScribe::Part(const FString& Path, const FString& Field)
	{
		FInside Deeper(*this,Field);
		if (Body) Content->Records.Last().Parts.Emplace(Path,Place);
	}
	void FScribe::Miss(const TCHAR* Reason, const FString& Field)
	{
		FInside Deeper(*this,Field);
		Content->Notices.Add({Place,Reason});
	}
	void FScribe::Skip(const TCHAR* InTable, const FString& Key, const TCHAR* Reason) { Content->Notices.Add({{InTable,Key,FString()},Reason}); }
	static bool Says(const FValue& V, const FString& Event)
	{
		if (!V) return false;
		if (V->Type == EJson::Array) return V->AsArray().ContainsByPredicate([&](const FValue& One) { return Says(One,Event); });
		if (V->Type != EJson::Object) return false;
		const FRow& Row = *V->AsObject();
		const FRow* Note = Str(Row,TEXT("do")) == TEXT("rule_note") ? &Row : Str(Row,TEXT("type")) == TEXT("note") ? Obj(Row,TEXT("params")) : nullptr;
		if (Note && Str(*Note,TEXT("event")) == Event) return true;
		for (const auto& Pair : Row.Values) if (Says(Pair.Value,Event)) return true;
		return false;
	}
	bool FScribe::Reports(const FString& Event) const
	{
		for (const auto& Table : Tables)
			for (const auto& Row : Table.Value.Rows)
				for (const auto& Column : Row->Values) if (Says(Column.Value,Event)) return true;
		return false;
	}
	void FScribe::Refuse(const TCHAR* Reason, const FString& Field)
	{
		FInside Deeper(*this,Field);
		if (!Body) Content->Notices.Add({Place,Reason});
		else if (FRecord& Record = Content->Records.Last(); Record.Refused.Reason.IsEmpty()) Record.Refused = {Place,Reason};
	}
	void FScribe::Finish()
	{
		Look();
		Store();
	}
	void FScribe::Store()
	{
		if (!Body) return;
		FRecord& Record = Content->Records.Last();
		const FTCHARToUTF8 Text(*Json(*Body));
		Record.Stored = TArray<ANSICHAR>(reinterpret_cast<const ANSICHAR*>(Text.Get()),Text.Length());
		Record.Mark = Digest(Record.Stored.GetData(),Record.Stored.Num());
		if (!Record.Life.IsEmpty()) Record.Mark += TEXT(".") + Record.Life;
		Body.Reset();
	}

	// ---- The words of an author

	FString FScribe::Who(const FRow& Authored, const TCHAR* Field, const TCHAR* Default)
	{
		const FString Name = Str(Authored,Field,Default);
		if (const FString* Known = Speaking.Who.Find(Name)) return *Known;
		if (Name == TEXT("world")) return Name;
		Refuse(TEXT("nobody_here"),Field);
		return TEXT("nobody");
	}

	static const TCHAR* Bounds[] = {TEXT("at_least"),TEXT("at_most"),TEXT("is")};

	TSharedPtr<FRow> FScribe::Ask(const FRow& Authored)
	{
		const FString Name = Str(Authored,TEXT("ask"));
		const FWord* Word = Questions.Find(Name);
		if (Word) FollowNames(Authored);
		if (!Word && OwnerOf(Name).IsEmpty() && !Name.StartsWith(TEXT("custom_"),ESearchCase::CaseSensitive))
		{
			Refuse(TEXT("unknown_question"),TEXT("ask"));
			return nullptr;
		}
		const auto Row = Word ? (*Word)(*this,Authored) : MakeShared<FRow>(Authored).ToSharedPtr();
		// Luck is a condition of its own in the runtime.
		if (!Row || !Row->HasField(TEXT("ask"))) return Row;
		if (!Word)
		{
			// An operation of the runtime, written as such. Only the person speaks the words of the author.
			for (const TCHAR* Bound : Bounds) Row->RemoveField(Bound);
			if (Row->HasField(TEXT("of"))) { Row->SetStringField(TEXT("owner"),Who(Authored)); Row->RemoveField(TEXT("of")); }
		}
		bool bCompared = false;
		for (const TCHAR* Bound : Bounds)
		{
			const auto Limit = Authored.TryGetField(Bound);
			if (!Limit || Limit->Type == EJson::Null) continue;
			bCompared = true;
			if (Limit->Type != EJson::Object) { Row->SetField(Bound,Clone(Limit)); continue; }
			FInside Deeper(*this,Bound);
			const auto Other = Ask(*Limit->AsObject());
			if (!Other) return nullptr;
			for (const TCHAR* Field : {TEXT("times"),TEXT("plus")}) if (const auto V = Limit->AsObject()->TryGetField(Field)) Other->SetField(Field,V);
			for (const TCHAR* Field : Bounds) Other->RemoveField(Field);
			// Exactly as much as another number is no less and no more.
			if (FCString::Strcmp(Bound,TEXT("is")) == 0) for (const TCHAR* Edge : {TEXT("at_least"),TEXT("at_most")}) Row->SetObjectField(Edge,Clone(*Other));
			else Row->SetObjectField(Bound,Other);
		}
		// Without a comparison the editor asks whether there is any.
		if (!bCompared && Word && !Row->HasField(TEXT("at_least")) && !Row->HasField(TEXT("at_most")) && !Row->HasField(TEXT("is"))) Row->SetNumberField(TEXT("at_least"),1);
		return Row;
	}

	TSharedPtr<FRow> FScribe::Condition(const FValue& Authored)
	{
		auto List = [&](const FList& Items, const TCHAR* Field, const FString& Column) -> TSharedPtr<FRow>
		{
			FInside Deeper(*this,Column);
			FList Kept;
			for (int32 I = 0; I < Items.Num(); ++I)
			{
				FInside At_(*this,I);
				const auto One = Condition(Items[I]);
				if (!One) return nullptr;
				Kept.Add(MakeShared<FJsonValueObject>(One));
			}
			auto Row = MakeShared<FRow>();
			Row->SetArrayField(Field,Kept);
			return Row;
		};
		if (Authored && Authored->Type == EJson::Array) return List(Authored->AsArray(),TEXT("all"),FString());
		if (!Authored || Authored->Type != EJson::Object)
		{
			Refuse(TEXT("invalid_condition"));
			return nullptr;
		}
		const FRow& Row = *Authored->AsObject();
		for (const TCHAR* Field : {TEXT("all"),TEXT("any")}) if (Row.HasTypedField<EJson::Array>(Field)) return List(Arr(Row,Field),Field,Field);
		if (Row.HasField(TEXT("not")))
		{
			FInside Deeper(*this,TEXT("not"));
			const auto Inner = Condition(Row.TryGetField(TEXT("not")));
			if (!Inner) return nullptr;
			auto Not = MakeShared<FRow>();
			Not->SetObjectField(TEXT("not"),Inner);
			return Not;
		}
		return Ask(Row);
	}

	TSharedPtr<FRow> FScribe::When(const FValue& Authored, const FVoice& Voice)
	{
		if (!Authored || Authored->Type == EJson::Null || (Authored->Type == EJson::Array && Authored->AsArray().IsEmpty()) ||
			(Authored->Type == EJson::Object && Authored->AsObject()->Values.IsEmpty())) return nullptr;
		TGuardValue<FVoice> Speaks(Speaking,Voice);
		return Condition(Authored);
	}

	TSharedPtr<FRow> FScribe::WhenIn(const FRow& Row, const TCHAR* Column, const FVoice& Voice)
	{
		FInside Deeper(*this,Column);
		return When(Row.TryGetField(Column),Voice);
	}
	FList FScribe::StepsIn(const FRow& Row, const TCHAR* Column, const FVoice& Voice)
	{
		FInside Deeper(*this,Column);
		return Steps(Row.TryGetField(Column),Voice);
	}
	FList FScribe::Steps(const FValue& Authored) { return Steps(Authored,Speaking); }

	TSharedPtr<FRow> FScribe::Step(const FRow& Authored)
	{
		if (Str(Authored,TEXT("of")) == TEXT("party") && !Speaks(TEXT("party")))
		{
			// The same for every member of the group with this name.
			FRow One(Authored);
			One.RemoveField(TEXT("of"));
			TGuardValue<FVoice> Speaks(Speaking,Speaking);
			Speaking.Who.Add(TEXT("me"),TEXT("@member"));
			const auto Inner = Step(One);
			if (!Inner) return nullptr;
			auto Row = MakeShared<FRow>();
			Row->SetStringField(TEXT("do"),TEXT("rule_each"));
			Row->SetStringField(TEXT("group"),TEXT("party"));
			Row->SetArrayField(TEXT("steps"),{MakeShared<FJsonValueObject>(Inner)});
			return Row;
		}
		if (Authored.HasField(TEXT("when")) && !Authored.HasField(TEXT("do")))
		{
			auto Row = MakeShared<FRow>();
			// An empty condition always holds.
			auto Gate = MakeShared<FRow>().ToSharedPtr();
			if (IsEmpty(Authored,TEXT("when"))) Gate->SetArrayField(TEXT("all"),{});
			else
			{
				FInside Deeper(*this,TEXT("when"));
				Gate = Condition(Authored.TryGetField(TEXT("when")));
			}
			if (!Gate) return nullptr;
			Row->SetObjectField(TEXT("when"),Gate);
			for (const TCHAR* Arm : {TEXT("then"),TEXT("else")})
			{
				if (IsEmpty(Authored,Arm)) continue;
				FInside Deeper(*this,Arm);
				Row->SetArrayField(Arm,Steps(Authored.TryGetField(Arm)));
			}
			return Row;
		}
		const FString Name = Str(Authored,TEXT("do"));
		if (const FWord* Word = Actions.Find(Name))
		{
			FollowNames(Authored);
			return (*Word)(*this,Authored);
		}
		if (OwnerOf(Name).IsEmpty() && !Name.StartsWith(TEXT("custom_"),ESearchCase::CaseSensitive))
		{
			Refuse(TEXT("unknown_action"),TEXT("do"));
			return nullptr;
		}
		auto Row = MakeShared<FRow>(Authored);
		if (Row->HasField(TEXT("of"))) { Row->SetStringField(TEXT("owner"),Who(Authored)); Row->RemoveField(TEXT("of")); }
		return Row;
	}

	FList FScribe::Steps(const FValue& Authored, const FVoice& Voice)
	{
		FList Out;
		if (!Authored || Authored->Type == EJson::Null) return Out;
		// The arms of a step speak with the voice that is speaking already.
		const FVoice Speaks = Voice;
		TGuardValue<FVoice> Guard(Speaking,Speaks);
		const bool bOne = Authored->Type != EJson::Array;
		const FList Items = bOne ? FList{Authored} : Authored->AsArray();
		for (int32 I = 0; I < Items.Num(); ++I)
		{
			FInside Deeper(*this,bOne ? FString() : FString::Printf(TEXT("[%d]"),I));
			TSharedPtr<FRow> Row;
			if (FString Name; Items[I] && Items[I]->TryGetString(Name))
			{
				FRow Short;
				Short.SetStringField(TEXT("do"),Name);
				Row = Step(Short);
			}
			else if (Items[I] && Items[I]->Type == EJson::Object) Row = Step(*Items[I]->AsObject());
			else Refuse(TEXT("invalid_action"));
			if (Row) Out.Add(MakeShared<FJsonValueObject>(Row));
		}
		return Out;
	}

	// ---- Reading the catalog

	/** A cell of JSON, whatever it holds. */
	static FValue Cell(const FString& Text)
	{
		TSharedPtr<FRow> Whole;
		return Decode(TEXT("{\"v\":") + Text + TEXT("}"),Whole) ? Whole->TryGetField(TEXT("v")) : nullptr;
	}

	/** Reads the tables in pages, then lets the features make their definitions of them on the worker. */
	struct FLoader final : TSharedFromThis<FLoader>
	{
		static constexpr int32 MaxPage = 2048, MaxReads = 16;
		struct FSource
		{
			FString Name;
			TArray<FString> Keys;
			TSet<FString> Parsed;
			TArray<FESQLValue> After;
			TArray<TSharedRef<FRow>> Rows;
			int32 Page = MaxPage, Tries = 0;
		};
		struct FPage
		{
			TArray<TSharedRef<FRow>> Rows;
			TArray<FESQLValue> Last;
		};
		TWeakPtr<FESQLSession> Database;
		TArray<TSharedRef<FSource>> Sources;
		TArray<FReader> Using;
		FScribe Scribe;
		TArray<TFunction<void(const FString&)>> Waiting;
		TSharedPtr<const FContent> Content;
		FString WorkbenchPrefix;
		FString Problem;
		int32 Next = 0, Reads = 0;
		bool bDone = false;

		void Begin()
		{
			TArray<FString> Features;
			Readers().GenerateKeyArray(Features);
			Features.Sort();
			TMap<FString,TSharedRef<FSource>> Known;
			for (const FString& Feature : Features)
			{
				const FReader& Reader = Readers()[Feature];
				Using.Add(Reader);
				for (const auto& Pair : Reader.Actions) Scribe.Actions.Add(Pair.Key,Pair.Value);
				for (const auto& Pair : Reader.Questions) Scribe.Questions.Add(Pair.Key,Pair.Value);
				TArray<FString> Names;
				if (Reader.Names) FString(Reader.Names).ParseIntoArrayWS(Names);
				for (const FString& Entry : Names)
					if (TArray<FString> Parts; Entry.ParseIntoArray(Parts,TEXT(":")) == 3) Scribe.Named.Add(Parts[0],{Parts[1],{},Parts[2]});
				// "item_def(item_id):gives,tags". Two features may read the same table.
				TArray<FString> Tables;
				FString(Reader.Tables).ParseIntoArrayWS(Tables);
				for (const FString& Entry : Tables)
				{
					FString Head = Entry, Parsed, Name, Keys;
					Entry.Split(TEXT(":"),&Head,&Parsed);
					Head.LeftChopInline(1);
					if (!Head.Split(TEXT("("),&Name,&Keys)) continue;
					const auto* Seen = Known.Find(Name);
					const auto Source = Seen ? *Seen : MakeShared<FSource>();
					TArray<FString> Columns;
					Parsed.ParseIntoArray(Columns,TEXT(","));
					Source->Parsed.Append(Columns);
					Source->Parsed.Add(TEXT("was"));
					if (Seen) continue;
					Source->Name = Name;
					Keys.ParseIntoArray(Source->Keys,TEXT(","));
					Known.Add(Name,Source);
				}
			}
			for (auto& Pair : Scribe.Named) if (const auto* Source = Known.Find(Pair.Value.Table)) Pair.Value.Column = (*Source)->Keys[0];
			const auto Db = Database.Pin();
			FESQLStatement Names;
			if (WorkbenchPrefix.IsEmpty())
				Names.Sql = TEXT("SELECT name FROM catalog.sqlite_schema WHERE type='table' ORDER BY name");
			else
			{
				Names.Sql = Db->HasCatalog() ? TEXT("SELECT name FROM catalog.sqlite_schema") : TEXT("SELECT name FROM main.sqlite_schema");
				Names.Sql += TEXT(" WHERE type IN ('table','view') AND name GLOB :pattern ORDER BY name");
				Names.Parameters.Add(TEXT("pattern"),FESQLValue::Text(WorkbenchPrefix + TEXT("*")));
			}
			Db->Read(MoveTemp(Names),[Self=AsShared(),Known](FESQLResult Result)
			{
				if (!Result.IsSuccess()) return Self->Stop(TEXT("catalog_unreadable"));
				for (const auto& Row : Result.Rows)
				{
					FString Name = Row[0].TextValue;
					const bool bWorkbench = !Self->WorkbenchPrefix.IsEmpty();
					if (bWorkbench && !Name.RemoveFromStart(Self->WorkbenchPrefix,ESearchCase::CaseSensitive)) continue;
					const auto* Source = Known.Find(Name);
					// FString keys and SQL identifiers normally compare without regard to case.
					if (Source && (!bWorkbench || (*Source)->Name.Equals(Name,ESearchCase::CaseSensitive))) Self->Sources.Add(*Source);
				}
				if (Self->Sources.IsEmpty())
				{
					if (!Self->WorkbenchPrefix.IsEmpty()) return Self->Stop(TEXT("workbench_sources_missing"));
					Self->Content = MakeShared<FContent>();
					return Self->Stop({});
				}
				Self->Pump();
			});
		}

		/** The end, for better or worse. The rows are of no use any more. */
		void Stop(const FString& Reason)
		{
			if (bDone) return;
			bDone = true;
			Problem = Reason;
			Sources.Reset();
			Scribe.Tables.Reset();
			auto Whoever = MoveTemp(Waiting);
			for (const auto& Reply : Whoever) Reply(Problem);
		}

		void Pump()
		{
			while (!bDone && Reads < MaxReads && Next < Sources.Num()) Read(Sources[Next++]);
			if (!bDone && !Reads && Next == Sources.Num()) Translate();
		}

		void Read(const TSharedRef<FSource>& Source)
		{
			const auto Db = Database.Pin();
			if (!Db || !Db->IsOpen()) return Stop(TEXT("closed"));
			FESQLStatement Page;
			const FString Columns = TEXT("\"") + FString::Join(Source->Keys,TEXT("\",\"")) + TEXT("\"");
			Page.Sql = Db->HasCatalog() ? TEXT("SELECT * FROM catalog.\"") : TEXT("SELECT * FROM main.\"");
			Page.Sql += WorkbenchPrefix + Source->Name + TEXT("\"");
			if (Source->After.Num())
			{
				FString Values;
				for (int32 I = 0; I < Source->After.Num(); ++I)
				{
					Values += FString::Printf(TEXT("%s:k%d"),I ? TEXT(",") : TEXT(""),I);
					Page.Parameters.Add(FString::Printf(TEXT("k%d"),I),Source->After[I]);
				}
				Page.Sql += TEXT(" WHERE (") + Columns + TEXT(") > (") + Values + TEXT(")");
			}
			const int32 Limit = FMath::Min(Source->Page,Db->GetLimits().MaxRows);
			Page.Sql += TEXT(" ORDER BY ") + Columns + FString::Printf(TEXT(" LIMIT %d"),Limit);
			auto Found = MakeShared<FPage>();
			++Reads;
			Db->ReadProjected(MoveTemp(Page),[Found,Source](const FESQLResult& Result)
			{
				Found->Rows.Reserve(Result.Rows.Num());
				for (const auto& Cells : Result.Rows)
				{
					auto Row = MakeShared<FRow>();
					for (int32 I = 0; I < Cells.Num(); ++I)
					{
						const FESQLValue& Held = Cells[I];
						const FString& Column = Result.Columns[I];
						if (Held.Type == EESQLType::Integer) Row->SetNumberField(Column,double(Held.IntegerValue));
						else if (Held.Type == EESQLType::Real) Row->SetNumberField(Column,Held.RealValue);
						else if (Held.Type == EESQLType::Text && !Source->Parsed.Contains(Column)) Row->SetStringField(Column,Held.TextValue);
						else if (Held.Type == EESQLType::Text)
						{
							// One bad cell refuses the definition that it belongs to, and nothing else.
							if (const auto V = Cell(Held.TextValue)) Row->SetField(Column,V);
							else Row->SetStringField(Broken,Column);
						}
					}
					Found->Rows.Add(Row);
				}
				if (Result.Rows.Num())
					for (const FString& Key : Source->Keys)
						if (const int32 Column = Result.Columns.IndexOfByKey(Key); Column != INDEX_NONE) Found->Last.Add(Result.Rows.Last()[Column]);
			},[Self=AsShared(),Source,Found,Limit](FESQLResult Result)
			{
				--Self->Reads;
				if (Self->bDone) return;
				if (Result.Status == EESQLStatus::TooLarge && Limit > 1)
				{
					Source->Page = Limit / 2;
					return Self->Read(Source);
				}
				// A machine under load needs another try, not another world.
				if ((Result.Status == EESQLStatus::TimedOut || Result.Status == EESQLStatus::Busy) && Source->Tries++ < 4) return Self->Read(Source);
				if (!Result.IsSuccess() || (Found->Rows.Num() && Found->Last.Num() != Source->Keys.Num()))
				{
					UE_LOG(LogExtendedSQLGameplay,Error,TEXT("The table %s of the catalog cannot be read: %s"),*Source->Name,*Result.Message);
					return Self->Stop(TEXT("catalog_unreadable"));
				}
				const bool bFull = Found->Rows.Num() == Limit;
				Source->Tries = 0;
				Source->After = MoveTemp(Found->Last);
				Source->Rows.Append(MoveTemp(Found->Rows));
				if (bFull) Self->Read(Source);
				else Self->Pump();
			});
		}

		void Translate()
		{
			for (const auto& Source : Sources)
			{
				auto& Table = Scribe.Table(*Source->Name);
				Table.Rows = MoveTemp(Source->Rows);
				for (const auto& Row : Table.Rows)
				{
					FString Key;
					for (const FString& Column : Source->Keys)
					{
						const auto V = Row->TryGetField(Column);
						Key += (Key.IsEmpty() ? TEXT("") : TEXT("/")) + (!V ? FString() : V->Type == EJson::Number ? LexToString(int64(V->AsNumber())) : V->AsString());
					}
					Table.Whole.Add(Key,&*Row);
				}
			}
			TMap<FString,int32> Order;
			for (const FReader& Reader : Using) for (const FKind& Kind : Reader.Kinds) Order.Add(Kind.Name,Kind.Order);
			FESQLStatement Nothing;
			Nothing.Sql = TEXT("SELECT 1");
			Database.Pin()->ReadProjected(MoveTemp(Nothing),[Self=AsShared(),Order](const FESQLResult&)
			{
				FReadScopeLock Lock(ReaderLock);
				FScribe& Scribe = Self->Scribe;
				for (const FReader& Reader : Self->Using)
				{
					Reader.Read(Scribe);
					Scribe.Finish();
				}
				FContent& Made = *Scribe.Content;
				Made.Records.RemoveAll([&](const FRecord& Record) { return !Order.Contains(Record.Kind); });
				Made.Records.StableSort([&](const FRecord& L, const FRecord& R) { return Order[L.Kind] < Order[R.Kind]; });
				FString All;
				for (const FRecord& Record : Made.Records)
				{
					All += Record.Kind + TEXT("/") + Record.Id + TEXT("/") + Record.Mark + TEXT("\n");
					for (const FFormer& Former : Record.Was) Made.Former.Add(Record.Kind + TEXT("/") + Former.Id);
				}
				const FTCHARToUTF8 Text(*All);
				Made.Name = TEXT("c") + Digest(Text.Get(),Text.Length());
			},[Self=AsShared()](FESQLResult Result)
			{
				if (!Result.IsSuccess()) return Self->Stop(TEXT("catalog_unreadable"));
				Self->Content = Self->Scribe.Content;
				Self->Tell();
				Self->Stop({});
			});
		}

		/** The author hears once what this build cannot use, and not again with every scope. */
		void Tell() const
		{
			UE_LOG(LogExtendedSQLGameplay,Log,TEXT("The catalog has %d definitions of the editor (%s)."),Content->Records.Num(),*Content->Name);
			for (const auto& Line : Content->Summary()) UE_LOG(LogExtendedSQLGameplay,Log,TEXT("Left to the game: %s"),*Json(*Line->AsObject()));
		}
	};

	static TMap<const FESQLSession*,TSharedRef<FLoader>>& Loaded()
	{
		static TMap<const FESQLSession*,TSharedRef<FLoader>> All;
		return All;
	}
	static TSharedRef<FLoader> TrackLoader(TSharedRef<FESQLSession> Session)
	{
		const auto Loader = MakeShared<FLoader>();
		Loader->Database = Session;
		Loaded().Add(&*Session,Loader);
		Session->OnClosed().AddLambda([Key=&*Session]()
		{
			const auto* Known = Loaded().Find(Key);
			const TSharedPtr<FLoader> Gone = Known ? TSharedPtr<FLoader>(*Known) : nullptr;
			Loaded().Remove(Key);
			if (Gone) Gone->Stop(TEXT("closed"));
		});
		return Loader;
	}
	bool UseWorkbench(TSharedRef<FESQLSession> Session, const FString& Prefix)
	{
		check(IsInGameThread());
		if (!Session->IsOpen() || !Id(Prefix) || Loaded().Contains(&*Session)) return false;
		TrackLoader(Session)->WorkbenchPrefix = Prefix;
		return true;
	}
	void Load(TSharedRef<FESQLSession> Session, TFunction<void(const FString&)> Reply)
	{
		check(IsInGameThread());
		if (!Session->IsOpen()) return Reply(TEXT("closed"));
		const auto* Known = Loaded().Find(&*Session);
		const auto Loader = Known ? *Known : TrackLoader(Session);
		if (Loader->bDone) return Reply(Loader->Problem);
		Loader->Waiting.Add(MoveTemp(Reply));
		if (Loader->Waiting.Num() != 1) return;
		// Even an empty session has now chosen its source for all subsequent scopes.
		if (!Session->HasCatalog() && Loader->WorkbenchPrefix.IsEmpty()) return Loader->Stop({});
		Loader->Begin();
	}
	TSharedPtr<const FContent> Of(const FESQLSession& Session)
	{
		const auto* Known = Loaded().Find(&Session);
		return Known && (*Known)->bDone ? (*Known)->Content : nullptr;
	}
	bool IsRead(const FESQLSession& Session)
	{
		const auto* Known = Loaded().Find(&Session);
		return Known ? (*Known)->bDone : !Session.HasCatalog();
	}
}
