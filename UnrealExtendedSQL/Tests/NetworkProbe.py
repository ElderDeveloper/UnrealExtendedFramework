"""Run the Win64 ESQLProbe editor with two loopback guests on each replication system."""
import argparse
from contextlib import closing
import json
import math
from pathlib import Path
import socket
import sqlite3
import subprocess
import time


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as endpoint:
        endpoint.bind(("127.0.0.1", 0))
        return endpoint.getsockname()[1]


def launch(args, directory, case, server):
    (directory / "Saved/ESQLNet").mkdir(parents=True)
    address = f"127.0.0.1:{case['port']}"
    flags = [address, "-game"]
    if server:
        flags = (["/Engine/Maps/Entry?listen", "-game"] if case["mode"] == "listen"
                 else ["/Engine/Maps/Entry", "-server"])
        flags.extend([f"-port={case['port']}", "-MULTIHOME=127.0.0.1"])
    command = [str(args.editor), str(args.project), *flags, "-ESQLNetProbe",
               f"-UseIrisReplication={int(case['iris'])}", "-unattended", "-NoSplash", "-NoP4",
               "-NullRHI", "-NoSound", "-NoSteam", "-NoAnalytics", "-NoCrashDialog", "-ddc=InstalledNoZenLocalFallback",
               f"-UserDir={directory.as_posix()}", f"-abslog={directory.as_posix()}/Engine.log"]
    command.extend(case.get("extra_flags", []))
    with (directory / "Startup.log").open("wb") as output:
        return subprocess.Popen(command, cwd=args.editor.parent, creationflags=subprocess.CREATE_NO_WINDOW,
                                stdin=subprocess.DEVNULL, stdout=output, stderr=subprocess.STDOUT)


def validate(case):
    server = case["server"]
    clients = case["clients"]
    if "-ESQLCatalogMismatch" in case.get("extra_flags", []):
        require(len(clients) == 2 and server["channels"] == 2, "Expected two rejected connections")
        require(all(report["catalog_rejected"] and report["bytes"] == 0 and report["iris"] == case["iris"]
                    for report in [server, *clients]), "Missing diagnostics or unexpected replica payload")
        return
    require(len(clients) == 2 and {client["player"] for client in clients} == {"ada", "bo"},
            "Expected two distinct clients, ada and bo")
    for report in [server, *clients]:
        role = case["mode"] if report is server else "client"
        require(report["role"] == role and report["iris"] is case["iris"],
                f"Wrong role or replication system for {role}")
        require(report["passed"] is True and not report["error"], f"{role} failed. {report['error']}")
        for field in ("bytes", "peak_bytes", "peak_messages"):
            if field not in report and role == "client" and field != "bytes":
                continue
            value = report[field]
            require(type(value) in (int, float) and math.isfinite(value) and value == int(value) and value >= 0,
                    f"Invalid {role} {field} = {value!r}")
        require(report["bytes"] > 0 and report.get("peak_bytes", 0) <= 65536 and report.get("peak_messages", 0) <= 32,
                f"Empty transfer or channel budget exceeded by {role}")
    require(server["peak_bytes"] > 0 and server["peak_messages"] > 0, "Server did not measure its channel window")
    require(server["hidden_bytes"] == 0, "A hidden-only change sent a payload")
    require(server["bytes"] == sum(client["bytes"] for client in clients), "Sent and received bytes differ")
    require(math.isfinite(server["lag_ms"]) and server["lag_ms"] > 0, "Missing measured convergence lag")
    require(server["join_write"] and server["channels"] == 4 and server["loss_percent"] == case.get("loss", 5) and
            server["delay_ms"] == case.get("delay", 60), "Join, travel or emulation missing")
    require(all(client["batches"] >= 5 and client["batches"] == client["sql_revisions"] + 1 and
                client["channels"] == 2 and client["overlapping_reads"] == 2 and client["stage"] == 4 and
                client["buy_replies"] == (2 if client["player"] == "ada" else 0)
                for client in clients), "Incomplete purchase replay or guest catch-up")
    for client in clients:
        owner = client["player"] == "ada"
        require(client["checkpoint_verified"] is True, f"Guest checkpoint failed for {client['player']}")
        require(client["attachment_bytes"] == (2 * 8192 + 37 if owner else 0)
                and client["attachment_cached"] is owner and client["attachment_denied"] is (not owner),
                f"Missing attachment round trip or denial for {client['player']}")


def run_case(args, directory, case):
    processes = {}
    reports = {}
    began = time.monotonic()
    try:
        server = directory / "server"
        processes[server] = launch(args, server, case, True)
        deadline = began + args.timeout
        while True:
            for folder, process in processes.items():
                result = folder / "Saved/ESQLNet/Result.json"
                if folder not in reports and result.is_file():
                    try:
                        data = json.loads(result.read_bytes())
                    except (OSError, UnicodeError, json.JSONDecodeError):
                        # The other process may still be writing or holding the file open.
                        pass
                    else:
                        reports[folder] = data
                        require(data.get("passed") is True, f"{folder.name} failed. {data.get('error', data)}")
                code = process.poll()
                require(code is None or (code == 0 and folder in reports),
                        f"{folder.name} exited with {code} before success. See {folder / 'Engine.log'}")

            if len(reports) == 3:
                break
            if len(processes) == 1 and (server / "Saved/ESQLNet/Ready.txt").is_file():
                require(server not in reports, "Server finished before accepting clients")
                for name in ("client_1", "client_2"):
                    folder = directory / name
                    processes[folder] = launch(args, folder, case, False)
                deadline = time.monotonic() + args.timeout
            if time.monotonic() >= deadline:
                missing = [folder.name for folder in processes if folder not in reports]
                waiting = "server readiness" if len(processes) == 1 else "reports from " + ", ".join(missing)
                raise TimeoutError(f"Timed out waiting for {waiting}. Inspect each Engine.log under {directory}")
            time.sleep(0.2)
    finally:
        # Clients stay connected after reporting. Terminate only the Popen handles created above.
        for process in processes.values():
            if process.poll() is None:
                process.terminate()
        for process in processes.values():
            process.wait(timeout=30)
        case["seconds"] = round(time.monotonic() - began, 3)
        case["server"] = reports.get(server)
        case["clients"] = sorted((data for path, data in reports.items() if path != server),
                                 key=lambda data: data.get("player", ""))
    validate(case)
    if "-ESQLCatalogMismatch" not in case.get("extra_flags", []):
        for folder, report in reports.items():
            if folder == server:
                continue
            files = list((folder / "Saved/Guest").glob("guest_*.db"))
            require(len(files) == 1, f"Expected a verified local profile in {folder}")
            expected = ("ada", "orion", 65) if report["player"] == "ada" else ("bo", "zenith", 150)
            with closing(sqlite3.connect(files[0].resolve().as_uri() + "?mode=ro", uri=True)) as db:
                require(db.execute("SELECT * FROM pilot").fetchall() == [expected],
                        f"Checkpoint contains stale, unselected or foreign data for {report['player']}")
    case["passed"] = True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("editor", type=Path, help="UnrealEditor-Cmd.exe")
    parser.add_argument("project", type=Path, help="Prepared ESQLProbe.uproject")
    parser.add_argument("root", type=Path, help="New results directory")
    parser.add_argument("--mode", choices=("listen", "dedicated"))
    parser.add_argument("--catalog-mismatch", action="store_true", help="Verify named table differences on rejected joins")
    parser.add_argument("--iris", type=int, choices=(0, 1))
    parser.add_argument("--loss", type=int, default=5, help="Percent of the server's packets that are lost")
    parser.add_argument("--delay", type=int, default=60, help="Milliseconds added to the server's packets")
    parser.add_argument("--timeout", type=int, default=600, help="Seconds for server startup and again for convergence")
    args = parser.parse_args()
    if args.timeout <= 0:
        parser.error("Use a positive timeout")
    args.editor = args.editor.resolve(strict=True)
    args.project = args.project.resolve(strict=True)
    args.root = args.root.resolve()
    args.root.mkdir(parents=True, exist_ok=False)
    modes = [args.mode] if args.mode else ["listen", "dedicated"]
    transports = [args.iris] if args.iris is not None else [0, 1]
    results = dict(passed=False, cases=[])
    for mode in modes:
        for iris in transports:
            label = f"{mode}_{'iris' if iris else 'standard'}"
            case = dict(mode=mode, iris=bool(iris), port=free_port(), passed=False, loss=args.loss, delay=args.delay,
                        extra_flags=[f"-ESQLLoss={args.loss}", f"-ESQLDelay={args.delay}"])
            if args.catalog_mismatch:
                case["extra_flags"].append("-ESQLCatalogMismatch")
            results["cases"].append(case)
            print(f"Starting {label} on 127.0.0.1:{case['port']}", flush=True)
            try:
                run_case(args, args.root / label, case)
                stats = case["server"]
                print(f"{label} passed, {stats['bytes']} bytes and {stats['lag_ms']} ms lag", flush=True)
            except BaseException as exc:
                case["error"] = str(exc) or type(exc).__name__
                raise
            finally:
                results["passed"] = len(results["cases"]) == len(modes) * len(transports) and case["passed"]
                (args.root / "Results.json").write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
