// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#include "ESGPageHost.h"

#include "../Page/ESGPage.gen.h"
#include "../Script/ESGScript.h"
#include "Dom/JsonObject.h"
#include "ESGPageSqlite.h"
#include "ESGProfileDocument.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Windows/WindowsHWrapper.h"

namespace ESG::Page
{
	namespace
	{
		FPage& Now() { return *FPage::Get(); }

		bool Is(const FStr* Name, const TCHAR* Text) { return SameText(Name->View(), Text); }

		[[noreturn]] void ThrowNamed(const TCHAR* Name, const FString& Message) { ThrowError(Message, Name); }

		// ---- files ----
		FString NativePath(const FString& Path)
		{
			const FString Full = FPaths::ConvertRelativePathToFull(Path).Replace(TEXT("/"), TEXT("\\"));
			return Full.Len() < 248 || Full.StartsWith(TEXT("\\\\")) ? Full : TEXT("\\\\?\\") + Full;
		}

		enum class EPut { Done, NoRoom, Held };

		/** Writes a file beside the old one and swaps them in one step, so that there is always a whole file. Unreal's own Move takes the old one away first. */
		EPut PutFile(const FString& Path, const void* Data, int64 Size)
		{
			IPlatformFile& Disk = FPlatformFileManager::Get().GetPlatformFile();
			const FString Beside = Path + TEXT(".") + FGuid::NewGuid().ToString(EGuidFormats::Short) + TEXT(".tmp");
			bool bWritten = false;
			if (Disk.CreateDirectoryTree(*FPaths::GetPath(Path)))
				if (const TUniquePtr<IFileHandle> File{Disk.OpenWrite(*Beside)}) bWritten = File->Write((const uint8*)Data, Size) && File->Flush(true);
			const bool bDone = bWritten && ::MoveFileExW(*NativePath(Beside), *NativePath(Path), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
			if (!bDone) Disk.DeleteFile(*Beside);
			return bDone ? EPut::Done : bWritten ? EPut::Held : EPut::NoRoom;
		}

		EPut PutText(const FString& Path, const FString& Text) { const FTCHARToUTF8 Utf8(*Text, Text.Len()); return PutFile(Path, Utf8.Get(), Utf8.Length()); }

		struct FFile final : FHost
		{
			FString Name, Path;
			FVal Bytes;

			virtual void Visit(void (*Call)(FBox*, void*), void* Data) const override { Each(Bytes, Call, Data); }
			virtual FVal Get(FStr* K) override
			{
				if (Is(K, TEXT("name"))) return Text(Name);
				if (Is(K, TEXT("path"))) return Text(Path);
				return FVal();
			}
			virtual bool Can(FStr* M) const override { return Is(M, TEXT("arrayBuffer")) || Is(M, TEXT("text")); }
			virtual FVal Send(FStr* M, const FCall& C) override
			{
				if (IsUndef(Bytes))
				{
					TArray<uint8> Data;
					if (!FFileHelper::LoadFileToArray(Data, *Path, FILEREAD_Silent)) ThrowNamed(TEXT("NotFoundError"), FString::Printf(TEXT("%s cannot be read."), *Name));
					Bytes = FVal(new FBytes(MoveTemp(Data)));
				}
				if (Is(M, TEXT("arrayBuffer"))) return Bytes;
				FString Out;
				FFileHelper::BufferToString(Out, Bytes.As<FBytes>()->Data.GetData(), Bytes.As<FBytes>()->Data.Num());
				return Text(Out);
			}
		};

		/** Collects what is written and puts it in place of the file at the end, all of it or nothing. */
		struct FWriter final : FHost
		{
			FString Path;
			TArray<uint8> Data;
			TSharedPtr<TArray<uint8>> ProfileImage;

			virtual bool Can(FStr* M) const override { return Is(M, TEXT("write")) || Is(M, TEXT("close")); }
			virtual FVal Send(FStr* M, const FCall& C) override
			{
				if (Is(M, TEXT("write")))
				{
					if (C[0].Is(EKind::Bytes)) Data.Append(C[0].As<FBytes>()->Data);
					else { const FString Out = ToFString(C[0]); const FTCHARToUTF8 Utf8(*Out); Data.Append((const uint8*)Utf8.Get(), Utf8.Length()); }
					return FVal();
				}
				if (ProfileImage)
				{
					FString Error;
					if (!Now().Outside.Profile->Save(Data, Error))
						ThrowError(Error.IsEmpty() ? TEXT("The SQL Workbench refused the changes.") : Error);
					// The page verifies a save by reading it back byte-for-byte before clearing edits.
					*ProfileImage = MoveTemp(Data);
					return FVal();
				}
				IFileManager& Files = IFileManager::Get();
				if (Files.IsReadOnly(*Path) && Now().Outside.CheckOut) Now().Outside.CheckOut(Path);
				if (Files.IsReadOnly(*Path)) ThrowNamed(TEXT("Error"), FString::Printf(TEXT("%s is read-only. Check it out first."), *FPaths::GetCleanFilename(Path)));
				// SQLite would write the rest of an old log into the new file.
				for (const TCHAR* Log : {TEXT("-wal"), TEXT("-journal")})
					if (Files.FileSize(*(Path + Log)) > 0) ThrowNamed(TEXT("Error"), FString::Printf(TEXT("%s still holds changes to the file on disk. Close the program that wrote it, or let it open the database once more."), *FPaths::GetCleanFilename(Path + Log)));
				switch (PutFile(Path, Data.GetData(), Data.Num()))
				{
				case EPut::NoRoom: ThrowNamed(TEXT("Error"), FString::Printf(TEXT("The folder of %s cannot be written."), *FPaths::GetCleanFilename(Path)));
				case EPut::Held: ThrowNamed(TEXT("NoModificationAllowedError"), TEXT("Another program has the file open."));
				default: return FVal();
				}
			}
		};

		/** A file that later saves go to. */
		struct FHandle final : FHost
		{
			FString Path;
			TSharedPtr<TArray<uint8>> ProfileImage;

			explicit FHandle(const FString& InPath) : Path(FPaths::ConvertRelativePathToFull(InPath)) {}
			explicit FHandle(const IProfileDocument& Profile) : Path(Profile.Name()), ProfileImage(MakeShared<TArray<uint8>>()) {}
			virtual FVal Get(FStr* K) override
			{
				if (Is(K, TEXT("name"))) return Text(FPaths::GetCleanFilename(Path));
				if (Is(K, TEXT("kind"))) return Text(TEXT("file"));
				if (Is(K, TEXT("path"))) return Text(Path);
				return FVal();
			}
			virtual bool Can(FStr* M) const override
			{
				for (const TCHAR* N : {TEXT("getFile"), TEXT("createWritable"), TEXT("queryPermission"), TEXT("requestPermission"), TEXT("isSameEntry")}) if (Is(M, N)) return true;
				return false;
			}
			virtual FVal Send(FStr* M, const FCall& C) override
			{
				if (Is(M, TEXT("getFile")))
				{
					if (ProfileImage)
					{
						// Load once from the page's current schema. A stale save is refused by the document.
						if (ProfileImage->IsEmpty())
						{
							if (!C[0].Is(EKind::Bytes)) ThrowError(TEXT("Missing gameplay schema."));
							FString Error;
							TArray<uint8> Data;
							if (!Now().Outside.Profile->Load(C[0].As<FBytes>()->Data, Data, Error) || Data.IsEmpty())
								ThrowError(Error.IsEmpty() ? TEXT("The SQL Workbench did not supply a gameplay database.") : Error);
							*ProfileImage = MoveTemp(Data);
						}
					}
					else if (!FPaths::FileExists(Path)) ThrowNamed(TEXT("NotFoundError"), FString::Printf(TEXT("%s is not there."), *Path));
					FFile* const F = new FFile();
					F->Name = FPaths::GetCleanFilename(Path);
					F->Path = Path;
					if (ProfileImage) F->Bytes = FVal(new FBytes(*ProfileImage));
					return FVal(F);
				}
				if (Is(M, TEXT("createWritable"))) { FWriter* const W_ = new FWriter(); W_->Path = Path; W_->ProfileImage = ProfileImage; return FVal(W_); }
				if (Is(M, TEXT("isSameEntry"))) return FVal(C[0].Is(EKind::Host) && FPaths::IsSamePath(ToFString(ESG::Page::Get(C[0], FStr::Intern(TEXT("path")))), Path));
				return Text(TEXT("granted"));
			}
		};

		const TCHAR* const DatabaseKinds = TEXT("SQLite database (*.db;*.sqlite;*.sqlite3)|*.db;*.sqlite;*.sqlite3|All files (*.*)|*.*");

		// ---- what a browser keeps ----
		struct FStorage final : FHost
		{
			static FString PathOf(const FVal& Key)
			{
				FString Name = ToFString(Key);
				for (TCHAR& C : Name) if (!FChar::IsAlnum(C) && C != '-' && C != '_') C = '_';
				return Now().Outside.Folder / TEXT("Store") / Name + TEXT(".txt");
			}
			virtual bool Can(FStr* M) const override { return Is(M, TEXT("getItem")) || Is(M, TEXT("setItem")) || Is(M, TEXT("removeItem")); }
			virtual FVal Send(FStr* M, const FCall& C) override
			{
				const FString Path = PathOf(C[0]);
				if (Is(M, TEXT("getItem"))) { FString Out; return FFileHelper::LoadFileToString(Out, *Path, FFileHelper::EHashOptions::None, FILEREAD_Silent) ? Text(Out) : Null; }
				if (Is(M, TEXT("removeItem"))) { IFileManager::Get().Delete(*Path, false, true, true); return FVal(); }
				if (PutText(Path, ToFString(C[1])) != EPut::Done) ThrowError(TEXT("The draft cannot be written."));
				return FVal();
			}
		};

		struct FLocation final : FHost
		{
			virtual FVal Get(FStr* K) override { return Text(Is(K, TEXT("hash")) ? Now().Hash : Is(K, TEXT("pathname")) ? FString(TEXT("/")) : FString()); }
			virtual bool Set(FStr* K, const FVal& V) override { if (Is(K, TEXT("hash"))) Now().Hash = ToFString(V); return true; }
		};

		/** A moment, for the time on a clock. */
		struct FMoment final : FHost
		{
			const double At;

			explicit FMoment(double InAt) : At(InAt) {}
			virtual bool Can(FStr* M) const override { return Is(M, TEXT("toTimeString")); }
			virtual FVal Send(FStr* M, const FCall& C) override { return Text((FDateTime(1970, 1, 1) + FTimespan::FromMilliseconds(At) + (FDateTime::Now() - FDateTime::UtcNow())).ToString(TEXT("%H:%M:%S"))); }
		};

		FVal Function(TFunction<FVal(const FCall&)> Body) { return Native(MoveTemp(Body)); }
		FStr* Atom(const TCHAR* Name) { return FStr::Intern(Name); }

		// ---- SHA-256, as crypto.subtle has it ----
		TArray<uint8> Digest(const TArray<uint8>& In)
		{
			static const uint32 K[64] = {
				0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
				0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
				0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
				0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
			uint32 H[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
			const auto Turn = [](uint32 V, int32 N) { return V >> N | V << (32 - N); };
			const auto Block = [&](const uint8* P)
			{
				uint32 W[64], S[8];
				for (int32 I = 0; I < 16; ++I) W[I] = (uint32)P[I * 4] << 24 | (uint32)P[I * 4 + 1] << 16 | (uint32)P[I * 4 + 2] << 8 | P[I * 4 + 3];
				for (int32 I = 16; I < 64; ++I) W[I] = W[I - 16] + (Turn(W[I - 15], 7) ^ Turn(W[I - 15], 18) ^ W[I - 15] >> 3) + W[I - 7] + (Turn(W[I - 2], 17) ^ Turn(W[I - 2], 19) ^ W[I - 2] >> 10);
				FMemory::Memcpy(S, H, sizeof(S));
				for (int32 I = 0; I < 64; ++I)
				{
					const uint32 T1 = S[7] + (Turn(S[4], 6) ^ Turn(S[4], 11) ^ Turn(S[4], 25)) + (S[4] & S[5] ^ ~S[4] & S[6]) + K[I] + W[I], T2 = (Turn(S[0], 2) ^ Turn(S[0], 13) ^ Turn(S[0], 22)) + (S[0] & S[1] ^ S[0] & S[2] ^ S[1] & S[2]);
					for (int32 J = 7; J > 0; --J) S[J] = S[J - 1];
					S[4] += T1;
					S[0] = T1 + T2;
				}
				for (int32 I = 0; I < 8; ++I) H[I] += S[I];
			};
			const int64 Whole = In.Num() / 64 * 64;
			for (int64 At = 0; At < Whole; At += 64) Block(In.GetData() + At);
			uint8 Tail[128] = {};
			const int32 Left = (int32)(In.Num() - Whole), Size = Left < 56 ? 64 : 128;
			FMemory::Memcpy(Tail, In.GetData() + Whole, Left);
			Tail[Left] = 0x80;
			const uint64 Bits = (uint64)In.Num() * 8;
			for (int32 I = 0; I < 8; ++I) Tail[Size - 1 - I] = (uint8)(Bits >> I * 8);
			for (int32 At = 0; At < Size; At += 64) Block(Tail + At);
			TArray<uint8> Out;
			for (const uint32 V : H) for (int32 I = 3; I >= 0; --I) Out.Add((uint8)(V >> I * 8));
			return Out;
		}

		/** Four bytes of a buffer as one number. */
		struct FNumbers final : FHost
		{
			TRef<FBytes> Bytes;
			const bool bFloat;

			FNumbers(const FVal& From, bool bInFloat) : Bytes(From.Is(EKind::Bytes) ? From.As<FBytes>() : new FBytes()), bFloat(bInFloat) { if (From.IsNumber()) Bytes->Data.SetNumZeroed(I32(From.Number) * 4); }
			virtual void Visit(void (*Call)(FBox*, void*), void* Data) const override { Call(Bytes, Data); }
			virtual FVal Get(FStr* Key) override { return Is(Key, TEXT("buffer")) ? FVal(Bytes.Get()) : Is(Key, TEXT("length")) ? FVal(Bytes->Data.Num() / 4) : FVal(); }
			virtual FVal GetPlace(int32 At) override
			{
				if (At < 0 || (At + 1) * 4 > Bytes->Data.Num()) return FVal();
				const uint8* const From = Bytes->Data.GetData() + At * 4;
				return FVal(bFloat ? (double)*(const float*)From : (double)*(const uint32*)From);
			}
			virtual void SetPlace(int32 At, const FVal& Value) override
			{
				if (At < 0 || (At + 1) * 4 > Bytes->Data.Num()) return;
				uint8* const To = Bytes->Data.GetData() + At * 4;
				if (bFloat) *(float*)To = (float)ESG::Page::Num(Value); else *(uint32*)To = (uint32)I32(ESG::Page::Num(Value));
			}
		};
	}

	// ---- observers ----
	FObserver::FObserver(const FVal& InCall) : Call(InCall)
	{
		if (FPage* P_ = FPage::Get()) P_->Observers.Add(this);
	}

	void FObserver::Drop()
	{
		if (FPage* P_ = FPage::Get()) P_->Observers.Remove(this);
		Seen.Empty();
		Call = FVal();
	}

	bool FObserver::Can(FStr* M) const { return Is(M, TEXT("observe")) || Is(M, TEXT("disconnect")) || Is(M, TEXT("unobserve")); }

	FVal FObserver::Send(FStr* M, const FCall& C)
	{
		if (Is(M, TEXT("observe"))) { if (C[0].Is(EKind::Host)) Seen.Add({static_cast<FElement*>(C[0].As<FHost>()), FVector2f(-1, -1)}); Now().Changed(); }
		else if (Is(M, TEXT("disconnect"))) Seen.Empty();
		else Seen.RemoveAll([&](const FSeen& S) { return C[0].IsBox() && S.Of.Get() == C[0].Box(); });
		return FVal();
	}

	// ---- window and document ----

	namespace
	{
		struct FWindow final : FTarget
		{
			TRef<FObj> Own = new FObj();

			FWindow()
			{
				const FOutside& O = Now().Outside;
				if (O.Profile) Own->Set(Atom(TEXT("esgProfile")), FVal(new FHandle(*O.Profile)));
				if (O.Engine.IsEmpty()) return;
				Own->Set(Atom(TEXT("esgHost")), Obj({{Atom(TEXT("name")), Text(O.Engine)}, {Atom(TEXT("project")), Text(O.Project)},
					{Atom(TEXT("hasAsset")), Function([](const FCall& C) { return FVal(Now().Outside.HasAsset(ToFString(C[0]))); })},
					{Atom(TEXT("pickAsset")), Function([](const FCall& C) { return Text(Now().Outside.PickAsset(ToFString(C[0]))); })},
					{Atom(TEXT("showAsset")), Function([](const FCall& C) { Now().Outside.ShowAsset(ToFString(C[0])); return FVal(); })}}));
			}
			virtual void Visit(void (*Call)(FBox*, void*), void* Data) const override { FTarget::Visit(Call, Data); if (Own) Call(Own, Data); }
			virtual void Drop() override { FTarget::Drop(); Own.Reset(); }
			virtual FVal Get(FStr* K) override
			{
				if (Is(K, TEXT("innerWidth"))) return FVal((double)Now().View.Width);
				if (Is(K, TEXT("innerHeight"))) return FVal((double)Now().View.Height);
				if (Is(K, TEXT("showOpenFilePicker")) || Is(K, TEXT("showSaveFilePicker")) || Is(K, TEXT("crypto"))) return Now().HostOf(K->Text);
				const FVal* const V_ = Own ? Own->Peek(K) : nullptr;
				return V_ ? *V_ : FVal();
			}
			virtual bool Set(FStr* K, const FVal& V_) override { if (Own) Own->Set(K, V_); return true; }
			virtual bool Can(FStr* M) const override { return Is(M, TEXT("addEventListener")) || Is(M, TEXT("removeEventListener")); }
			virtual FVal Send(FStr* M, const FCall& C) override { Listen(C, Is(M, TEXT("addEventListener"))); return FVal(); }
		};

		struct FDocument final : FTarget
		{
			virtual FVal Get(FStr* K) override
			{
				switch (NameOf(K))
				{
				case EName::documentElement: return FVal(Now().Html.Get());
				case EName::body: return FVal(Now().Body.Get());
				case EName::activeElement: return FVal(Now().Active ? Now().Active.Get() : Now().Body.Get());
				case EName::title: return Text(Now().Title);
				default: return FVal();
				}
			}
			virtual bool Set(FStr* K, const FVal& V_) override { if (NameOf(K) == EName::title) Now().Title = ToFString(V_); return true; }
			virtual bool Can(FStr* M) const override
			{
				switch (NameOf(M))
				{
				case EName::addEventListener: case EName::removeEventListener: case EName::getElementById: case EName::createElement: case EName::createElementNS: case EName::createTextNode: case EName::querySelector: case EName::querySelectorAll:
				case EName::elementFromPoint: case EName::execCommand: return true;
				default: return false;
				}
			}
			static FElement* ById(FElement& E, const FStr* Id)
			{
				if (E.Id && E.Id->Equals(*Id)) return &E;
				for (FNode* N = E.First; N; N = N->Next) if (FElement* C = N->Element()) if (FElement* Found = ById(*C, Id)) return Found;
				return nullptr;
			}
			virtual FVal Send(FStr* M, const FCall& C) override
			{
				switch (NameOf(M))
				{
				case EName::addEventListener: Listen(C, true); return FVal();
				case EName::removeEventListener: Listen(C, false); return FVal();
				case EName::getElementById: return FVal(ById(*Now().Html, ToText(C[0]).Str()));
				case EName::createElement: return FVal(new FElement(ToText(C[0]).Str()->ToAtom(), false));
				case EName::createElementNS: { FStr* const Tag = ToText(C[1]).Str()->ToAtom(); return FVal(new FElement(Tag, !Is(Tag, TEXT("foreignObject")))); }
				case EName::createTextNode: return FVal(new FTextNode(ToFString(C[0])));
				case EName::querySelector: return QueryIn(*Now().Html, C[0], false);
				case EName::querySelectorAll: return QueryIn(*Now().Html, C[0], true);
				case EName::elementFromPoint: Now().Update(); return FVal(Now().ElementAt(FVector2f((float)Num(C[0]), (float)Num(C[1]))));
				default: return FVal(false);
				}
			}
		};
	}

	FTarget* MakeWindow() { return new FWindow(); }
	FTarget* MakeDocument() { return new FDocument(); }

	void TickProfile(FPage& Page)
	{
		IProfileDocument& Profile = *Page.Outside.Profile;
		Page.Guard([&]
		{
			if (!Truthy(Do(F_profileReady, {}))) return;
			const FVal Handle = Page.Window->Get(Atom(TEXT("esgProfile")));
			if (!Handle.Is(EKind::Host)) return;
			TArray<uint8> Data;
			FString Error;
			if (!Profile.PollRefresh(Data, Error)) return;
			// A page that failed to read the project must never write an older
			// image against a revision it has not reviewed.
			bool bAccepted = false;
			ON_SCOPE_EXIT { Profile.FinishRefresh(bAccepted); };
			if (!Error.IsEmpty())
			{
				Do(F_toast, {Text(TEXT("Could not update Gameplay. ") + Error), Text(TEXT("bad"))});
				return;
			}
			*Handle.As<FHandle>()->ProfileImage = MoveTemp(Data);
			bAccepted = Truthy(Do(F_refreshProfile, {}));
		});
	}

	FVal DroppedFile(const FString& Path)
	{
		const FVal Handle(new FHandle(Path));
		const FVal Item = Obj({{Atom(TEXT("kind")), Text(TEXT("file"))}, {Atom(TEXT("getAsFile")), Function([Handle](const FCall&) { return Send(Handle, FStr::Intern(TEXT("getFile")), {}); })}, {Atom(TEXT("getAsFileSystemHandle")), Function([Handle](const FCall&) { return Handle; })}});
		return Obj({{Atom(TEXT("items")), Arr({Item})}});
	}

	FVal FPage::HostOf(const TCHAR* Name)
	{
		const FString N(Name);
		if (N == TEXT("window") || N == TEXT("globalThis")) return FVal(Window.Get());
		if (N == TEXT("document")) return FVal(Document.Get());
		if (N == TEXT("addEventListener")) return Function([this](const FCall& C) { Window->Listen(C, true); return FVal(); });
		if (N == TEXT("Boolean")) return Function([](const FCall& C) { return FVal(Truthy(C[0])); });
		if (N == TEXT("Number")) return Function([](const FCall& C) { return FVal(C.Num ? Num(C[0]) : 0); });
		if (N == TEXT("String")) return Function([](const FCall& C) { return ToText(C[0]); });
		if (N == TEXT("RegExp")) return Function([](const FCall& C) { const FString A_ = ToFString(C[0]), B = IsNil(C[1]) ? FString() : ToFString(C[1]); return MakeRegex(A_, B); });
		if (N == TEXT("structuredClone")) return Function([](const FCall& C) { return DeepCopy(C[0]); });
		if (N == TEXT("queueMicrotask")) return Function([this](const FCall& C) { Later.Add(C[0]); return FVal(); });
		if (N == TEXT("setTimeout")) return Function([this](const FCall& C) { const double Wait = FMath::Max(0., IsUndef(C[1]) ? 0 : Num(C[1])) / 1000; if (Wait <= LongestWait) Timers.Add({NextId, Now + Wait, C[0]}); return FVal(NextId++); });
		if (N == TEXT("clearTimeout")) return Function([this](const FCall& C) { const int32 Id = C[0].IsNumber() ? I32(C[0].Number) : 0; Timers.RemoveAll([Id](const FTimer& T) { return T.Id == Id; }); return FVal(); });
		if (N == TEXT("requestAnimationFrame")) return Function([this](const FCall& C) { Frames.Add({NextId, 0, C[0]}); return FVal(NextId++); });
		if (N == TEXT("cancelAnimationFrame")) return Function([this](const FCall& C) { const int32 Id = C[0].IsNumber() ? I32(C[0].Number) : 0; Frames.RemoveAll([Id](const FTimer& T) { return T.Id == Id; }); return FVal(); });
		if (N == TEXT("matchMedia")) return Function([this](const FCall& C) { return Obj({{Atom(TEXT("matches")), FVal(View.bReduced && ToFString(C[0]).Contains(TEXT("reduced-motion")))}}); });
		if (N == TEXT("localStorage")) return FVal(new FStorage());
		if (N == TEXT("location")) return FVal(new FLocation());
		if (N == TEXT("history")) return Obj({{Atom(TEXT("replaceState")), Function([this](const FCall& C) { const FString Url = ToFString(C[2]); int32 At = 0; Hash = Url.FindChar('#', At) ? Url.Mid(At) : FString(); return FVal(); })}});
		if (N == TEXT("navigator")) return Obj({{Atom(TEXT("clipboard")), Obj({{Atom(TEXT("writeText")), Function([this](const FCall& C) { if (Outside.Copy) Outside.Copy(ToFString(C[0])); return FVal(); })}})}});
		if (N == TEXT("crypto")) return Obj({{Atom(TEXT("subtle")), Obj({{Atom(TEXT("digest")), Function([](const FCall& C) { return FVal(new FBytes(Digest(C[1].As<FBytes>()->Data))); })}})}});
		if (N == TEXT("decodeURIComponent")) return Function([](const FCall& C) { return C[0]; });
		if (N == TEXT("showOpenFilePicker")) return Function([this](const FCall& C)
		{
			const FString Path = Outside.Open ? Outside.Open(TEXT("Open a gameplay database"), DatabaseKinds) : FString();
			if (Path.IsEmpty()) ThrowNamed(TEXT("AbortError"), TEXT("Nothing was chosen."));
			return Arr({FVal(new FHandle(Path))});
		});
		if (N == TEXT("showSaveFilePicker")) return Function([this](const FCall& C)
		{
			FString Path = Outside.Save ? Outside.Save(TEXT("Save the gameplay database"), DatabaseKinds, ToFString(ESG::Page::Get(C[0], Atom(TEXT("suggestedName"))))) : FString();
			if (Path.IsEmpty()) ThrowNamed(TEXT("AbortError"), TEXT("Nothing was chosen."));
			if (FPaths::GetExtension(Path).IsEmpty()) Path += TEXT(".db");
			return FVal(new FHandle(Path));
		});
		return FVal();
	}

	FVal FPage::Make(FStr* Name, const FVal* Args, int32 Num)
	{
		if (Is(Name, TEXT("Uint8Array")))
		{
			if (Num && Args[0].Is(EKind::Bytes)) return Args[0];
			TArray<uint8> Data;
			if (Num && Args[0].IsNumber()) Data.SetNumZeroed(I32(Args[0].Number));
			else if (Num) for (FIter It(Args[0]); It.Next();) Data.Add((uint8)I32(ESG::Page::Num(It.Value)));
			return FVal(new FBytes(MoveTemp(Data)));
		}
		if (Is(Name, TEXT("Float32Array")) || Is(Name, TEXT("Uint32Array"))) return FVal(new FNumbers(Num ? Args[0] : FVal(), Is(Name, TEXT("Float32Array"))));
		if (Is(Name, TEXT("ResizeObserver"))) return FVal(new FObserver(Num ? Args[0] : FVal()));
		if (Is(Name, TEXT("Date"))) return FVal(new FMoment(Num ? ESG::Page::Num(Args[0]) : DateNow()));
		if (Is(Name, TEXT("Blob")))
		{
			// The script only asks how many bytes a text takes.
			double Size = 0;
			if (Num) for (FIter It(Args[0]); It.Next();) Size += It.Value.Is(EKind::Bytes) ? It.Value.As<FBytes>()->Data.Num() : FTCHARToUTF8(*ToFString(It.Value)).Length();
			return Obj({{FStr::Intern(TEXT("size")), FVal(Size)}});
		}
		if (Is(Name, TEXT("File")))
		{
			FFile* const F = new FFile();
			F->Bytes = Num ? ItemAt(Args[0], 0) : FVal(new FBytes());
			F->Name = Num > 1 ? ToFString(Args[1]) : FString();
			return FVal(F);
		}
		ThrowError(FString::Printf(TEXT("%s is not defined"), *FString(Name->View())), TEXT("ReferenceError"));
	}

	FVal New(FStr* Name, const FVal* Args, int32 Num) { return Now().Make(Name, Args, Num); }

	// ---- functions of the page that the window has in its own way ----
	FVal N_loadEngine(const FCall& C)
	{
		return MakeSqlite();
	}

	static FString RecentPath() { return Now().Outside.Folder / TEXT("Recent.json"); }
	static FVal ReadRecent()
	{
		FString Text_;
		if (!FFileHelper::LoadFileToString(Text_, *RecentPath(), FFileHelper::EHashOptions::None, FILEREAD_Silent)) return NewArr();
		try { const FVal List = JsonParse(Text(Text_)); return List.Arr() ? List : NewArr(); }
		catch (const FThrow&) { return NewArr(); }
	}

	FVal N_recents(const FCall& C)
	{
		if (Now().Outside.Profile) return NewArr();
		const FVal List = ReadRecent();
		static FStr* const Path = Atom(TEXT("path"));
		static FStr* const Handle = Atom(TEXT("handle"));
		static FStr* const Bytes = Atom(TEXT("bytes"));
		TArray<FVal> Out;
		for (FIter It(List); It.Next();)
		{
			const FString File = ToFString(Get(It.Value, Path));
			if (Truthy(Get(It.Value, Atom(TEXT("kept")))))
			{
				TArray<uint8> Data;
				if (!FFileHelper::LoadFileToArray(Data, *File, FILEREAD_Silent)) continue;
				Put(It.Value, Bytes, FVal(new FBytes(MoveTemp(Data))));
			}
			else Put(It.Value, Handle, FVal(new FHandle(File)));
			Out.Add(It.Value);
		}
		return ArrOf(MoveTemp(Out));
	}

	static void WriteRecent(const FVal& List) { PutText(RecentPath(), ToFString(JsonText(List, FVal(), FVal(2.)))); }

	static FVal WithoutRecent(const FVal& Key, int32 Most)
	{
		const FVal List = ReadRecent();
		static FStr* const KeyName = Atom(TEXT("key"));
		TArray<FVal> Out;
		for (FIter It(List); It.Next();)
		{
			if (!Same(Get(It.Value, KeyName), Key) && Out.Num() < Most) { Out.Add(It.Value); continue; }
			// A file that only this window kept goes with its line.
			if (Truthy(Get(It.Value, Atom(TEXT("kept"))))) IFileManager::Get().Delete(*ToFString(Get(It.Value, Atom(TEXT("path")))), false, true, true);
		}
		return ArrOf(MoveTemp(Out));
	}

	FVal N_remember(const FCall& C)
	{
		const FVal Key = Get(C[0], Atom(TEXT("key"))), Handle = Get(C[0], Atom(TEXT("handle"))), Bytes = Get(C[0], Atom(TEXT("bytes")));
		const FVal Line = Obj({{Atom(TEXT("key")), Key}, {Atom(TEXT("name")), Get(C[0], Atom(TEXT("name")))}, {Atom(TEXT("at")), FVal(DateNow())}});
		const FVal List = WithoutRecent(Key, 7);
		if (Handle.Is(EKind::Host)) Put(Line, Atom(TEXT("path")), Get(Handle, Atom(TEXT("path"))));
		else if (Bytes.Is(EKind::Bytes))
		{
			const FString Path = Now().Outside.Folder / TEXT("Files") / ToFString(Key) + TEXT(".db");
			PutFile(Path, Bytes.As<FBytes>()->Data.GetData(), Bytes.As<FBytes>()->Data.Num());
			Put(Line, Atom(TEXT("path")), Text(Path));
			Put(Line, Atom(TEXT("kept")), FVal(true));
		}
		List.Arr()->Items.Insert(Line, 0);
		WriteRecent(List);
		return FVal();
	}

	FVal N_forget(const FCall& C)
	{
		IFileManager::Get().Delete(*FStorage::PathOf(Text(TEXT("esg-draft:") + ToFString(C[0]))), false, true, true);
		WriteRecent(WithoutRecent(C[0], 100));
		return FVal();
	}

	FVal N_download(const FCall& C)
	{
		const FString Name = ToFString(C[0]), Kind = FPaths::GetExtension(Name);
		const FString Path = Now().Outside.Save ? Now().Outside.Save(TEXT("Save a file"), FString::Printf(TEXT("%s file (*.%s)|*.%s|All files (*.*)|*.*"), *Kind.ToUpper(), *Kind, *Kind), Name) : FString();
		if (Path.IsEmpty()) return FVal();
		FWriter* const W_ = new FWriter();
		const FVal Keep(W_);
		W_->Path = Path;
		Send(Keep, Atom(TEXT("write")), {C[1]});
		return Send(Keep, Atom(TEXT("close")), {});
	}

	FVal N_pickFile(const FCall& C)
	{
		const FString Path = Now().Outside.Open ? Now().Outside.Open(TEXT("Open a file"), DatabaseKinds) : FString();
		if (Path.IsEmpty()) return FVal();
		const FVal Handle(new FHandle(Path));
		return Call(C[0], {Send(Handle, Atom(TEXT("getFile")), {})});
	}
}
