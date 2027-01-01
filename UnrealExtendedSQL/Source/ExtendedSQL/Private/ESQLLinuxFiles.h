// Copyright Kemal Erdem YILMAZ. All Rights Reserved.

#pragma once

#if ESQL_WITH_LINUX_VFS

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/syscall.h>
#include <unistd.h>

// Shared by the SQLite VFS and native slots. All participants must use this
// protocol on a private local volume. Linux flock is advisory, independent of
// SQLite's standard Unix record locks and scoped to an open file description.
namespace ESQL::LinuxFiles
{
	static_assert(sizeof(off_t) == 8 && sizeof(ssize_t) == 8);

	enum class EOpen { Read, Write, Create, OpenOrCreate };
	enum class EPublish { Failed, Published, Unknown };

	class FDescriptor
	{
	public:
		explicit FDescriptor(int InFd = -1) : Fd(InFd) {}
		FDescriptor(const FDescriptor&) = delete;
		FDescriptor& operator=(const FDescriptor&) = delete;
		~FDescriptor() { Reset(); }

		int Get() const { return Fd; }
		int Release()
		{
			const int Result = Fd;
			Fd = -1;
			return Result;
		}
		void Reset(int InFd = -1)
		{
			const int Saved = errno;
			if (Fd >= 0) ::close(Fd); // Never retry close on Linux, even on EINTR.
			Fd = InFd;
			errno = Saved;
		}

	private:
		int Fd;
	};

	namespace Detail
	{
		template <typename F>
		inline auto Retry(F Call)
		{
			auto Result = Call();
			while (Result == -1 && errno == EINTR) Result = Call();
			return Result;
		}

		inline bool Fail(int Error)
		{
			errno = Error;
			return false;
		}

		inline bool ValidRange(size_t Bytes, off_t Offset)
		{
			if (Offset < 0) return Fail(EINVAL);
			return Bytes <= static_cast<size_t>(INT64_MAX - Offset) || Fail(EOVERFLOW);
		}
	}

	inline bool Sync(int Fd)
	{
		return Detail::Retry([&] { return ::fsync(Fd); }) == 0;
	}

	inline bool WriteAt(int Fd, const void* Data, size_t Bytes, off_t Offset)
	{
		if (!Detail::ValidRange(Bytes, Offset)) return false;
		const auto* Cursor = static_cast<const unsigned char*>(Data);
		while (Bytes)
		{
			const ssize_t Count = Detail::Retry([&] { return ::pwrite(Fd, Cursor, Bytes, Offset); });
			if (Count < 0) return false;
			if (!Count) return Detail::Fail(EIO);
			Cursor += Count;
			Offset += Count;
			Bytes -= static_cast<size_t>(Count);
		}
		return true;
	}

	// The VFS supplies SQLite's mandatory zero fill on short reads. Slot readers
	// need the distinction between ordinary EOF and a failed read.
	inline ssize_t ReadAt(int Fd, void* Data, size_t Bytes, off_t Offset)
	{
		if (!Detail::ValidRange(Bytes, Offset)) return -1;
		auto* Cursor = static_cast<unsigned char*>(Data);
		ssize_t Total = 0;
		while (Bytes)
		{
			const ssize_t Count = Detail::Retry([&] { return ::pread(Fd, Cursor + Total, Bytes, Offset); });
			if (Count < 0) return -1;
			if (!Count) break;
			Total += Count;
			Offset += Count;
			Bytes -= static_cast<size_t>(Count);
		}
		return Total;
	}

	inline bool ValidPath(const char* Path)
	{
		if (!Path || Path[0] != '/') return Detail::Fail(EINVAL);
		if (::strnlen(Path, PATH_MAX) == PATH_MAX) return Detail::Fail(ENAMETOOLONG);
		std::string_view Rest(Path + 1);
		for (;;)
		{
			const size_t Slash = Rest.find('/');
			const auto Part = Rest.substr(0, Slash);
			if (Part.empty() || Part == "." || Part == "..") return Detail::Fail(EINVAL);
			if (Part.size() > NAME_MAX) return Detail::Fail(ENAMETOOLONG);
			if (Slash == Rest.npos) return true;
			Rest.remove_prefix(Slash + 1);
		}
	}

	namespace Detail
	{
		// Reject network, volatile, userspace and unknown filesystems. The host
		// must still provide durable local backing, including for container mounts.
		inline bool Local(int Fd)
		{
			struct statfs Info{};
			if (Retry([&] { return ::fstatfs(Fd, &Info); }) < 0) return false;
			switch (static_cast<uint32_t>(Info.f_type))
			{
			case 0xef53:     // ext2/3/4
			case 0x58465342: // XFS
			case 0x9123683e: // Btrfs
			case 0xf2f52010: // F2FS
			case 0x794c7630: // OverlayFS
				return true;
			default:
				return Fail(ENOTSUP);
			}
		}

		// A fresh parent descriptor covers the short time before a file even
		// has an inode and closes the open-vs-unlink race between participants.
		// Never block for a file lock while holding this directory lock.
		inline bool LockParent(int Fd)
		{
			return Retry([&] { return ::flock(Fd, LOCK_EX); }) == 0;
		}

		inline int Walk(std::string_view Parts, bool bCreate)
		{
			constexpr int Flags = O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW;
			FDescriptor Current(Retry([&] { return ::open("/", Flags); }));
			if (Current.Get() < 0) return -1;
			while (!Parts.empty())
			{
				Parts.remove_prefix(1); // Leading slash on each validated component.
				const auto Part = Parts.substr(0, Parts.find('/'));
				char Name[NAME_MAX + 1];
				::memcpy(Name, Part.data(), Part.size());
				Name[Part.size()] = 0;
				Parts.remove_prefix(Part.size());
				const auto Next = [&] { return ::openat(Current.Get(), Name, Flags); };
				FDescriptor Child(Retry(Next));
				if (Child.Get() < 0)
				{
					if (!bCreate || errno != ENOENT || !Local(Current.Get()) || !LockParent(Current.Get())) return -1;
					if (Retry([&] { return ::mkdirat(Current.Get(), Name, 0700); }) < 0 && errno != EEXIST) return -1;
					Child.Reset(Retry(Next));
					if (Child.Get() < 0 || !Sync(Child.Get()) || !Sync(Current.Get())) return -1;
				}
				Current.Reset(Child.Release());
			}
			return Local(Current.Get()) ? Current.Release() : -1;
		}

		inline int Parent(const char* Path, const char*& Leaf)
		{
			if (!ValidPath(Path)) return -1;
			Leaf = ::strrchr(Path, '/') + 1;
			return Walk({Path, static_cast<size_t>(Leaf - Path - 1)}, false);
		}

		inline bool InfoOf(int Fd, struct stat& Out)
		{
			return Retry([&] { return ::fstat(Fd, &Out); }) == 0;
		}

		inline bool Same(const struct stat& A, const struct stat& B)
		{
			return A.st_dev == B.st_dev && A.st_ino == B.st_ino;
		}

		inline bool StatAt(int Dir, const char* Leaf, struct stat& Out)
		{
			if (Retry([&] { return ::fstatat(Dir, Leaf, &Out, AT_SYMLINK_NOFOLLOW); }) < 0) return false;
			if (S_ISLNK(Out.st_mode)) return Fail(ELOOP);
			if (!S_ISREG(Out.st_mode)) return Fail(EINVAL);
			if (Out.st_nlink != 1) return Fail(EMLINK);
			// A file mounted separately from its parent could put the database
			// on different storage from the journal and bypass Local().
			struct stat ParentInfo{};
			if (!InfoOf(Dir, ParentInfo)) return false;
			return Out.st_dev == ParentInfo.st_dev || Fail(EXDEV);
		}

		inline bool Matches(int Dir, const char* Leaf, int Fd)
		{
			struct stat File{}, Entry{};
			if (!InfoOf(Fd, File) || !StatAt(Dir, Leaf, Entry)) return false;
			return Same(File, Entry) || Fail(ESTALE);
		}

		enum class ESidecars { NoneAllowed, Stable, Recover };

		inline bool CheckSidecars(int Dir, const char* Leaf, ESidecars Policy, int MainFd = -1)
		{
			const std::string_view Main(Leaf);
			if (Main.size() + sizeof("-journal") - 1 > NAME_MAX) return Fail(ENAMETOOLONG);
			char Name[NAME_MAX + 1];
			::memcpy(Name, Leaf, Main.size());
			bool bWal = false, bJournal = false;
			for (const std::string_view Suffix : {"-wal", "-journal", "-shm"})
			{
				if (Main.ends_with(Suffix)) return Fail(EINVAL);
				::memcpy(Name + Main.size(), Suffix.data(), Suffix.size() + 1);
				struct stat Side{};
				if (!StatAt(Dir, Name, Side))
				{
					if (errno != ENOENT) return false;
					continue;
				}
				if (Policy == ESidecars::NoneAllowed ||
					(Policy == ESidecars::Stable && Suffix != "-shm" && Side.st_size)) return Fail(EBUSY);
				if (Suffix == "-wal") bWal = Side.st_size > 0;
				if (Suffix == "-journal") bJournal = Side.st_size > 0;
			}
			if (bWal)
			{
				// SQLite can replay a structurally valid WAL onto an unrelated
				// DELETE-mode backup. Refuse contradictory evidence before the
				// pager can change either file. WALs are never interchangeable.
				if (bJournal) return Fail(EBUSY);
				unsigned char Header[20]{};
				const auto Count = ReadAt(MainFd, Header, sizeof(Header), 0);
				if (Count < 0) return false;
				if (Count != sizeof(Header) || ::memcmp(Header, "SQLite format 3", 16) ||
					Header[18] != 2 || Header[19] != 2) return Fail(EBUSY);
			}
			return true;
		}

		// Caller holds the parent lock. A fresh descriptor per opener gives
		// same-process readers and writers exactly the cross-process semantics.
		inline int OpenAt(int Dir, const char* Leaf, EOpen Mode, bool bDatabase)
		{
			struct stat Entry{};
			const bool bExists = StatAt(Dir, Leaf, Entry);
			if (!bExists && (errno != ENOENT || Mode == EOpen::Read || Mode == EOpen::Write)) return -1;
			if (bExists && Mode == EOpen::Create)
			{
				errno = EEXIST;
				return -1;
			}
			const bool bRead = Mode == EOpen::Read;
			if (bDatabase && !bExists && !CheckSidecars(Dir, Leaf, ESidecars::NoneAllowed)) return -1;
			const int Flags = O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | (bRead ? O_RDONLY : O_RDWR)
				| (bExists ? 0 : O_CREAT | O_EXCL);
			FDescriptor File(Retry([&] { return ::openat(Dir, Leaf, Flags, 0600); }));
			if (File.Get() < 0) return -1;
			const int Lock = (bRead ? LOCK_SH : LOCK_EX) | LOCK_NB;
			if (Retry([&] { return ::flock(File.Get(), Lock); }) < 0 || !Matches(Dir, Leaf, File.Get()) ||
				(!bExists && !Sync(Dir)))
			{
				// A failure after O_EXCL should not strand an empty database.
				// Preserve any existing, renamed or externally claimed file.
				const int Saved = errno;
				if (!bExists && Saved != EWOULDBLOCK && Matches(Dir, Leaf, File.Get()) &&
					Retry([&] { return ::unlinkat(Dir, Leaf, 0); }) == 0) Sync(Dir);
				errno = Saved;
				return -1;
			}
			if (bDatabase && bExists &&
				!CheckSidecars(Dir, Leaf, bRead ? ESidecars::Stable : ESidecars::Recover, File.Get())) return -1;
			return File.Release();
		}
	}

	inline int Directory(const char* Path, bool bCreate)
	{
		return ValidPath(Path) ? Detail::Walk(Path, bCreate) : -1;
	}

	inline int Open(const char* Path, EOpen Mode, bool bDatabase = false)
	{
		const char* Leaf;
		FDescriptor Dir(Detail::Parent(Path, Leaf));
		if (Dir.Get() < 0 || !Detail::LockParent(Dir.Get())) return -1;
		return Detail::OpenAt(Dir.Get(), Leaf, Mode, bDatabase);
	}

	inline bool Stat(const char* Path, struct stat& Out)
	{
		const char* Leaf;
		FDescriptor Dir(Detail::Parent(Path, Leaf));
		return Dir.Get() >= 0 && Detail::StatAt(Dir.Get(), Leaf, Out);
	}

	inline bool NeedsRecovery(const char* Path)
	{
		const char* Leaf;
		FDescriptor Dir(Detail::Parent(Path, Leaf));
		return Dir.Get() < 0 || !Detail::LockParent(Dir.Get()) ||
			!Detail::CheckSidecars(Dir.Get(), Leaf, Detail::ESidecars::Stable);
	}

	inline bool Remove(const char* Path, int OwnerFd = -1)
	{
		const char* Leaf;
		FDescriptor Dir(Detail::Parent(Path, Leaf));
		if (Dir.Get() < 0) return errno == ENOENT;
		if (!Detail::LockParent(Dir.Get())) return false;
		FDescriptor Owner;
		if (OwnerFd < 0)
		{
			Owner.Reset(Detail::OpenAt(Dir.Get(), Leaf, EOpen::Write, false));
			if (Owner.Get() < 0) return errno == ENOENT;
		}
		else
		{
			const int Flags = Detail::Retry([&] { return ::fcntl(OwnerFd, F_GETFL); });
			if (Flags < 0) return false;
			if ((Flags & O_ACCMODE) != O_RDWR) return Detail::Fail(EPERM);
			if (!Detail::Matches(Dir.Get(), Leaf, OwnerFd)) return errno == ENOENT;
		}
		return Detail::Retry([&] { return ::unlinkat(Dir.Get(), Leaf, 0); }) == 0 && Sync(Dir.Get());
	}

	inline EPublish Publish(const char* From, const char* To, bool bDatabase = false)
	{
		const char* Source;
		const char* Target;
		FDescriptor Src(Detail::Parent(From, Source));
		if (Src.Get() < 0) return EPublish::Failed;
		FDescriptor Dst(Detail::Parent(To, Target));
		struct stat A{}, B{};
		if (Dst.Get() < 0 || !Detail::InfoOf(Src.Get(), A) || !Detail::InfoOf(Dst.Get(), B)) return EPublish::Failed;
		if (A.st_dev != B.st_dev)
		{
			errno = EXDEV;
			return EPublish::Failed;
		}
		// Stable lock order across directories. Never flock the same directory
		// twice, even if the two paths reach it through different mount aliases.
		const bool bSame = Detail::Same(A, B);
		const bool bSrcFirst = A.st_ino <= B.st_ino;
		if (!Detail::LockParent(bSrcFirst ? Src.Get() : Dst.Get()) ||
			(!bSame && !Detail::LockParent(bSrcFirst ? Dst.Get() : Src.Get()))) return EPublish::Failed;

		FDescriptor File(Detail::OpenAt(Src.Get(), Source, EOpen::Write, false));
		if (File.Get() < 0) return EPublish::Failed;
		if (bDatabase && (!Detail::CheckSidecars(Src.Get(), Source, Detail::ESidecars::NoneAllowed) ||
			!Detail::CheckSidecars(Dst.Get(), Target, Detail::ESidecars::NoneAllowed))) return EPublish::Failed;
		if (!Sync(File.Get())) return EPublish::Failed;
		// Direct syscall works on UE sysroots predating glibc's renameat2 wrapper.
		// Unsupported filesystems/kernels must fail without a replacing fallback.
		constexpr unsigned int NoReplace = 1;
		if (Detail::Retry([&] { return ::syscall(SYS_renameat2, Src.Get(), Source, Dst.Get(), Target, NoReplace); }) < 0)
			return errno == EIO ? EPublish::Unknown : EPublish::Failed;
		if (!Sync(Dst.Get()) || (!bSame && !Sync(Src.Get()))) return EPublish::Unknown;
		return EPublish::Published;
	}
}

#endif // ESQL_WITH_LINUX_VFS
