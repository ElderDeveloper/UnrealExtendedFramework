"""Create and package the two independent SQL consumers on Win64, outside the source tree."""
import argparse
import json
from pathlib import Path
import shutil
import sqlite3
import subprocess

SQL = Path(__file__).resolve().parents[1]
SAMPLES = ("SQLConsumer", "BlankSQL")
# In a clean Git checkout the plugin's files are compiled together, where a name in one file can clash with another file.
# Without this switch UnrealBuildTool compiles files outside of source control on their own and hides that.
UNITY = "-DisableAdaptiveUnity"


def require(value, reason):
    if not value:
        raise RuntimeError(reason)


def run(command, log, timeout=2400):
    print("Running", command[0], "->", log, flush=True)
    with log.open("wb") as output:
        child = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=output, stderr=subprocess.STDOUT,
                                 creationflags=subprocess.CREATE_NO_WINDOW)
        try:
            code = child.wait(timeout)
        except BaseException:
            # Build.bat and RunUAT.bat start the real tool below cmd.exe. End everything this driver started.
            subprocess.run(["taskkill", "/T", "/F", "/PID", str(child.pid)], stdin=subprocess.DEVNULL,
                           stdout=output, stderr=subprocess.STDOUT, creationflags=subprocess.CREATE_NO_WINDOW)
            child.wait()
            raise
    require(code == 0, f"Exit {code}. Inspect {log}")


def prepare(root, name):
    project = root / name
    host = root / "Host"
    require((host / ".esql-acceptance-host").is_file(), "Prepare a clean acceptance host first")
    ignored = shutil.ignore_patterns("Binaries", "Saved", "Intermediate", "DerivedDataCache", "Plugins", "__pycache__")
    shutil.copytree(SQL / "Samples" / name, project, ignore=ignored)
    for plugin in ("UnrealExtendedSQL", "UnrealExtendedFoundation"):
        # Real consumers hold the complete folder. Its tests and tools must not affect their targets or package.
        shutil.copytree(SQL.parent / plugin, project / "Plugins" / plugin, ignore=ignored)
    if name == "BlankSQL":
        require(not (project / "Source").exists(), "Unexpected native project")
        assets = project / "Content/Starter"
        assets.mkdir()
        for bp in ("BP_Starter", "BP_Receipt"):
            shutil.copy2(host / f"Content/Starter/{bp}.uasset", assets)
    else:
        (project / "Content/SQL").mkdir(parents=True, exist_ok=True)
        shutil.copy2(host / "Content/Probe/Catalog.db", project / "Content/SQL")


def cook(engine, root, name):
    project = root / ("Host" if name == "ESQLProbe" else name)
    descriptor = project / f"{name}.uproject"
    run([engine / "Build/BatchFiles/RunUAT.bat", "BuildCookRun", f"-project={descriptor}",
         "-noP4", "-unattended", "-nocompileeditor", "-skipbuildeditor", "-build", "-cook",
         "-map=/Engine/Maps/Entry", "-stage", "-pak", "-platform=Win64", "-clientconfig=Shipping",
         "-utf8output", f"-UbtArgs=-MaxParallelActions=4 -WaitMutex {UNITY}",
         "-AdditionalCookerOptions=-NoSound -NoSteam -NoAnalytics -ddc=InstalledNoZenLocalFallback"],
        root / f"{name}-Shipping.log")
    return verify_package(project, name)


def verify_package(project, name):
    stage = project / "Saved/StagedBuilds/Windows"
    require(any(stage.rglob("*.pak")), "No content pak")
    blocked = ("unrealeditor", "extendedsqleditor", "esqlprobeeditor", "talesoftrade", "pawnstarz", "python3")
    receipt = json.loads((project / f"Binaries/Win64/{name}-Win64-Shipping.target").read_bytes())
    require(receipt["TargetType"] == "Game" and receipt["TargetName"] == name and
            receipt["Configuration"] == "Shipping" and receipt["Platform"] == "Win64", "Wrong build receipt")
    dependencies = [entry["Path"].lower() for entry in receipt["RuntimeDependencies"]]
    require(not any(tag in path for tag in blocked for path in dependencies), "Editor or game-specific runtime dependency")
    if name in SAMPLES:
        require(not any("esqlprobe" in path or "extendedsqlnet" in path for path in dependencies),
                "Sample depends on the acceptance host or the optional transport")
    for file in stage.rglob("*"):
        if file.is_file():
            require(file.suffix.lower() not in (".db", ".py", ".sql", ".cpp", ".h") and
                    not any(tag in file.name.lower() for tag in blocked), f"Unexpected loose dependency {file}")
    binaries = list((stage / name / "Binaries/Win64").glob("*-Win64-Shipping.exe"))
    require(len(binaries) == 1, f"Expected one staged Shipping target under {name}")
    return binaries[0]


def test_sample(root, name, binary):
    for index in (1, 2):
        directory = root / f"{name}-User{index}"
        directory.mkdir()
        run([binary, "-unattended", "-nullrhi", "-nosound", "-NoSteam", "-NoAnalytics", "-NoCrashDialog",
             f"-UserDir={directory.as_posix()}"], directory / "Launch.log", 180)
        if name == "BlankSQL":
            receipt = directory / "Saved/SaveGames/SQLVerified.sav"
            data = receipt.read_bytes()
            require(data.startswith(b"GVAS") and b"BP_Receipt" in data, "Missing Blueprint query receipt")
        else:
            folder = directory / "Saved/Consumer"
            require((folder / "Passed.txt").read_text() == "129", "C++ read failed")
            for version, columns, expected in ((1, "points", (127,)), (2, "points,bonus", (127, 2))):
                db = sqlite3.connect((folder / f"v{version}.db").as_uri() + "?mode=ro", uri=True)
                try:
                    require(db.execute("PRAGMA integrity_check").fetchall() == [("ok",)], "Bad database")
                    require(db.execute(f"SELECT {columns} FROM scores WHERE id='beacon'").fetchall() == [expected],
                            "Upgrade changed source or lost points")
                finally:
                    db.close()
    print(name, "PASS", flush=True)


def stage_editor_plugins(root):
    # Use the prebuilt plugin modules, never the consumer's project module or a probe DLL.
    for plugin in ("UnrealExtendedSQL", "UnrealExtendedFoundation"):
        relative = Path("Plugins") / plugin / "Binaries/Win64"
        source = root / "SQLConsumer" / relative
        target = root / "BlankSQL" / relative
        target.mkdir(parents=True, exist_ok=True)
        for binary in [source / "UnrealEditor.modules", *source.glob("UnrealEditor-*.dll")]:
            shutil.copy2(binary, target)


def build_sample(engine, root, name):
    prepare(root, name)
    project = root / name / f"{name}.uproject"
    if name == "BlankSQL":
        stage_editor_plugins(root)
    # Packaging requires this project's editor receipt, even for the temporary content-only target.
    run([engine / "Build/BatchFiles/Build.bat", f"{name}Editor", "Win64", "Development", f"-Project={project}",
         "-WaitMutex", "-NoHotReloadFromIDE", "-MaxParallelActions=4", UNITY], root / f"{name}-Editor.log")
    binary = cook(engine, root, name)
    test_sample(root, name, binary)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("engine", type=Path)
    parser.add_argument("root", type=Path)
    parser.add_argument("--sample", choices=SAMPLES)
    args = parser.parse_args()
    for sample in ([args.sample] if args.sample else SAMPLES):
        build_sample(args.engine.resolve(strict=True), args.root.resolve(strict=True), sample)
