// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS && ESQL_WITH_WIN32_VFS

#include "HAL/FileManager.h"
#include "Math/RandomStream.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Windows/WindowsHWrapper.h"

/**
 * Records and faults every Win32 file call that this module makes below one folder. The hooks replace entries of the
 * module's own import table, so the SQLite file layer and the slot code run unchanged and no probe point is needed.
 */
namespace ESQL::StressDisk
{
	enum class ECall : uint8 { Create, Open, Read, Write, Resize, Sync, Close, Rename, Delete, Note };

	/** One change to the folder, or a note about something the caller was told at that moment. */
	struct FStep
	{
		ECall Kind = ECall::Note;
		FString Path;
		FString To;
		int64 Offset = 0;
		TArray<uint8> Bytes;
	};

	inline int32 Seed()
	{
		int32 Value = 41717;
		FParse::Value(FCommandLine::Get(), TEXT("-ESQLSeed="), Value);
		return Value;
	}

	inline int32 Scale()
	{
		int32 Value = 1;
		FParse::Value(FCommandLine::Get(), TEXT("-ESQLScale="), Value);
		return FMath::Clamp(Value, 1, 1000);
	}

	/** A fresh folder under the user's temp directory, removed at the end of the scope. */
	struct FTestFolder
	{
		const FString Root;

		explicit FTestFolder(const TCHAR* Name)
			: Root(FPaths::Combine(FPlatformProcess::UserTempDir(), FString::Printf(TEXT("ESQL-%s-%s"), Name,
				*FGuid::NewGuid().ToString(EGuidFormats::Short))))
		{
			IFileManager::Get().MakeDirectory(*Root, true);
		}
		~FTestFolder() { IFileManager::Get().DeleteDirectory(*Root, false, true); }
	};

	/** The bytes of a folder at one moment, keyed by path relative to it. */
	struct FDiskImage
	{
		TMap<FString, TArray<uint8>> Files;

		static void Put(TArray<uint8>& File, int64 Offset, TConstArrayView<uint8> Bytes)
		{
			if (File.Num() < Offset + Bytes.Num()) File.SetNumZeroed(static_cast<int32>(Offset + Bytes.Num()));
			FMemory::Memcpy(File.GetData() + Offset, Bytes.GetData(), Bytes.Num());
		}

		/** The folder as a killed process leaves it. The system still holds every completed write. */
		void Apply(const FStep& Step)
		{
			switch (Step.Kind)
			{
			case ECall::Create: Files.Add(Step.Path); break;
			case ECall::Write: Put(Files.FindOrAdd(Step.Path), Step.Offset, Step.Bytes); break;
			case ECall::Resize: Files.FindOrAdd(Step.Path).SetNumZeroed(static_cast<int32>(Step.Offset)); break;
			case ECall::Delete: Files.Remove(Step.Path); break;
			case ECall::Rename:
			{
				TArray<uint8> Bytes;
				Files.RemoveAndCopyValue(Step.Path, Bytes);
				Files.Add(Step.To, MoveTemp(Bytes));
				break;
			}
			default: break;
			}
		}

		bool Save(const FString& Folder) const
		{
			bool bSaved = IFileManager::Get().MakeDirectory(*Folder, true);
			for (const auto& File : Files) bSaved &= FFileHelper::SaveArrayToFile(File.Value, *(Folder / File.Key));
			return bSaved;
		}

		static FDiskImage Load(const FString& Folder)
		{
			FDiskImage Image;
			TArray<FString> Names;
			IFileManager::Get().FindFilesRecursive(Names, *Folder, TEXT("*"), true, false);
			for (const FString& Name : Names)
			{
				FString Key = Name;
				FPaths::MakePathRelativeTo(Key, *(Folder + TEXT("/")));
				FFileHelper::LoadFileToArray(Image.Files.Add(Key), *Name, FILEREAD_Silent);
			}
			return Image;
		}
	};

	/**
	 * The folder after a power failure behind the first Count steps. Everything a file held at its last sync survives.
	 * Later writes to it survive at random, whole or cut at a sector. Names follow the file system's log in order, and
	 * a sync or a write-through rename forces that log.
	 */
	inline FDiskImage LosePower(TConstArrayView<FStep> Steps, int32 Count, FRandomStream& Random)
	{
		struct FNode { TArray<int32> Changes; int32 Synced = -1; };
		TArray<FNode> Nodes;
		TMap<FString, int32> Live;
		TArray<int32> Owner;
		Owner.Init(INDEX_NONE, Count);
		int32 Logged = -1;
		for (int32 I = 0; I < Count; ++I)
		{
			const FStep& Step = Steps[I];
			if (Step.Kind == ECall::Note) continue;
			if (Step.Kind == ECall::Create) Live.Add(Step.Path, Nodes.AddDefaulted());
			const int32* Node = Live.Find(Step.Path);
			if (!Node) continue;
			Owner[I] = *Node;
			switch (Step.Kind)
			{
			case ECall::Write:
			case ECall::Resize: Nodes[*Node].Changes.Add(I); break;
			case ECall::Sync: Nodes[*Node].Synced = Logged = I; break;
			case ECall::Delete: Live.Remove(Step.Path); break;
			case ECall::Rename: Live.Add(Step.To, Owner[I]); Live.Remove(Step.Path); Logged = I; break;
			default: break;
			}
		}
		const int32 Cut = Random.RandRange(Logged + 1, Count);
		TMap<FString, int32> Names;
		for (int32 I = 0; I < Cut; ++I)
		{
			if (Owner[I] == INDEX_NONE) continue;
			if (Steps[I].Kind == ECall::Create) Names.Add(Steps[I].Path, Owner[I]);
			else if (Steps[I].Kind == ECall::Delete) Names.Remove(Steps[I].Path);
			else if (Steps[I].Kind == ECall::Rename)
			{
				Names.Remove(Steps[I].Path);
				Names.Add(Steps[I].To, Owner[I]);
			}
		}
		FDiskImage Image;
		for (const auto& Name : Names)
		{
			auto& File = Image.Files.Add(Name.Key);
			const FNode& Node = Nodes[Name.Value];
			for (const int32 I : Node.Changes)
			{
				if (I > Node.Synced && Random.FRand() < .5f) continue;
				if (Steps[I].Kind == ECall::Resize)
				{
					File.SetNumZeroed(static_cast<int32>(Steps[I].Offset));
					continue;
				}
				int32 Size = Steps[I].Bytes.Num();
				if (I > Node.Synced && Random.FRand() < .25f) Size = FMath::Min(Size, 512 * Random.RandRange(0, Size / 512));
				FDiskImage::Put(File, Steps[I].Offset, MakeArrayView(Steps[I].Bytes.GetData(), Size));
			}
		}
		return Image;
	}

	/** Install one at a time, and close every session below Root before it goes out of scope. */
	class FDisk
	{
	public:
		/** Return a Win32 error to fail a call or zero to let it through. Runs on the calling thread. The last argument
		 * is the number of bytes by which the call would grow the file. */
		TFunction<uint32(ECall, const FString&, int64)> Fault;
		TArray<FStep> Steps;
		/** Bytes in the files that were written through the hooks. */
		TAtomic<int64> Used{0};
		bool bRecord = false;
		/** Note each sync without paying for it. No test here depends on the real platter. */
		bool bRealSync = false;
		/** Behave like a Windows installation without the LongPathsEnabled setting, which is the default. */
		bool bShortPaths = false;

		explicit FDisk(const FString& Folder) : Root(Clean(*Folder) + TEXT("/"))
		{
			check(!Active);
			Active = this;
			bInstalled = Patch(true);
		}
		~FDisk()
		{
			Patch(false);
			Active = nullptr;
		}
		FDisk(const FDisk&) = delete;
		FDisk& operator=(const FDisk&) = delete;

		bool IsInstalled() const { return bInstalled; }
		void Note(FString Text)
		{
			FScopeLock Lock(&Mutex);
			if (bRecord) Steps.Add({ECall::Note, MoveTemp(Text)});
		}
	private:
		static inline FDisk* Active = nullptr;
		const FString Root;
		bool bInstalled = false;
		FCriticalSection Mutex;
		struct FHandle { FString Path; bool bDiscard = false; };
		TMap<HANDLE, FHandle> Handles;

		static inline decltype(&::CreateFileW) CreateReal = nullptr;
		static inline decltype(&::ReadFile) ReadReal = nullptr;
		static inline decltype(&::WriteFile) WriteReal = nullptr;
		static inline decltype(&::SetEndOfFile) ResizeReal = nullptr;
		static inline decltype(&::SetFilePointerEx) SeekReal = nullptr;
		static inline decltype(&::FlushFileBuffers) SyncReal = nullptr;
		static inline decltype(&::CloseHandle) CloseReal = nullptr;
		static inline decltype(&::MoveFileExW) RenameReal = nullptr;
		static inline decltype(&::DeleteFileW) DeleteReal = nullptr;
		static inline decltype(&::SetFileInformationByHandle) DisposeReal = nullptr;
		static inline decltype(&::GetFileAttributesW) AttributesReal = nullptr;
		static inline decltype(&::GetFileAttributesExW) DetailsReal = nullptr;

		static FString Clean(const TCHAR* Path)
		{
			FString Value(Path);
			Value.ReplaceInline(TEXT("\\"), TEXT("/"));
			Value.RemoveFromStart(TEXT("//?/"));
			return Value;
		}

		/** Empty for a file outside the observed folder. */
		static FString Local(const TCHAR* Path)
		{
			FString Value = Clean(Path);
			return Value.RemoveFromStart(Active->Root, ESearchCase::IgnoreCase) ? Value : FString();
		}

		bool TooLong(const TCHAR* Path) const
		{
			return bShortPaths && FCString::Strlen(Path) >= MAX_PATH && FCString::Strncmp(Path, TEXT("\\\\?\\"), 4) != 0;
		}

		uint32 Enter(ECall Call, const FString& Path, int64 Growth = 0) const
		{
			return Fault ? Fault(Call, Path, Growth) : 0;
		}

		static int64 Length(HANDLE File)
		{
			LARGE_INTEGER Size{};
			::GetFileSizeEx(File, &Size);
			return Size.QuadPart;
		}

		void Add(FStep Step)
		{
			if (bRecord) Steps.Add(MoveTemp(Step));
		}

		bool Find(HANDLE File, FString& Path)
		{
			FScopeLock Lock(&Mutex);
			const FHandle* Known = Handles.Find(File);
			if (Known) Path = Known->Path;
			return Known != nullptr;
		}

		static HANDLE WINAPI OnCreate(LPCWSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security,
			DWORD Disposition, DWORD Flags, HANDLE Template)
		{
			const FString Path = Local(Name);
			if (Path.IsEmpty()) return CreateReal(Name, Access, Share, Security, Disposition, Flags, Template);
			const bool bNew = Disposition == CREATE_NEW ||
				(Disposition == OPEN_ALWAYS && AttributesReal(Name) == INVALID_FILE_ATTRIBUTES);
			uint32 Error = Active->TooLong(Name) ? ERROR_PATH_NOT_FOUND :
				Active->Enter(bNew ? ECall::Create : ECall::Open, Path);
			HANDLE File = INVALID_HANDLE_VALUE;
			if (!Error)
			{
				FScopeLock Lock(&Active->Mutex);
				File = CreateReal(Name, Access, Share, Security, Disposition, Flags, Template);
				Error = ::GetLastError();
				if (File != INVALID_HANDLE_VALUE)
				{
					Active->Handles.Add(File, {Path});
					if (bNew) Active->Add({ECall::Create, Path});
				}
			}
			::SetLastError(Error);
			return File;
		}

		static BOOL WINAPI OnRead(HANDLE File, LPVOID Data, DWORD Size, LPDWORD Done, LPOVERLAPPED At)
		{
			FString Path;
			if (Active->Find(File, Path))
			{
				if (const uint32 Error = Active->Enter(ECall::Read, Path))
				{
					::SetLastError(Error);
					return 0;
				}
			}
			return ReadReal(File, Data, Size, Done, At);
		}

		static BOOL WINAPI OnWrite(HANDLE File, LPCVOID Data, DWORD Size, LPDWORD Done, LPOVERLAPPED At)
		{
			FString Path;
			if (!Active->Find(File, Path)) return WriteReal(File, Data, Size, Done, At);
			const int64 Offset = At ? (static_cast<int64>(At->OffsetHigh) << 32) | At->Offset : 0;
			const int64 Growth = FMath::Max<int64>(0, Offset + Size - Length(File));
			if (const uint32 Error = Active->Enter(ECall::Write, Path, Growth))
			{
				::SetLastError(Error);
				return 0;
			}
			FScopeLock Lock(&Active->Mutex);
			const BOOL bDone = WriteReal(File, Data, Size, Done, At);
			if (bDone) Active->Used += Growth;
			if (bDone && Active->bRecord)
			{
				FStep Step{ECall::Write, Path};
				Step.Offset = Offset;
				Step.Bytes.Append(static_cast<const uint8*>(Data), static_cast<int32>(Size));
				Active->Add(MoveTemp(Step));
			}
			return bDone;
		}

		static BOOL WINAPI OnResize(HANDLE File)
		{
			FString Path;
			if (!Active->Find(File, Path)) return ResizeReal(File);
			LARGE_INTEGER Zero{}, Now{};
			SeekReal(File, Zero, &Now, FILE_CURRENT);
			const int64 Growth = Now.QuadPart - Length(File);
			if (const uint32 Error = Active->Enter(ECall::Resize, Path, Growth))
			{
				::SetLastError(Error);
				return 0;
			}
			FScopeLock Lock(&Active->Mutex);
			const BOOL bDone = ResizeReal(File);
			if (bDone)
			{
				Active->Used += Growth;
				FStep Step{ECall::Resize, Path};
				Step.Offset = Now.QuadPart;
				Active->Add(MoveTemp(Step));
			}
			return bDone;
		}

		static BOOL WINAPI OnSync(HANDLE File)
		{
			FString Path;
			if (!Active->Find(File, Path)) return SyncReal(File);
			if (const uint32 Error = Active->Enter(ECall::Sync, Path))
			{
				::SetLastError(Error);
				return 0;
			}
			FScopeLock Lock(&Active->Mutex);
			const BOOL bDone = !Active->bRealSync || SyncReal(File);
			if (bDone) Active->Add({ECall::Sync, Path});
			return bDone;
		}

		static BOOL WINAPI OnClose(HANDLE File)
		{
			FString Path;
			if (!Active->Find(File, Path)) return CloseReal(File);
			Active->Enter(ECall::Close, Path);
			FScopeLock Lock(&Active->Mutex);
			const bool bDiscard = Active->Handles.FindAndRemoveChecked(File).bDiscard;
			const int64 Size = Length(File);
			const BOOL bDone = CloseReal(File);
			if (bDone && bDiscard)
			{
				Active->Used -= Size;
				Active->Add({ECall::Delete, Path});
			}
			return bDone;
		}

		static BOOL WINAPI OnRename(LPCWSTR From, LPCWSTR To, DWORD Flags)
		{
			const FString Path = Local(From);
			if (Path.IsEmpty()) return RenameReal(From, To, Flags);
			if (const uint32 Error = Active->TooLong(From) || Active->TooLong(To) ? ERROR_PATH_NOT_FOUND
				: Active->Enter(ECall::Rename, Path))
			{
				::SetLastError(Error);
				return 0;
			}
			FScopeLock Lock(&Active->Mutex);
			const BOOL bDone = RenameReal(From, To, Active->bRealSync ? Flags : Flags & ~MOVEFILE_WRITE_THROUGH);
			const DWORD Error = ::GetLastError();
			if (bDone) Active->Add({ECall::Rename, Path, Local(To)});
			::SetLastError(Error);
			return bDone;
		}

		static BOOL WINAPI OnDelete(LPCWSTR Name)
		{
			const FString Path = Local(Name);
			if (Path.IsEmpty()) return DeleteReal(Name);
			if (const uint32 Error = Active->TooLong(Name) ? ERROR_PATH_NOT_FOUND : Active->Enter(ECall::Delete, Path))
			{
				::SetLastError(Error);
				return 0;
			}
			FScopeLock Lock(&Active->Mutex);
			WIN32_FILE_ATTRIBUTE_DATA Info{};
			DetailsReal(Name, GetFileExInfoStandard, &Info);
			const BOOL bDone = DeleteReal(Name);
			const DWORD Error = ::GetLastError();
			if (bDone)
			{
				Active->Used -= (static_cast<int64>(Info.nFileSizeHigh) << 32) | Info.nFileSizeLow;
				Active->Add({ECall::Delete, Path});
			}
			::SetLastError(Error);
			return bDone;
		}

		static BOOL WINAPI OnDispose(HANDLE File, FILE_INFO_BY_HANDLE_CLASS Class, LPVOID Data, DWORD Size)
		{
			const BOOL bDone = DisposeReal(File, Class, Data, Size);
			FScopeLock Lock(&Active->Mutex);
			if (FHandle* Known = bDone && Class == FileDispositionInfo ? Active->Handles.Find(File) : nullptr)
				Known->bDiscard = *static_cast<const BOOLEAN*>(Data) != 0;
			return bDone;
		}

		static DWORD WINAPI OnAttributes(LPCWSTR Name)
		{
			if (!Active->TooLong(Name)) return AttributesReal(Name);
			::SetLastError(ERROR_PATH_NOT_FOUND);
			return INVALID_FILE_ATTRIBUTES;
		}

		static BOOL WINAPI OnDetails(LPCWSTR Name, GET_FILEEX_INFO_LEVELS Level, LPVOID Data)
		{
			if (!Active->TooLong(Name)) return DetailsReal(Name, Level, Data);
			::SetLastError(ERROR_PATH_NOT_FOUND);
			return 0;
		}

		template<typename T>
		static bool Swap(const uint8* Base, const char* Name, T Hook, T& Real, bool bInstall)
		{
			const auto& Header = *reinterpret_cast<const IMAGE_NT_HEADERS*>(
				Base + reinterpret_cast<const IMAGE_DOS_HEADER*>(Base)->e_lfanew);
			const auto& Table = Header.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
			for (auto* Library = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(Base + Table.VirtualAddress);
				Library->Name; ++Library)
			{
				auto* Label = reinterpret_cast<const IMAGE_THUNK_DATA*>(Base + Library->OriginalFirstThunk);
				auto* Slot = const_cast<IMAGE_THUNK_DATA*>(reinterpret_cast<const IMAGE_THUNK_DATA*>(Base + Library->FirstThunk));
				for (; Label->u1.AddressOfData; ++Label, ++Slot)
				{
					if (IMAGE_SNAP_BY_ORDINAL(Label->u1.Ordinal) || FCStringAnsi::Strcmp(
						reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(Base + Label->u1.AddressOfData)->Name, Name)) continue;
					DWORD Protection = 0;
					if (!::VirtualProtect(&Slot->u1.Function, sizeof(void*), PAGE_READWRITE, &Protection)) return false;
					if (bInstall) Real = reinterpret_cast<T>(Slot->u1.Function);
					Slot->u1.Function = reinterpret_cast<ULONGLONG>(bInstall ? Hook : Real);
					return ::VirtualProtect(&Slot->u1.Function, sizeof(void*), Protection, &Protection) != 0;
				}
			}
			return false;
		}

		static bool Patch(bool bInstall)
		{
			HMODULE Module = nullptr;
			if (!::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
				reinterpret_cast<LPCWSTR>(&FDisk::Patch), &Module)) return false;
			const auto* Base = reinterpret_cast<const uint8*>(Module);
			return Swap(Base, "CreateFileW", &OnCreate, CreateReal, bInstall) & Swap(Base, "ReadFile", &OnRead, ReadReal, bInstall)
				& Swap(Base, "WriteFile", &OnWrite, WriteReal, bInstall) & Swap(Base, "SetEndOfFile", &OnResize, ResizeReal, bInstall)
				& Swap(Base, "FlushFileBuffers", &OnSync, SyncReal, bInstall) & Swap(Base, "CloseHandle", &OnClose, CloseReal, bInstall)
				& Swap(Base, "MoveFileExW", &OnRename, RenameReal, bInstall) & Swap(Base, "DeleteFileW", &OnDelete, DeleteReal, bInstall)
				& Swap(Base, "SetFileInformationByHandle", &OnDispose, DisposeReal, bInstall)
				& Swap(Base, "GetFileAttributesW", &OnAttributes, AttributesReal, bInstall)
				& Swap(Base, "GetFileAttributesExW", &OnDetails, DetailsReal, bInstall)
				& Swap(Base, "SetFilePointerEx", static_cast<decltype(&::SetFilePointerEx)>(&OnSeek), SeekReal, bInstall);
		}

		static BOOL WINAPI OnSeek(HANDLE File, LARGE_INTEGER Move, PLARGE_INTEGER Now, DWORD Method)
		{
			return SeekReal(File, Move, Now, Method);
		}
	};
}

#endif
