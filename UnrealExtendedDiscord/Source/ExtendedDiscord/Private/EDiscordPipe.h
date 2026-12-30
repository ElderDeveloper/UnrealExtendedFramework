// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Templates/UniquePtr.h"

/**
 * The line to the player's Discord app: a named pipe on Windows, a local socket on macOS and Linux.
 *
 * Used from one thread. No call waits for Discord longer than about a second, so a Discord that hangs
 * cannot keep the game from closing.
 */
class IEDiscordPipe
{
public:
	virtual ~IEDiscordPipe() = default;

	/** Connects to the first Discord app that answers. Returns false when none is running. */
	virtual bool Open() = 0;

	virtual void Close() = 0;

	/** Sends all of Bytes. Closes the pipe and returns false when that is not possible. */
	virtual bool Write(const TArray<uint8>& Bytes) = 0;

	/** Appends what has arrived, without waiting for more. Returns false when the other end has closed the pipe. */
	virtual bool Read(TArray<uint8>& InOutBytes) = 0;
};

namespace EDiscordPipe
{
	using FFactory = TFunction<TUniquePtr<IEDiscordPipe>()>;

	/** Whether a Discord app can be reached on this platform at all. */
	bool IsSupported();

	/** Null where it is not supported. */
	TUniquePtr<IEDiscordPipe> Create();

	/** Tests put a Discord of their own in place, on every platform and in the editor. Null ends that. Game thread. */
	void SetFactoryForTests(FFactory Factory);
	bool IsTesting();
}
