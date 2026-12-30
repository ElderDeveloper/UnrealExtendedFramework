// Copyright Moon Punch Games. All Rights Reserved.
#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <thread>

#if defined(EA_INDEX_HOST) && EA_INDEX_HOST
#if __has_include(<sqlite3.h>)
#include <sqlite3.h>
#else
// Minimal declarations for Linux test images with the SQLite runtime but no development package.
extern "C"
{
    struct sqlite3;
    struct sqlite3_stmt;
    int sqlite3_open_v2(const char*, sqlite3**, int, const char*);
    int sqlite3_close(sqlite3*);
    int sqlite3_prepare_v2(sqlite3*, const char*, int, sqlite3_stmt**, const char**);
    int sqlite3_finalize(sqlite3_stmt*);
    int sqlite3_bind_text(sqlite3_stmt*, int, const char*, int, void(*)(void*));
    int sqlite3_bind_int64(sqlite3_stmt*, int, long long);
    int sqlite3_step(sqlite3_stmt*);
    int sqlite3_reset(sqlite3_stmt*);
    int sqlite3_clear_bindings(sqlite3_stmt*);
    const unsigned char* sqlite3_column_text(sqlite3_stmt*, int);
    long long sqlite3_column_int64(sqlite3_stmt*, int);
}
#endif
#else
#include "SQLiteDatabase.h"
#include "SQLitePreparedStatement.h"
#endif

namespace ExtendedAnalytics::IndexPrivate
{
    enum class EStep { Row, Done, Busy, Error };

    class FDatabase
    {
        friend class FStatement;
    public:
        FDatabase() = default;
        FDatabase(const FDatabase&) = delete;
        FDatabase& operator=(const FDatabase&) = delete;
        ~FDatabase() { Close(); }

        bool Open(const std::string& Path)
        {
#if defined(EA_INDEX_HOST) && EA_INDEX_HOST
            return sqlite3_open_v2(Path.c_str(), &Handle, 2 | 4, nullptr) == 0;
#else
            return Handle.Open(UTF8_TO_TCHAR(Path.c_str()), ESQLiteDatabaseOpenMode::ReadWriteCreate);
#endif
        }

        bool Close()
        {
#if defined(EA_INDEX_HOST) && EA_INDEX_HOST
            if (Handle && sqlite3_close(Handle) != 0) return false;
            Handle = nullptr;
            return true;
#else
            return !Handle.IsValid() || Handle.Close();
#endif
        }

        bool SetVersion()
        {
#if defined(EA_INDEX_HOST) && EA_INDEX_HOST
            return Execute("PRAGMA user_version=1");
#else
            return Handle.SetUserVersion(1);
#endif
        }

        bool Execute(const char* Sql);
        bool bBusy = false;

    private:
#if defined(EA_INDEX_HOST) && EA_INDEX_HOST
        sqlite3* Handle = nullptr;
#else
        FSQLiteDatabase Handle;
#endif
    };

    class FStatement
    {
    public:
        FStatement(FDatabase& InDatabase, const char* Sql) : Database(InDatabase)
        {
#if defined(EA_INDEX_HOST) && EA_INDEX_HOST
            bValid = sqlite3_prepare_v2(Database.Handle, Sql, -1, &Handle, nullptr) == 0 && Handle;
#else
            bValid = Handle.Create(Database.Handle, UTF8_TO_TCHAR(Sql), ESQLitePreparedStatementFlags::None);
#endif
        }

        FStatement(const FStatement&) = delete;
        FStatement& operator=(const FStatement&) = delete;
        ~FStatement()
        {
#if defined(EA_INDEX_HOST) && EA_INDEX_HOST
            if (Handle) sqlite3_finalize(Handle);
#endif
        }

        bool Bind(int Index, const std::string& Value)
        {
#if defined(EA_INDEX_HOST) && EA_INDEX_HOST
            return bValid && sqlite3_bind_text(Handle, Index, Value.c_str(), static_cast<int>(Value.size()),
                                                reinterpret_cast<void(*)(void*)>(-1)) == 0;
#else
            return bValid && Handle.SetBindingValueByIndex(Index, FString(UTF8_TO_TCHAR(Value.c_str())));
#endif
        }

        bool Bind(int Index, std::int64_t Value)
        {
#if defined(EA_INDEX_HOST) && EA_INDEX_HOST
            return bValid && sqlite3_bind_int64(Handle, Index, Value) == 0;
#else
            return bValid && Handle.SetBindingValueByIndex(Index, static_cast<int64>(Value));
#endif
        }

        bool Text(int Column, std::string& Value)
        {
#if defined(EA_INDEX_HOST) && EA_INDEX_HOST
            const auto* TextValue = sqlite3_column_text(Handle, Column);
            if (!TextValue) return false;
            Value = reinterpret_cast<const char*>(TextValue);
#else
            FString TextValue;
            if (!Handle.GetColumnValueByIndex(Column, TextValue)) return false;
            Value = TCHAR_TO_UTF8(*TextValue);
#endif
            return true;
        }

        bool Integer(int Column, std::int64_t& Value)
        {
#if defined(EA_INDEX_HOST) && EA_INDEX_HOST
            Value = sqlite3_column_int64(Handle, Column);
#else
            int64 Number = 0;
            if (!Handle.GetColumnValueByIndex(Column, Number)) return false;
            Value = Number;
#endif
            return true;
        }

        EStep Step()
        {
            if (!bValid) return EStep::Error;
            for (int Attempt = 0; Attempt < 4; ++Attempt)
            {
                if (Attempt) std::this_thread::sleep_for(std::chrono::milliseconds(5));
#if defined(EA_INDEX_HOST) && EA_INDEX_HOST
                switch (sqlite3_step(Handle))
                {
                    case 100: return EStep::Row;
                    case 101: return EStep::Done;
                    case 5: break;
                    default: return EStep::Error;
                }
#else
                switch (Handle.Step(nullptr))
                {
                    case ESQLitePreparedStatementStepResult::Row: return EStep::Row;
                    case ESQLitePreparedStatementStepResult::Done: return EStep::Done;
                    case ESQLitePreparedStatementStepResult::Busy: break;
                    default: return EStep::Error;
                }
#endif
            }
            Database.bBusy = true;
            return EStep::Busy;
        }

        template<typename... T>
        bool Write(const T&... Values)
        {
            int Index = 1;
            if (!(Bind(Index++, Values) && ...) || Step() != EStep::Done) return false;
#if defined(EA_INDEX_HOST) && EA_INDEX_HOST
            return sqlite3_reset(Handle) == 0 && sqlite3_clear_bindings(Handle) == 0;
#else
            Handle.Reset();
            Handle.ClearBindings();
            return true;
#endif
        }

    private:
        FDatabase& Database;
        bool bValid = false;
#if defined(EA_INDEX_HOST) && EA_INDEX_HOST
        sqlite3_stmt* Handle = nullptr;
#else
        FSQLitePreparedStatement Handle;
#endif
    };

    inline bool FDatabase::Execute(const char* Sql)
    {
        return FStatement(*this, Sql).Step() == EStep::Done;
    }
}
