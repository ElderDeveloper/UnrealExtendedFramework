// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGPageSqlite.h"

#include "IncludeSQLite.h"

namespace ESG::Page
{
	namespace
	{
		struct FDatabase;

		FStr* Name(const TCHAR* Text)
		{
			FStr* const Atom = FStr::Intern(Text);
			Atom->AddRef();
			return Atom;
		}

		struct FNamesOf
		{
			FStr *exec = Name(TEXT("exec")), *run = Name(TEXT("run")), *prepare = Name(TEXT("prepare")), *exported = Name(TEXT("export")), *close = Name(TEXT("close")), *getRowsModified = Name(TEXT("getRowsModified")),
				*bind = Name(TEXT("bind")), *step = Name(TEXT("step")), *get = Name(TEXT("get")), *getAsObject = Name(TEXT("getAsObject")), *getColumnNames = Name(TEXT("getColumnNames")), *free = Name(TEXT("free")),
				*columns = Name(TEXT("columns")), *values = Name(TEXT("values"));
		};
		const FNamesOf& Names()
		{
			static const FNamesOf N;
			return N;
		}

		struct FStatement final : FHost
		{
			TRef<FDatabase> Owner;
			sqlite3_stmt* Prepared = nullptr;
			TArray<TRef<FStr>> Columns;

			FStatement(FDatabase* InOwner, sqlite3_stmt* InPrepared);
			virtual ~FStatement() override { End(); }
			virtual void Drop() override { End(); }
			void End();
			void Bind(const FVal& Args);
			bool Step();
			FVal Cell(int32 At) const;
			FVal Row() const;
			FVal Names_() const;
			virtual bool Can(FStr* M) const override { const FNamesOf& N = Names(); return M == N.bind || M == N.step || M == N.get || M == N.getAsObject || M == N.getColumnNames || M == N.free; }
			virtual FVal Send(FStr* M, const FCall& C) override;
		};

		struct FDatabase final : FHost
		{
			sqlite3* Db = nullptr;
			TArray<FStatement*> Open;

			explicit FDatabase(const FVal& Bytes)
			{
				if (sqlite3_open_v2(":memory:", &Db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_MEMORY, nullptr) != SQLITE_OK) Fail();
				if (!Bytes.Is(EKind::Bytes) || !Bytes.As<FBytes>()->Data.Num()) return;
				const TArray<uint8>& Data = Bytes.As<FBytes>()->Data;
				uint8* const Copy = (uint8*)sqlite3_malloc64(Data.Num());
				FMemory::Memcpy(Copy, Data.GetData(), Data.Num());
				if (sqlite3_deserialize(Db, "main", Copy, Data.Num(), Data.Num(), SQLITE_DESERIALIZE_FREEONCLOSE | SQLITE_DESERIALIZE_RESIZEABLE) != SQLITE_OK) Fail();
			}
			virtual ~FDatabase() override { End(); }

			[[noreturn]] void Fail() const
			{
				ThrowError(Db ? FString(UTF8_TO_TCHAR(sqlite3_errmsg(Db))) : FString(TEXT("out of memory")));
			}
			void End()
			{
				for (FStatement* S : TArray<FStatement*>(Open)) S->End();
				if (Db) sqlite3_close_v2(Db);
				Db = nullptr;
			}
			void MustBeOpen() const { if (!Db) ThrowError(TEXT("Database closed")); }

			FStatement* Prepare(const ANSICHAR* Sql, const ANSICHAR** Rest)
			{
				MustBeOpen();
				sqlite3_stmt* Made = nullptr;
				if (sqlite3_prepare_v2(Db, Sql, -1, &Made, Rest) != SQLITE_OK) Fail();
				return Made ? new FStatement(this, Made) : nullptr;
			}

			FVal Exec(const FVal& Sql, const FVal& Args)
			{
				MustBeOpen();
				const FString Text = ToFString(Sql);
				const FTCHARToUTF8 Utf8(*Text);
				const FNamesOf& N = Names();
				TArray<FVal> Results;
				for (const ANSICHAR* At = Utf8.Get(); *At;)
				{
					const ANSICHAR* Rest = nullptr;
					FStatement* const S = Prepare(At, &Rest);
					At = Rest;
					if (!S) continue;
					const FVal Keep(S);
					if (!IsNil(Args)) S->Bind(Args);
					FArr* Values = nullptr;
					while (S->Step())
					{
						if (!Values)
						{
							Values = new FArr();
							Results.Add(Obj({{N.columns, S->Names_()}, {N.values, FVal(Values)}}));
						}
						Values->Items.Add(S->Row());
					}
					S->End();
				}
				return ArrOf(MoveTemp(Results));
			}

			FVal Export() const
			{
				MustBeOpen();
				sqlite3_int64 Size = 0;
				uint8* const Data = sqlite3_serialize(Db, "main", &Size, 0);
				if (!Data) Fail();
				FBytes* const Out = new FBytes(TArray<uint8>(Data, (int32)Size));
				sqlite3_free(Data);
				return FVal(Out);
			}

			virtual bool Can(FStr* M) const override { const FNamesOf& N = Names(); return M == N.exec || M == N.run || M == N.prepare || M == N.exported || M == N.close || M == N.getRowsModified; }
			virtual FVal Send(FStr* M, const FCall& C) override
			{
				const FNamesOf& N = Names();
				if (M == N.exec) return Exec(C[0], C[1]);
				if (M == N.run) { Exec(C[0], C[1]); return FVal(this); }
				if (M == N.prepare)
				{
					const FString Text = ToFString(C[0]);
					FStatement* const S = Prepare(FTCHARToUTF8(*Text).Get(), nullptr);
					if (!S) ThrowError(TEXT("Nothing to prepare"));
					return FVal(S);
				}
				if (M == N.exported) return Export();
				if (M == N.getRowsModified) { MustBeOpen(); return FVal(sqlite3_changes(Db)); }
				End();
				return FVal();
			}
		};

		FStatement::FStatement(FDatabase* InOwner, sqlite3_stmt* InPrepared) : Owner(InOwner), Prepared(InPrepared)
		{
			Owner->Open.Add(this);
			for (int32 At = 0; At < sqlite3_column_count(Prepared); ++At) Columns.Add(FStr::Intern(FString(UTF8_TO_TCHAR(sqlite3_column_name(Prepared, At)))));
		}

		void FStatement::End()
		{
			if (Prepared) sqlite3_finalize(Prepared);
			Prepared = nullptr;
			if (Owner) Owner->Open.RemoveSwap(this);
			Owner.Reset();
		}

		void FStatement::Bind(const FVal& Args)
		{
			if (!Prepared) ThrowError(TEXT("Statement closed"));
			sqlite3_reset(Prepared);
			sqlite3_clear_bindings(Prepared);
			const FArr* const List = Args.Arr();
			for (int32 At = 0; List && At < List->Items.Num(); ++At)
			{
				const FVal& V = List->Items[At];
				int32 Code = SQLITE_OK;
				if (IsNull(V)) Code = sqlite3_bind_null(Prepared, At + 1);
				else if (V.Type == EType::Bool) Code = sqlite3_bind_int(Prepared, At + 1, V.Bool ? 1 : 0);
				else if (V.IsNumber()) Code = (double)(int32)V.Number == V.Number ? sqlite3_bind_int(Prepared, At + 1, (int32)V.Number) : sqlite3_bind_double(Prepared, At + 1, V.Number);
				else if (V.IsText()) { const FTCHARToUTF8 Text(V.Str()->Text, V.Str()->Len); Code = sqlite3_bind_text(Prepared, At + 1, Text.Get(), Text.Length(), SQLITE_TRANSIENT); }
				else if (V.Is(EKind::Bytes)) Code = sqlite3_bind_blob(Prepared, At + 1, V.As<FBytes>()->Data.GetData(), V.As<FBytes>()->Data.Num(), SQLITE_TRANSIENT);
				else ThrowError(FString::Printf(TEXT("Wrong API use : tried to bind a value of an unknown type (%s)."), *ToFString(V)));
				if (Code != SQLITE_OK) Owner->Fail();
			}
		}

		bool FStatement::Step()
		{
			if (!Prepared) ThrowError(TEXT("Statement closed"));
			const int32 Code = sqlite3_step(Prepared);
			if (Code == SQLITE_ROW) return true;
			if (Code != SQLITE_DONE) Owner->Fail();
			return false;
		}

		FVal FStatement::Cell(int32 At) const
		{
			switch (sqlite3_column_type(Prepared, At))
			{
			case SQLITE_INTEGER:
			case SQLITE_FLOAT: return FVal(sqlite3_column_double(Prepared, At));
			case SQLITE_TEXT: { const FUTF8ToTCHAR Wide((const ANSICHAR*)sqlite3_column_text(Prepared, At), sqlite3_column_bytes(Prepared, At)); return Text(FStringView(Wide.Get(), Wide.Length())); }
			case SQLITE_BLOB: return FVal(new FBytes(TArray<uint8>((const uint8*)sqlite3_column_blob(Prepared, At), sqlite3_column_bytes(Prepared, At))));
			default: return Null;
			}
		}

		FVal FStatement::Row() const
		{
			TArray<FVal> Cells;
			Cells.Reserve(Columns.Num());
			for (int32 At = 0; At < Columns.Num(); ++At) Cells.Add(Cell(At));
			return ArrOf(MoveTemp(Cells));
		}

		FVal FStatement::Names_() const
		{
			TArray<FVal> List;
			for (const TRef<FStr>& C : Columns) List.Add(FVal(C.Get()));
			return ArrOf(MoveTemp(List));
		}

		FVal FStatement::Send(FStr* M, const FCall& C)
		{
			const FNamesOf& N = Names();
			if (M == N.free) { const TRef<FStatement> Keep(this); End(); return FVal(true); }
			if (!Prepared) ThrowError(TEXT("Statement closed"));
			if (M == N.bind) { Bind(C[0]); return FVal(true); }
			if (M == N.step) return FVal(Step());
			if (M == N.getColumnNames) return Names_();
			if (M == N.get) return Row();
			FObj* const Out = new FObj();
			const FVal Keep(Out);
			for (int32 At = 0; At < Columns.Num(); ++At) Out->Set(Columns[At], Cell(At));
			return Keep;
		}
	}

	FVal MakeSqlite()
	{
		return Obj({{Name(TEXT("Database")), Native([](const FCall& C) { return FVal(new FDatabase(C[0])); })}});
	}
}
