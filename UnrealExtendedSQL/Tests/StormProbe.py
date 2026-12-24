"""Two honest guests trade and transfer over the real transport while a third one floods the host and the world never rests."""
import argparse
import json
from pathlib import Path
import subprocess
import time

from NetworkProbe import free_port, require


def launch(args, folder, case, role=None):
    (folder / "Saved").mkdir(parents=True)
    if role:
        flags = [f"127.0.0.1:{case['port']}?StormRole={role}", "-game", f"-StormRole={role}"]
    else:
        flags = (["/Engine/Maps/Entry?listen", "-game"] if case["mode"] == "listen" else ["/Engine/Maps/Entry", "-server"])
        flags += [f"-port={case['port']}", "-MULTIHOME=127.0.0.1", f"-StormLoss={args.loss}", f"-StormDelay={args.delay}"]
    command = [str(args.editor), str(args.project), *flags, "-ESQLStorm", f"-StormSeconds={args.seconds}",
               f"-UseIrisReplication={int(case['iris'])}", "-unattended", "-NoSplash", "-NoP4", "-NullRHI", "-NoSound",
               "-NoSteam", "-NoAnalytics", "-NoCrashDialog", "-ddc=InstalledNoZenLocalFallback", "-ExecCmds=t.MaxFPS 30",
               f"-UserDir={folder.as_posix()}", f"-abslog={folder.as_posix()}/Engine.log"]
    with (folder / "Startup.log").open("wb") as output:
        return subprocess.Popen(command, cwd=args.editor.parent, creationflags=subprocess.CREATE_NO_WINDOW,
                                stdin=subprocess.DEVNULL, stdout=output, stderr=subprocess.STDOUT)


def read(path):
    # The other process may be replacing the file at this moment.
    try:
        return json.loads(path.read_bytes())
    except (OSError, UnicodeError, json.JSONDecodeError):
        return None


def run_case(args, folder, case):
    names = ("ada", "bo", "mallory")
    children, results = {}, {}
    host = folder / "host"
    try:
        children["host"] = launch(args, host, case)
        deadline = time.monotonic() + args.timeout
        while len(results) < len(names) or not case.get("settled"):
            for name, child in children.items():
                code = child.poll()
                require(code is None, f"{name} exited with {code}. See {folder / name / 'Engine.log'}")
            failure = read(host / "Saved/ESQLStorm/Result.json")
            require(not failure, f"host failed. {failure}")
            if len(children) == 1 and (host / "Saved/ESQLStorm/Ready.txt").is_file():
                for name in names:
                    children[name] = launch(args, folder / name, case, name)
            for name in names:
                if name not in results and (found := read(folder / name / "Saved/ESQLStorm/Result.json")):
                    results[name] = found
                    require(found["passed"], f"{name} failed. {found}")
            state = read(host / "Saved/ESQLStorm/State.json")
            if state:
                case["host"] = state
                case["settled"] = len(results) == len(names) and all(
                    state[f"{name}_spent"] == results[name]["completed"] for name in names[:2])
            require(time.monotonic() < deadline, f"Timed out. {results} {case.get('host')} {folder}")
            time.sleep(0.2)
    finally:
        # Only the processes started above.
        for child in children.values():
            if child.poll() is None:
                child.terminate()
        for child in children.values():
            child.wait(timeout=30)
        case["guests"] = results
    state = case["host"]
    require(state["iris"] == case["iris"], "Wrong replication system")
    require(state["host_refused"] == 0 and state["host_writes"] > 30 * args.seconds / 4, f"The host's own writes were refused. {state}")
    require(state["mallory_spent"] >= 0 and not state["mallory_connected"], "The hostile guest kept its channel")
    require(state["ada_connected"] and state["bo_connected"], "An honest guest was dropped")
    for name in names[:2]:
        found = results[name]
        require(found["completed"] == found["orders"] and found["orders"] >= 3 * args.seconds, f"{name} finished too little. {found}")
        require(found["uploads"] and found["downloads"] and found["checkpoints"], f"{name} moved no files. {found}")
    require(results["mallory"]["junk_calls"] > 1000, "The flood never started")
    case["passed"] = True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("editor", type=Path)
    parser.add_argument("project", type=Path)
    parser.add_argument("root", type=Path, help="New results directory")
    parser.add_argument("--mode", choices=("listen", "dedicated"))
    parser.add_argument("--iris", type=int, choices=(0, 1))
    parser.add_argument("--loss", type=int, default=5, help="Percent of the host's packets that are lost")
    parser.add_argument("--delay", type=int, default=60, help="Milliseconds added to the host's packets")
    parser.add_argument("--seconds", type=int, default=15)
    parser.add_argument("--timeout", type=int, default=420)
    args = parser.parse_args()
    args.editor = args.editor.resolve(strict=True)
    args.project = args.project.resolve(strict=True)
    args.root = args.root.resolve()
    args.root.mkdir(parents=True, exist_ok=False)
    report = dict(passed=False, loss=args.loss, delay=args.delay, cases=[])
    try:
        for mode in [args.mode] if args.mode else ["listen", "dedicated"]:
            for iris in [args.iris] if args.iris is not None else [0, 1]:
                case = dict(mode=mode, iris=bool(iris), port=free_port(), passed=False)
                report["cases"].append(case)
                try:
                    run_case(args, args.root / f"{mode}_{'iris' if iris else 'standard'}", case)
                except BaseException as error:
                    case["error"] = str(error) or type(error).__name__
                    raise
                finally:
                    print(json.dumps(case), flush=True)
        report["passed"] = True
    finally:
        (args.root / "Results.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
