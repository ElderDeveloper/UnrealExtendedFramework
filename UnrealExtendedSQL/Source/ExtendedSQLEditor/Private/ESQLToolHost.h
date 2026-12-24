// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformProcess.h"

namespace ESQL
{
	/** The authoring tool as one process for the whole editor. It starts with the first request, and again after it ended or
	 * its files changed. It holds no file open or locked between two requests. Game thread only. */
	class FToolHost
	{
	public:
		static FToolHost& Get();

		/** Hands one request to the tool. Zero and a reason if there is none. */
		int32 Send(const FString& Action, const FString& Source, const FString& Work, const TSharedRef<FJsonObject>& Request, FString& OutError);

		/** True as soon as this request has its answer. Without a reply the tool ended, and the error says how. */
		bool Take(int32 Id, TSharedPtr<FJsonObject>& OutReply, FString& OutError);

		/** Interrupts a request that runs beside others. Its answer still has to be taken. */
		void Cancel(int32 Id);

		/** Ends the process now. Every open request fails, and the next one starts a new process. */
		void Kill(const TCHAR* Reason = nullptr);

		/** Lets the process end by itself, as it does when the editor is gone. */
		void Stop();

		/** What automation measures: requests, processes and bytes since the editor started. */
		int32 NumRequests = 0;
		int32 NumStarts = 0;
		int64 NumReplyBytes = 0;
		/** The time from each request to its answer, added up. */
		double Seconds = 0;
		uint32 ProcessId = 0;

	private:
		struct FPipe
		{
			void* Read = nullptr;
			void* Write = nullptr;
			bool Open(bool bWriteLocal);
			void Close();
		};

		bool Start(FString& OutError);
		bool Write(const FString& Line);
		void Pump();
		void Ended(const FString& Reason);

		FProcHandle Process;
		FPipe Input, Output, Errors;
		TArray<uint8> Partial;
		FString Trace, Version;
		TMap<int32, TPair<FString, double>> Waiting; // Its action, and when it was sent.
		TMap<int32, TPair<TSharedPtr<FJsonObject>, FString>> Answers;
		int32 LastId = 0;
	};
}
