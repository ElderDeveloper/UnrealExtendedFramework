// Copyright Kemal Erdem YILMAZ. All Rights Reserved.
#pragma once
#include "ESGContext.h"

class FESQLSession;

/** What the Gameplay editor has written, on its way into a saved world. The tables of its file lie unchanged in the
 * catalog of the profile. Each feature reads its own ones and says how a definition is installed, renamed and removed.
 * rule_open does that before anybody plays: names first, then what is new or changed, then what has gone.
 *
 * The file stays the only source. A scope keeps the definitions that its operations have installed and, for each of
 * them, a short mark of the edition that it has. A definition that is refused stops nobody. The save goes on with the
 * last good one, and the report names table, row, column and reason. */
namespace ESG::Content
{
	using FRow = FJsonObject;
	using FValue = TSharedPtr<FJsonValue>;
	using FList = TArray<FValue>;

	/** A place in the file: the table, the key of the row, and the column with the path inside of it, "actions[0].item". */
	struct FPlace
	{
		FString Table, Key, Field;
		FString Text() const { return Field.IsEmpty() ? Table + TEXT("/") + Key : Table + TEXT("/") + Key + TEXT("/") + Field; }
	};

	/** Something in the file that this build does not use, and why. The game can still read it from the catalog. */
	struct FNotice
	{
		FPlace Place;
		FString Reason;
	};

	/** An ID that a definition had before. */
	struct FFormer
	{
		FString Id;
		/** What it had been called until then, see LifeOf. Two definitions that were called the same at different times differ here. */
		FString Life;
	};
	/** Six hexadecimal digits over all IDs of a definition in their order, the present one last. Nothing for its first ID. */
	EXTENDEDSQLRULES_API FString LifeOf(const TArray<FString>& Ids);

	/** One definition as the operation takes it that installs it. */
	struct EXTENDEDSQLRULES_API FRecord
	{
		FString Kind, Id;
		/** Its earlier IDs in their order, the latest one last. One that came back can stand there twice. */
		TArray<FFormer> Was;
		FString Life;
		bool WasCalled(const FString& Name) const { return Was.ContainsByPredicate([&](const FFormer& Former) { return Former.Id == Name; }); }
		FPlace Place;
		/** Parts of the definition that other rows or columns hold, "steps[2]" for example. A refusal names such a path. */
		TArray<TPair<FString,FPlace>> Parts;
		/** Why it cannot be installed at all, such as an action that nobody carries out. Usually without a reason. */
		FNotice Refused;
		/** What it names and the file does not have. The game may have it, so the scope decides. */
		struct FNeed { FString Kind, Id; FPlace Place; };
		TArray<FNeed> Needs;
		/** Sixteen hexadecimal digits over the whole definition, and after a dot its Life. */
		FString Mark;
		/** A new copy of its fields. The text is all that stays in memory. */
		TSharedRef<FRow> Body() const;
		/** Where a path of the definition stands in the file. */
		FPlace Find(const FString& Path) const;

	private:
		friend class FScribe;
		TArray<ANSICHAR> Stored;
	};

	/** All that a catalog holds for the features of this build. It never changes. */
	struct EXTENDEDSQLRULES_API FContent
	{
		/** The same for the same definitions. Empty when the catalog has no table of the editor. */
		FString Name;
		/** In the order in which they are installed. */
		TArray<FRecord> Records;
		/** Every ID that a definition had before, as "item/rope". */
		TSet<FString> Former;
		TArray<FNotice> Notices;
		/** The notices by table, column and reason, with a count and the first keys. */
		FList Summary() const;
	};

	/** Whom the words of an author mean in the place where the steps run: me, target, source, leader, party. The names of
	 * the feature that runs them are the values, such as "@issuer" or "$recipient". */
	struct FVoice
	{
		TMap<FString,FString> Who;
		FVoice() = default;
		FVoice(std::initializer_list<TPairInitializer<const FString&,const FString&>> Names) : Who(Names) {}
	};

	class FScribe;
	/** Turns one authored step or question into the one of the runtime, without the comparison of a question. Nothing after
	 * FScribe::Refuse, when this build has no such thing. */
	using FWord = TSharedPtr<FRow> (*)(FScribe& Scribe, const FRow& Authored);

	/** The rows of the file and the definitions that a feature makes of them. It runs on the SQL worker. Use nothing else. */
	class EXTENDEDSQLRULES_API FScribe
	{
	public:
		/** The rows of a table in the order of its key. Columns with JSON are parsed, an empty cell is no field. */
		const TArray<TSharedRef<FRow>>& Rows(const TCHAR* Table);
		/** The row with this value in a column, the first one. */
		const FRow* Find(const TCHAR* Table, const TCHAR* Column, const FString& Value);
		/** All rows with this value in a column, by "sort" and then by key. */
		TArray<const FRow*> Of(const TCHAR* Table, const TCHAR* Column, const FString& Value);

		/** What is read and reported from now on stands in this row. Everything that the row names for the present definition is
		 * noted, so one that uses something unknown is not installed. */
		void At(const TCHAR* Table, const FString& Key, const FString& Field = {});
		const FPlace& Here() const { return Place; }
		/** While it lives, one column deeper, or one place of a list with a field such as "[2]". */
		struct EXTENDEDSQLRULES_API FInside
		{
			FInside(FScribe& Scribe, const FString& Field);
			FInside(FScribe& Scribe, int32 Index) : FInside(Scribe,FString::Printf(TEXT("[%d]"),Index)) {}
			~FInside();
			FInside(const FInside&) = delete;
			FInside& operator=(const FInside&) = delete;
			FScribe& Scribe;
			const int32 Before;
		};

		/** Begin the definition that the present row stands for, and fill in the fields of its operation. "was" of the row
		 * names its earlier IDs. The returned fields are valid until the next call. */
		FRow& Define(const TCHAR* Kind, const FString& Id, const FRow& Row);
		/** The earlier IDs of the present definition, and the life of its present one. For a name that is put together from others,
		 * which have changed on their own: the later ones come last, as far as anybody knows. */
		void Formerly(const TArray<FFormer>& Names, const FString& Life);
		/** A path of the definition comes from the present place, or from this column of it. */
		void Part(const FString& Path, const FString& Field = {});
		/** The present definition names another one, but not in a field called like FReader::Names: "attribute" for the key of
		 * a list, for example. Field is the way to it from here. */
		void Names(const TCHAR* As, const FString& Id, const FString& Field = {});
		/** Leave out what the runtime has no place for. The definition works without it, and the report names it. */
		void Miss(const TCHAR* Reason, const FString& Field = {});
		/** The same for a whole row that no definition uses. Nobody looks at the names in it. */
		void Skip(const TCHAR* Table, const FString& Key, const TCHAR* Reason);
		/** Does a step anywhere in the file report this event? */
		bool Reports(const FString& Event) const;
		/** The present definition would do something else than its author means, so it is not installed. The first reason
		 * counts. */
		void Refuse(const TCHAR* Reason, const FString& Field = {});

		/** The steps of an author in the words of the runtime, with the voice that is speaking or with another one. */
		FList Steps(const FValue& Authored);
		FList Steps(const FValue& Authored, const FVoice& Voice);
		FList StepsIn(const FRow& Row, const TCHAR* Column, const FVoice& Voice);
		/** The same for a condition. Nothing when there is none. */
		TSharedPtr<FRow> When(const FValue& Authored, const FVoice& Voice);
		TSharedPtr<FRow> WhenIn(const FRow& Row, const TCHAR* Column, const FVoice& Voice);
		/** Whoever stands in "of" of the present step or question, by default the player. */
		FString Who(const FRow& Authored, const TCHAR* Field = TEXT("of"), const TCHAR* Default = TEXT("me"));
		/** True if this word means somebody here. */
		bool Speaks(const TCHAR* Name) const { return Speaking.Who.Contains(Name); }

	private:
		friend struct FLoader;
		struct FTable
		{
			TArray<TSharedRef<FRow>> Rows;
			TMap<FString,TMap<FString,TArray<const FRow*>>> By;
			/** By the whole key, "atlas/red_moon" for two columns. */
			TMap<FString,const FRow*> Whole;
		};
		/** What a field with this name means: a row of a table by its key, and the kind of definition that it becomes. */
		struct FNamed { FString Table, Column, Kind; };
		TMap<FString,FTable> Tables;
		TMap<FString,FNamed> Named;
		/** The places of the present definition that have been looked at. */
		TSet<FString> Looked;
		TMap<FString,FWord> Actions, Questions;
		TSharedRef<FContent> Content = MakeShared<FContent>();
		FPlace Place;
		FVoice Speaking;
		TSharedPtr<FRow> Body;
		FTable& Table(const TCHAR* Name);
		const TArray<const FRow*>& Index(const TCHAR* Table, const TCHAR* Column, const FString& Value);
		void Finish();
		void Store();
		/** Look at the present row, once for each definition. */
		void Look();
		/** Everything that this value names, and what one field names. */
		void Follow(const FRow& Authored, bool bNames = false);
		void Follow(const FValue& Authored, const FString& Field);
		void Need(const FNamed& Meant, const FString& Id);
		void FollowNames(const FRow& Authored);
		TSharedPtr<FRow> Step(const FRow& Authored);
		TSharedPtr<FRow> Ask(const FRow& Authored);
		TSharedPtr<FRow> Condition(const FValue& Authored);
	};

	/** One kind of definition of a feature. */
	struct FKind
	{
		const TCHAR* Name = nullptr;
		/** Lower ones come first, so a definition finds what it needs. Rules has 10 to 19, attributes 20, effects 30, items 40,
		 * loot 50, progression 60, quests 70, dialogue 80, actions 90, interactions 100, director 110, scenarios 120,
		 * simulation 130, the rules and schedules of authors 140. A project follows from 1000 on. */
		int32 Order = 0;
		/** Bring these definitions into the scope, all of them or none. The scope may hold earlier editions of them. On a
		 * refusal At is the index of the one that is wrong, or INDEX_NONE. The core then tries smaller parts. */
		bool (*Install)(FESGContext& Context, const TArray<const FRecord*>& All, int32& At) = nullptr;
		/** True if the scope has a definition with this ID. */
		bool (*Has)(const FJsonObject& Root, const FString& Id) = nullptr;
		/** Give a definition of the scope another ID, with everything that names it. A kind that nothing in a scope names needs
		 * none: its definition comes under the new ID, and the old one leaves. */
		bool (*Rename)(FESGContext& Context, const FString& From, const FString& To) = nullptr;
		/** Take it away. Refuse while something still needs it, and it stays. Without this function it stays always. */
		bool (*Remove)(FESGContext& Context, const FString& Id) = nullptr;
		/** All new and changed ones of this kind go together, because they refer to each other. */
		bool bWhole = false;
		/** The last thing of an opening, when all is installed and removed: end what only people in play have still needed. */
		void (*Tidy)(FESGContext& Context) = nullptr;
	};

	struct FReader
	{
		/** The tables that Read uses, each with its key and the columns that hold JSON: "item_def(item_id):gives,tags". */
		const TCHAR* Tables = nullptr;
		/** The fields in which any author names a definition of this feature, in steps, conditions and columns, each with the
		 * table and the kind: "item:item_def:item turns_into:item_def:item". A definition with a name that neither the file
		 * nor the scope knows is refused with the place of that name. */
		const TCHAR* Names = nullptr;
		void (*Read)(FScribe& Scribe) = nullptr;
		TArray<FKind> Kinds;
		/** The words of authors that this feature carries out or answers. */
		TMap<FString,FWord> Actions, Questions;
	};
	/** One entry per feature, registered in StartupModule. A project adds the tables and words of its own in the same way. */
	EXTENDEDSQLRULES_API bool Register(const FString& Feature, const FReader& Reader);
	EXTENDEDSQLRULES_API void Unregister(const FString& Feature);

	/** Read the catalog of an open session, once. Watch Gameplay Scope does it. A host that calls rule_open itself calls this
	 * before. The answer comes at once when the profile has no catalog. Problem is empty on success. */
	EXTENDEDSQLRULES_API void Load(TSharedRef<FESQLSession> Session, TFunction<void(const FString& Problem)> Reply);
	/** What Load has read for this session, or null. */
	EXTENDEDSQLRULES_API TSharedPtr<const FContent> Of(const FESQLSession& Session);
	/** False while Load is still reading. */
	bool IsRead(const FESQLSession& Session);

	/** True if the editor has a definition with this ID now. */
	EXTENDEDSQLRULES_API bool Defines(const FESGContext& Context, const FString& Kind, const FString& Id);
	/** For the operations that install: run one of a feature as a plan of the host would. */
	EXTENDEDSQLRULES_API bool Do(FESGContext& Context, const TCHAR* Action, FRow& Fields);
	/** The same with names alone, and a field that is true, such as "remove". */
	EXTENDEDSQLRULES_API bool Do(FESGContext& Context, const TCHAR* Action, std::initializer_list<TPairInitializer<const TCHAR* const&,const FString&>> Names, const TCHAR* Flag = nullptr);
	/** The trigger that an installed definition has made gets another name, if there is one. What it has not read yet stays its own. */
	EXTENDEDSQLRULES_API bool RenameTrigger(FESGContext& Context, const FString& From, const FString& To);
	/** Install one definition after the other with the same function. */
	template <typename FOne>
	bool Each(FESGContext& Context, const TArray<const FRecord*>& All, int32& At, FOne One)
	{
		for (At = 0; At < All.Num(); ++At) if (!One(Context,*All[At])) return false;
		return true;
	}
	/** The row of a definition in the scope, by feature and family, or null. */
	EXTENDEDSQLRULES_API const FRow* Held(const FJsonObject& Root, const TCHAR* Feature, const TCHAR* Family, const FString& Id);

	/** Copy the named fields of a row that are there and not empty: an empty text, list or object says nothing. "a>b" gives
	 * the field another name. */
	EXTENDEDSQLRULES_API void Copy(const FRow& From, FRow& To, const TCHAR* Fields);
	/** The revision of a row in the scope, 0 when it has none. */
	EXTENDEDSQLRULES_API int64 RevisionOf(const FJsonObject& Root, const TCHAR* Feature, const TCHAR* Family, const FString& Id);
	/** Who may see something, by "seen_by" of the editor: all, holder or host. */
	EXTENDEDSQLRULES_API const TCHAR* Audience(const FRow& Row);
	/** Words of an author as a flat ID, or the default when nothing is left of them. */
	EXTENDEDSQLRULES_API FString Flat(const FString& Text, const TCHAR* Default);
	/** True for the name of a feature of this plugin, loaded or not. */
	EXTENDEDSQLRULES_API bool IsFeature(const FString& Name);
	/** The field of an event that an author means with its subject. A conversation, a quest and a kind of object have another name in
	 * the events of the runtime, which speak of an outcome, a step or one object there. */
	EXTENDEDSQLRULES_API FString SubjectOf(const FString& Event);
	/** Write the subject of an authored event into a pattern, or into the filter of a trigger. */
	EXTENDEDSQLRULES_API void SetSubject(const FRow& Authored, FRow& Pattern, bool bFilter = false);
	/** Steps and conditions about "@member" for every member of a group: the steps once for each, one who cannot is passed
	 * over, and the condition for any of them. Others stay as they are. */
	EXTENDEDSQLRULES_API FList ForMembers(FList Steps, const TCHAR* Group);
	EXTENDEDSQLRULES_API TSharedPtr<FRow> ForAnyMember(const TSharedPtr<FRow>& When, const TCHAR* Group);
	/** A step that does these steps when the condition holds. */
	EXTENDEDSQLRULES_API FValue Branch(const TSharedRef<FRow>& When, FList Then, FList Else = {});
	/** True for a missing field, null, an empty text, list or object. */
	EXTENDEDSQLRULES_API bool IsEmpty(const FRow& Row, const TCHAR* Field);
	/** Whole milliseconds of a number of seconds. */
	inline int64 Ms(double Seconds) { return int64(FMath::RoundToDouble(Seconds * 1000)); }
}
