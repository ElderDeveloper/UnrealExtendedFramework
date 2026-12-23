"""Clean UE 5.6.1 Win64 release candidate. Only the comparison mode can confirm two-machine parity."""
import argparse
import hashlib
import json
from pathlib import Path
import platform
import re
import sqlite3
import sys

from Samples import SAMPLES, SQL, build_sample, cook, require, run

sys.path.insert(0, str(SQL / "Tools"))
from esql_source import encoded, inserts, snapshot

TESTS = SQL / "Tests"
# Editors on one PC also find each other over the network. Their resend warnings would fail the gate while another one is open.
FLAGS = ["-nop4", "-unattended", "-NoSplash", "-NoSound", "-NoSteam", "-NoAnalytics", "-NoCrashDialog", "-UDPMESSAGING_TRANSPORT_ENABLE=false"]
HEADLESS = [*FLAGS, "-nullrhi", "-ddc=InstalledNoZenLocalFallback"]


def load(path):
    return json.loads(path.read_bytes())


def validators(root):
    run([sys.executable, "-B", TESTS / "test_release.py"], root / "ReleaseTests.log")
    run([sys.executable, "-B", TESTS / "test_template_probe.py"], root / "TemplateTests.log")
    run([sys.executable, "-B", "-m", "unittest", "discover", "-s", SQL / "Tools", "-p", "test_*.py", "-v"],
        root / "Validators.log")
    run([sys.executable, "-B", SQL / "Tools/esql.py", "build", "--source", root / "Host/Database/Expedition",
         "--out", root / "Host/Content/Expedition/Catalog.db"],
        root / "Logical.json")
    require(load(root / "Logical.json")["ok"], "Expedition validation failed")


def editor(engine, root):
    host = root / "Host"
    project = host / "ESQLProbe.uproject"
    run(["pwsh", "-NoProfile", "-File", TESTS / "PrepareHost.ps1", "-Destination", host], root / "Prepare.log")
    validators(root)
    run([engine / "Build/BatchFiles/Build.bat", "ESQLProbeEditor", "Win64", "Development",
         f"-Project={project}", "-WaitMutex", "-NoHotReloadFromIDE", "-NoUnity", "-MaxParallelActions=4"],
        root / "Build.log")
    exe = engine / "Binaries/Win64/UnrealEditor-Cmd.exe"
    for case in ("Blank", "Expedition", "Verify"):
        name = "ESQLVerify" if case == "Verify" else "ESQLMakeSample"
        run([exe, project, f"-run={name}", f"-{case}", *HEADLESS, f"-UserDir={root}/Gen",
             f"-abslog={root}/{case}.log"], root / f"{case}.out")
        require(f"{name} PASS" in (root / f"{case}.log").read_text(errors="replace"), f"Missing {case} PASS")
    run([exe, project, *HEADLESS, f"-UserDir={root}/Automation", "-ExecCmds=Automation RunTests UnrealExtendedSQL;Quit",
         "-TestExit=Automation Test Queue Empty", f"-ReportExportPath={root}/All7Native"], root / "Native.log")
    native_results(root)


def declared_tests():
    """The names of all native tests in the sources. A test that no longer runs cannot go unnoticed then."""
    names = []
    for folder in (SQL / "Source", TESTS / "Host/Source"):
        for path in sorted(folder.rglob("*.cpp")):
            names += re.findall(r'IMPLEMENT_SIMPLE_AUTOMATION_TEST\(\s*\w+,\s*"(UnrealExtendedSQL\.[\w.]+)"', path.read_text(encoding="utf-8"))
    require(names and len(names) == len(set(names)), "Expected native tests with unique names")
    return set(names)


def native_results(root):
    report = load(root / "All7Native/index.json")
    names = {case["fullTestPath"] for case in report["tests"] if case["state"] == "Success"}
    for name in ["World.ContentPacks", "World.ReleaseUpgrade", "World.RepairReferences", "Support.Report",
                 "Editor.UnrealProperties", "Editor.ProjectExtensions", "Editor.CookPackages",
                 "Editor.BlueprintFeatures", "Assets.Resolve", "Session.Subscriptions", "Session.ChangeHistory",
                 "Runtime.ConfigAndBatch", "Runtime.EventReaders", "Runtime.LocalizedText", "Session.Bundles",
                 "World.DeclarativeCopy", "World.CheckArchive", "World.ArchiveCommandlet", "World.PlayerProfile",
                 "Editor.DesignTools", "Network.Attachments",
                 "Runtime.StructMapping", "Session.Caches", "Assets.Retention",
                 "Persistence.CheckpointsAndDecisions", "Editor.Studio", "Network.CatalogDiagnostics",
                 "Execution.HistoryGroup",
                 "Execution.IndexedJournal", "Execution.ReplicaFeed",
                 "Session.QueuePressure", "Session.ReadBudget", "Session.WatcherDispatch", "Network.Backpressure",
                 "Network.ReplicaPressure", "Network.AsyncReplica", "Network.AsyncUpdates", "Network.AsyncHost",
                 "Network.CompactRows", "Network.MalformedRows"]:
        require("UnrealExtendedSQL." + name in names, f"Missing or failing native fixture {name}")
    missing = declared_tests() - names
    require(not missing, f"Missing or failing native tests {sorted(missing)}")
    require(len(names) == len(report["tests"]) == report["succeeded"] and
            not any(report[key] for key in ("failed", "notRun", "inProcess", "succeededWithWarnings")),
            "Native failures, missing tests or warnings")
    return sorted(names)


def discover_assets(root):
    # The release fixture adds an SQL-only class to a disposable catalog before cook.
    host = root / "Host"
    require((host / ".esql-acceptance-host").is_file(), "Unmarked project")
    db = sqlite3.connect((host / "Content/Probe/Catalog.db").as_uri() + "?mode=rw", uri=True)
    try:
        db.executescript((TESTS / "ReleaseAssets.sql").read_text(encoding="utf-8"))
        assets = db.execute("SELECT path FROM release_asset ORDER BY id").fetchall()
        require(assets, "Empty asset fixture")
        state = snapshot(db)
    finally:
        db.close()
    game_config = (host / "Config/DefaultGame.ini").read_text(encoding="utf-8-sig")
    require("[/Script/UnrealEd.ProjectPackagingSettings]" in game_config, "Missing packaging settings")
    for (path,) in assets:
        match = re.fullmatch(r"/Game/([A-Za-z0-9_]+(?:/[A-Za-z0-9_]+)*)/([A-Za-z0-9_]+)\.\2_C", path)
        require(match, f"Invalid generated class {path}")
        folder, asset = match.groups()
        require((host / "Content" / folder / f"{asset}.uasset").is_file(), f"Missing {path}")
        require(f'DirectoriesToAlwaysCook=(Path="/Game/{folder}")' not in game_config, "Asset folder already cooked")

    # Exercise the editor delegate with the actual staged rows. Only the disposable host opts in.
    source = host / "Database/ReleaseAssets"
    ddl = next(sql for kind, name, _, sql in state["schema"] if kind == "table" and name == "release_asset")
    profile = dict(format=1, id="release_assets", databases=dict(catalog=dict(storage="image", tables=["release_asset"])))
    fields = {"columns": {"path": {"type": "class", "base": "/Script/Engine.SaveGame"}}}
    for folder in ("schema", "rows", "columns"):
        (source / folder).mkdir(parents=True, exist_ok=True)
    (source / "profile.json").write_bytes(encoded(profile))
    (source / "schema/release_asset.sql").write_text(ddl + ";\n", encoding="utf-8")
    (source / "rows/release_asset.rows.sql").write_text(inserts("release_asset", state["tables"]["release_asset"]), encoding="utf-8")
    (source / "columns/release_asset.json").write_bytes(encoded(fields))
    config = host / "Config/DefaultEditor.ini"
    text = config.read_text(encoding="utf-8-sig") if config.exists() else ""
    section = "[/Script/ExtendedSQLEditor.ESQLCookSettings]"
    line = "+SourceDirectories=Database/ReleaseAssets"
    if line not in text.splitlines():
        text = text.rstrip() + "\n\n" + section + "\n" + line + "\nbScanText=False\n"
        config.write_text(text, encoding="utf-8")
    # A registered source also turns on the usage check for every Blueprint of the host. This one belongs to the BlankSQL
    # sample, which has its own copy by now, and names a profile that the host does not have.
    (host / "Content/Starter/BP_Starter.uasset").unlink(missing_ok=True)
    return [row[0] for row in assets]


def play(root, binary):
    play = root / "ShippingPlay"
    play.mkdir()
    reports = {}
    for mode in ("Probe", "Buy", "Resume"):
        flags = ["-ESQLVerifyAssets", "-ESQLVerifyCampaign"] if mode == "Probe" else []
        run([binary, f"-ESQL{mode}", *flags, *FLAGS, "-nullrhi", f"-UserDir={play.as_posix()}"],
            play / f"{mode}.log", 240)
        result = load(play / ("Saved/ESQLProbe/Results.json" if mode == "Probe" else f"Saved/Expedition/{mode}.json"))
        require(result["passed"], f"Shipping {mode} failed")
        if mode == "Probe":
            require(result["shipping_build"] and not result["editor_build"] and result["checks"]["sql_only_class_resolved"],
                    "Missing SQL-only Shipping asset")
            require(result["checks"].get("campaign_balance"), "Missing Shipping player transfer")
        else:
            require(result["restored"] == (mode == "Resume"), "Wrong Expedition save")
        reports[mode] = True
    return reports


def publish(engine, root):
    logical = load(root / "Logical.json")
    tests = native_results(root)
    assets = discover_assets(root)
    reports = play(root, cook(engine, root, "ESQLProbe"))
    version = load(engine / "Build/Build.version")
    summary = {"format": 1, "engine": [version[key + "Version"] for key in ("Major", "Minor", "Patch")],
               "platform": "Win64", "machine": hashlib.sha256(platform.node().casefold().encode()).hexdigest(),
               "source": logical["manifest"]["revision"], "logical": logical["digest"],
               "assets": assets, "shipping": reports, "native": tests}
    (root / "Candidate.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    return summary


def compare(left, right):
    for candidate in (left, right):
        require(candidate["format"] == 1 and candidate["platform"] == "Win64" and candidate["engine"] == [5, 6, 1],
                "Unsupported candidate")
        for key in ("logical", "source", "machine"):
            require(re.fullmatch("[0-9a-f]{64}", candidate[key]), f"Invalid {key}")
        require(candidate["native"] and candidate["assets"] and
                candidate["shipping"] == {"Probe": True, "Buy": True, "Resume": True}, "Incomplete evidence")
    require(left["machine"] != right["machine"], "Two distinct physical runner hosts required")
    for field in ("source", "logical", "assets", "native", "shipping"):
        require(left[field] == right[field], f"Candidate mismatch in {field}")
    return left["logical"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    build = sub.add_parser("build")
    build.add_argument("engine", type=Path)
    build.add_argument("root", type=Path)
    build.add_argument("--samples", action="store_true")
    check = sub.add_parser("compare")
    check.add_argument("reports", nargs=2, type=Path)
    args = parser.parse_args()
    if args.action == "compare":
        print("Matching candidates", compare(*map(load, args.reports)))
        return
    engine = args.engine.resolve(strict=True)
    root = args.root.resolve()
    root.mkdir(parents=True)
    editor(engine, root)
    if args.samples:
        for name in SAMPLES:
            build_sample(engine, root, name)
    print("Single host candidate", publish(engine, root)["logical"])


if __name__ == "__main__":
    main()
