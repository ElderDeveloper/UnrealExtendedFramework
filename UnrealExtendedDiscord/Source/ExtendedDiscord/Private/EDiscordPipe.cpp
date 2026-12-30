// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "EDiscordPipe.h"

#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#elif PLATFORM_LINUX || PLATFORM_MAC
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

/** The platforms that Discord's desktop app runs on. */
#define EDISCORD_HAS_APP (PLATFORM_WINDOWS || PLATFORM_LINUX || PLATFORM_MAC)

namespace EDiscordPipePrivate
{
#if EDISCORD_HAS_APP
	/** Every Discord that runs, such as a test version next to the normal one, has a number of its own. */
	constexpr int32 PipeCount = 10;

	/** Discord reads at once. Only one that hangs lets the game wait this long. */
	constexpr uint32 MaxWaitMilliseconds = 1000;

	/** Nobody reads more than this in one go, so that nothing at the other end can keep the thread busy. */
	constexpr int32 MaxReadBytes = 256 * 1024;
#endif

	EDiscordPipe::FFactory& TestFactory()
	{
		static EDiscordPipe::FFactory Factory;
		return Factory;
	}
}

#if PLATFORM_WINDOWS

class FEDiscordWindowsPipe final : public IEDiscordPipe
{
public:
	FEDiscordWindowsPipe()
		: Done(::CreateEventW(nullptr, /*bManualReset*/ TRUE, /*bInitialState*/ FALSE, nullptr))
	{
	}

	virtual ~FEDiscordWindowsPipe() override
	{
		Close();
		if (Done)
		{
			::CloseHandle(Done);
		}
	}

	virtual bool Open() override
	{
		Close();
		for (int32 Number = 0; Done && Number < EDiscordPipePrivate::PipeCount; ++Number)
		{
			// Any program can open a pipe of this name first. It must not be able to act as the player with it.
			const FString Name = FString::Printf(TEXT("\\\\.\\pipe\\discord-ipc-%d"), Number);
			const HANDLE Opened = ::CreateFileW(*Name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
				FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
			if (Opened != INVALID_HANDLE_VALUE)
			{
				Pipe = Opened;
				return true;
			}
		}
		return false;
	}

	virtual void Close() override
	{
		if (Pipe != INVALID_HANDLE_VALUE)
		{
			::CloseHandle(Pipe);
			Pipe = INVALID_HANDLE_VALUE;
		}
	}

	virtual bool Write(const TArray<uint8>& Bytes) override
	{
		if (Pipe == INVALID_HANDLE_VALUE)
		{
			return false;
		}
		OVERLAPPED Operation = {};
		Operation.hEvent = Done;
		const bool bStarted = ::WriteFile(Pipe, Bytes.GetData(), static_cast<DWORD>(Bytes.Num()), nullptr, &Operation) || ::GetLastError() == ERROR_IO_PENDING;
		if (!bStarted || Finish(Operation) != Bytes.Num())
		{
			Close();
			return false;
		}
		return true;
	}

	virtual bool Read(TArray<uint8>& InOutBytes) override
	{
		if (Pipe == INVALID_HANDLE_VALUE)
		{
			return false;
		}
		DWORD Available = 0;
		if (!::PeekNamedPipe(Pipe, nullptr, 0, nullptr, &Available, nullptr))
		{
			Close();
			return false;
		}
		if (Available == 0)
		{
			return true;
		}

		const int32 Before = InOutBytes.Num();
		const int32 Wanted = FMath::Min(static_cast<int32>(Available), EDiscordPipePrivate::MaxReadBytes);
		InOutBytes.AddUninitialized(Wanted);
		OVERLAPPED Operation = {};
		Operation.hEvent = Done;
		const bool bStarted = ::ReadFile(Pipe, InOutBytes.GetData() + Before, static_cast<DWORD>(Wanted), nullptr, &Operation) || ::GetLastError() == ERROR_IO_PENDING;
		const int32 Got = bStarted ? Finish(Operation) : INDEX_NONE;
		InOutBytes.SetNum(Before + FMath::Max(Got, 0), EAllowShrinking::No);
		if (Got <= 0)
		{
			Close();
			return false;
		}
		return true;
	}

private:
	/** Waits for the operation and returns the bytes it moved, or INDEX_NONE. It has ended either way, so its buffer may go. */
	int32 Finish(OVERLAPPED& Operation)
	{
		const bool bInTime = ::WaitForSingleObject(Done, EDiscordPipePrivate::MaxWaitMilliseconds) == WAIT_OBJECT_0;
		if (!bInTime)
		{
			::CancelIoEx(Pipe, &Operation);
		}
		DWORD Moved = 0;
		const bool bMoved = ::GetOverlappedResult(Pipe, &Operation, &Moved, /*bWait*/ TRUE) != 0;
		return bInTime && bMoved ? static_cast<int32>(Moved) : INDEX_NONE;
	}

	HANDLE Pipe = INVALID_HANDLE_VALUE;

	/** Set when a read or write has ended. */
	HANDLE Done = nullptr;
};

using FEDiscordPlatformPipe = FEDiscordWindowsPipe;

#include "Windows/HideWindowsPlatformTypes.h"

#elif PLATFORM_LINUX || PLATFORM_MAC

class FEDiscordUnixPipe final : public IEDiscordPipe
{
public:
	virtual ~FEDiscordUnixPipe() override
	{
		Close();
	}

	virtual bool Open() override
	{
		Close();
		Socket = ::socket(AF_UNIX, SOCK_STREAM, 0);
		if (Socket == -1)
		{
			return false;
		}
		::fcntl(Socket, F_SETFL, ::fcntl(Socket, F_GETFL, 0) | O_NONBLOCK);
		::fcntl(Socket, F_SETFD, FD_CLOEXEC);
#if PLATFORM_MAC
		// A Discord that closes while the game writes must not end the game with a signal.
		const int On = 1;
		::setsockopt(Socket, SOL_SOCKET, SO_NOSIGPIPE, &On, sizeof(On));
#endif

		for (const FString& Folder : GetFolders())
		{
			for (int32 Number = 0; Number < EDiscordPipePrivate::PipeCount; ++Number)
			{
				const FTCHARToUTF8 Path(*FString::Printf(TEXT("%s/discord-ipc-%d"), *Folder, Number));
				sockaddr_un Address = {};
				Address.sun_family = AF_UNIX;
				if (Path.Length() >= static_cast<int32>(sizeof(Address.sun_path)))
				{
					break;  // a path this long cannot hold a socket
				}
				FMemory::Memcpy(Address.sun_path, Path.Get(), Path.Length());
				if (::connect(Socket, reinterpret_cast<const sockaddr*>(&Address), sizeof(Address)) == 0)
				{
					return true;
				}
			}
		}
		Close();
		return false;
	}

	virtual void Close() override
	{
		if (Socket != -1)
		{
			::close(Socket);
			Socket = -1;
		}
	}

	virtual bool Write(const TArray<uint8>& Bytes) override
	{
#if PLATFORM_MAC
		constexpr int Flags = 0;
#else
		constexpr int Flags = MSG_NOSIGNAL;
#endif
		const double Deadline = FPlatformTime::Seconds() + EDiscordPipePrivate::MaxWaitMilliseconds / 1000.0;
		int32 Sent = 0;
		while (Socket != -1 && Sent < Bytes.Num())
		{
			const int64 Result = ::send(Socket, Bytes.GetData() + Sent, Bytes.Num() - Sent, Flags);
			if (Result > 0)
			{
				Sent += static_cast<int32>(Result);
			}
			else if (Result < 0 && IsBusy() && FPlatformTime::Seconds() < Deadline)
			{
				pollfd Wait = { Socket, POLLOUT, 0 };
				::poll(&Wait, 1, 100);
			}
			else
			{
				Close();
			}
		}
		return Socket != -1;
	}

	virtual bool Read(TArray<uint8>& InOutBytes) override
	{
		uint8 Buffer[4096];
		for (int32 Total = 0; Socket != -1 && Total < EDiscordPipePrivate::MaxReadBytes;)
		{
			const int64 Result = ::recv(Socket, Buffer, sizeof(Buffer), 0);
			if (Result > 0)
			{
				InOutBytes.Append(Buffer, static_cast<int32>(Result));
				Total += static_cast<int32>(Result);
			}
			else if (Result < 0 && errno == EINTR)
			{
				continue;
			}
			else if (Result < 0 && IsBusy())
			{
				return true;
			}
			else
			{
				Close();
			}
		}
		return Socket != -1;
	}

private:
	/** The last call failed only because it would have had to wait. */
	static bool IsBusy()
	{
		return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
	}

	static TArray<FString> GetFolders()
	{
		TArray<FString> Roots;
		for (const TCHAR* Variable : { TEXT("XDG_RUNTIME_DIR"), TEXT("TMPDIR"), TEXT("TMP"), TEXT("TEMP") })
		{
			FString Root = FPlatformMisc::GetEnvironmentVariable(Variable);
			while (Root.Len() > 1 && Root.EndsWith(TEXT("/")))
			{
				Root.LeftChopInline(1);
			}
			if (!Root.IsEmpty())
			{
				Roots.AddUnique(Root);
			}
		}
		Roots.AddUnique(TEXT("/tmp"));

		TArray<FString> Folders;
		for (const FString& Root : Roots)
		{
			Folders.Add(Root);
#if PLATFORM_LINUX
			// Where Discord keeps it when it comes as a Flatpak or a Snap.
			Folders.Add(Root / TEXT("app/com.discordapp.Discord"));
			Folders.Add(Root / TEXT("snap.discord"));
#endif
		}
		return Folders;
	}

	int Socket = -1;
};

using FEDiscordPlatformPipe = FEDiscordUnixPipe;

#endif

bool EDiscordPipe::IsSupported()
{
	return EDISCORD_HAS_APP || IsTesting();
}

TUniquePtr<IEDiscordPipe> EDiscordPipe::Create()
{
	if (IsTesting())
	{
		return EDiscordPipePrivate::TestFactory()();
	}
#if EDISCORD_HAS_APP
	return MakeUnique<FEDiscordPlatformPipe>();
#else
	return nullptr;
#endif
}

void EDiscordPipe::SetFactoryForTests(FFactory Factory)
{
	EDiscordPipePrivate::TestFactory() = MoveTemp(Factory);
}

bool EDiscordPipe::IsTesting()
{
	return static_cast<bool>(EDiscordPipePrivate::TestFactory());
}
