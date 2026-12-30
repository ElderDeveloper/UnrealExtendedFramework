"""Build and exercise the desktop journal against the real editor reader, or recover a bounded offline preview."""
import argparse
import os
from pathlib import Path
import re
import stat
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
RUNTIME = ROOT / "Source/ExtendedAnalytics"
MODEL = ROOT / "Source/ExtendedAnalyticsEditor/Private/Model"
CHECKPOINT = re.compile(rb'\{"schemaVersion":1,"sessionId":"([-a-f0-9]{36})","segment":([1-9][0-9]{0,5}),"offset":([1-9][0-9]{0,7})\}\n')


def require(ok):
    if not ok:
        raise ValueError("Interrupted capture is not eligible for a verified preview")


def regular(path):
    status = path.lstat()
    require(stat.S_ISREG(status.st_mode) and status.st_nlink == 1)
    return status.st_size


def missing(path):
    try:
        path.lstat()
    except FileNotFoundError:
        return True
    return False


def recover(binary, folder, output, names):
    """Read only a committed prefix. No seal or automatic import is ever created."""
    folder = folder.absolute()
    sessions, project, root = folder.parents[:3]
    require(sessions.name == "Sessions" and root.name == "UnrealExtendedAnalytics")
    require(".." not in folder.parts and folder.resolve(strict=True) == folder)
    require(output.suffix == ".jsonl" and missing(output))
    require(root not in output.resolve().parents)
    checkpoint = folder / "checkpoint.json"
    require(regular(checkpoint) <= 256)
    match = CHECKPOINT.fullmatch(checkpoint.read_bytes())
    require(match)
    session = match[1].decode("ascii")
    segment, offset = int(match[2]), int(match[3])
    require(segment <= 8192 and offset <= 16 << 20)
    erased = project / "Erased" / (folder.name + ".erased")
    gone = root / ".studio" / "deleted" / f"p{project.name.encode('ascii').hex()}_{session}.gone"

    def check_permission():
        for path in (erased, gone, folder / "manifest.json"):
            require(path.parent.resolve() == path.parent and missing(path))

    check_permission()
    preview = bytearray()
    for n in range(1, segment + 1):
        path = folder / f"{n:06}.jsonl"
        partial = path.with_suffix(".jsonl.part")
        if n == segment and missing(path):
            path = partial
        else:
            require(missing(partial))
        size = regular(path)
        length = offset if n == segment else size
        require(0 < length <= size <= 16 << 20 and len(preview) + length <= 32 << 20)
        with path.open("rb") as file:
            chunk = file.read(length)
        require(len(chunk) == length and chunk.endswith(b"\n"))
        preview.extend(chunk)

    result = subprocess.run([binary, "--validate", project.name, session, folder.name, *names], input=preview)
    require(result.returncode == 0)
    check_permission()
    with os.fdopen(os.open(output, os.O_CREAT | os.O_WRONLY | os.O_EXCL, 0o600), "wb") as file:
        file.write(preview)
        file.flush()
        os.fsync(file.fileno())
    return preview.count(b"\n")


def exercise(binary, tmp):
    subprocess.run([binary, tmp / "tests"], check=True, timeout=90)
    subprocess.run([binary, "--interrupt", tmp / "restart"], check=True, timeout=30)
    for case, count in [("tests/interrupted", 2), ("restart", 1)]:
        folder = next((tmp / case / "UnrealExtendedAnalytics" / "test" / "Sessions").iterdir())
        partial = folder / "000001.jsonl.part"
        with partial.open("ab") as file:
            file.write(b'{"half":"\xe2\x82')
        output = folder.parents[3] / "preview.jsonl"
        require(recover(binary, folder, output, []) == count)
        require(output.read_bytes().endswith(b"}\n") and not (folder / "manifest.json").exists())
        blocked = output.with_name("forbidden.jsonl")
        marker = folder.parents[1] / "Erased" / (folder.name + ".erased")
        marker.touch()
        try:
            recover(binary, folder, blocked, [])
        except ValueError:
            pass
        else:
            raise AssertionError("Revoked capture recovered")
        require(not blocked.exists())
    print("Interrupted checkpoint recovery, truncated UTF-8 tail and tombstone checks passed", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--recover", type=Path, help="Offline, interrupted capture directory")
    parser.add_argument("--output", type=Path, help="New, independent .jsonl preview outside the store")
    parser.add_argument("--event", action="append", default=[], help="Explicitly approved custom event for recovery")
    args = parser.parse_args()
    if bool(args.recover) != bool(args.output):
        parser.error("Specify --recover and --output together")
    with tempfile.TemporaryDirectory(prefix="analytics-recorder-") as tmp:
        binary = Path(tmp) / "recorder"
        flags = ["-std=c++20", "-Wall", "-Wextra", "-Werror", "-Wshadow", "-pedantic", "-pthread",
                 "-fno-exceptions", "-fno-rtti", "-DEA_RECORDER_STANDALONE=1",
                 "-I", RUNTIME / "Private", "-I", RUNTIME / "Public", "-I", MODEL]
        if args.sanitize:
            flags += ["-O1", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                      "-fno-omit-frame-pointer", "-no-pie"]
        subprocess.run([os.environ.get("CXX", "c++"), *flags, ROOT / "Tests/RecorderTests.cpp",
                        RUNTIME / "Private/Recording/EAJournal.cpp", MODEL / "EASessionReader.cpp",
                        "-o", binary], check=True)
        if args.recover:
            try:
                count = recover(binary, args.recover, args.output, args.event)
            except (OSError, ValueError):
                raise SystemExit("Recovery refused. Check the checkpoint, permissions, policy and output path.") from None
            print(f"Recovered {count} committed rows to an independent preview")
        else:
            exercise(binary, Path(tmp))


if __name__ == "__main__":
    main()
