"""Create a second isolated checkout of the acceptance host's source from a Git index.

No existing repository, branch, worktree, personal Git config or remote is used.
The source and destination must be disposable siblings under the system temp folder.
"""
from pathlib import Path
from hashlib import sha256
from contextlib import closing
import argparse
import json
import os
import sqlite3
import subprocess
import sys
import tempfile


def require(condition, why):
    if not condition:
        raise RuntimeError(why)


def execute():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="Task directory containing the prepared Host project")
    parser.add_argument("--verify", action="store_true", help="Compare Shipping reports and repeat export")
    args = parser.parse_args()
    root = args.root.resolve(strict=True)
    require(Path(tempfile.gettempdir()).resolve() in root.parents, "Use a dedicated temp directory")
    host, second, store = [root / name for name in ("Host", "Second", "Index.git")]
    marker = ".esql-acceptance-host"
    require((host / marker).is_file(), "Prepare the first host before comparing it")
    for path in (host, second, store):
        require(path.resolve() == path, "Linked test roots are unsupported")
    env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
    env.update(GIT_CONFIG_NOSYSTEM="1", GIT_CONFIG_GLOBAL=os.devnull)
    git = ["git", "--no-optional-locks", "-c", "core.autocrlf=false", "-c", "core.safecrlf=false"]

    def run(*cmd, where=second, data=None):
        return subprocess.run([*git, "--git-dir", str(store), "--work-tree", str(where), *cmd],
                              check=True, cwd=where, env=env, capture_output=True, input=data).stdout

    if not args.verify:
        require(not store.exists() and not second.exists(), "Fresh checkout required")
        subprocess.run([*git, "init", "--bare", "--quiet", str(store)], env=env, check=True, cwd=root)
        second.mkdir()
        names = ["Config", "Source", "Database", "ESQLProbe.uproject", "MakeCatalog.py", "CrashProbe.py"]
        for name in ("UnrealExtendedFoundation", "UnrealExtendedSQL"):
            for part in (name + ".uplugin", "Source", "Tools", "Config", "Resources"):
                folder = "Plugins/" + name + "/" + part
                if (host / folder).exists():
                    names.append(folder)
        run("add", "-f", "--", *names, where=host)
        tree = run("write-tree", where=host).strip().decode()
        run("read-tree", tree)
        run("checkout-index", "--all")
        require(not (second / "Content").exists() and not (second / "Saved").exists(), "Unexpected generated files")
        (second / marker).touch(exist_ok=False)
        print("Clean source tree", tree, len(run("ls-files", "-z").split(b"\0")) - 1, "files")
        return

    require((second / marker).is_file(), "Run the initial checkout first")
    source = second / "Database/Expedition"
    work = second / "Saved/ExtendedSQL/Checkout"
    require(not work.exists(), "Use a fresh work directory")

    def command(action, request=None):
        args = []
        if request is not None:
            payload = root / "checkout-edit.json"
            payload.write_text(json.dumps(request), encoding="utf-8")
            args = ["--request", str(payload)]
        result = subprocess.run([sys.executable, "-B", str(second / "Plugins/UnrealExtendedSQL/Tools/esql.py"),
                                 action, "--source", str(source), "--work", str(work), *args],
                                check=True, capture_output=True)
        obj = json.loads(result.stdout)
        require(obj["ok"], str(obj))
        return obj

    run("diff", "--exit-code", "--", "Database/Expedition")
    first = command("init")
    # Exercise the generator in both directions before testing a clean repeat.
    original = first["rows"][0][2]
    changed = {"type": "integer", "value": "121"}
    require(original == {"type": "integer", "value": "120"}, "Wrong fixture for the export trial")
    edit = dict(table="mission", key=[first["rows"][0][0]], column="reward")
    command("edit", dict(edit, value=changed, expected_cell=original))
    require(len(command("sync")["files"]) == 1, "Expected one managed export")
    require(run("diff", "--", "Database/Expedition"), "No SQL diff after the changed export")
    command("edit", dict(edit, value=original, expected_cell=changed))
    published = command("sync")
    require(len(published["files"]) == 1, "Expected a regenerated original row file")
    repeated = command("sync")
    require(not repeated["files"] and not repeated["sql"] and repeated["digest"] == published["digest"],
            "Second export changed the source")
    for label in ("ShippingPlay", "Replay"):
        folder = root / label / "Saved/Expedition"
        reports = [json.loads((folder / name).read_bytes()) for name in ("Buy.json", "Resume.json")]
        require(all(r["passed"] and r["compared_reads"] == 2 and r["credits"] == 25 for r in reports), "Replay failed")
        require(not reports[0]["restored"] and reports[1]["restored"] and reports[0]["accepted"] == 1
                and reports[0]["refused"] == 1, "Incorrect command outcome")
        require(reports[0]["missions"] == reports[1]["missions"], "Typed replay mismatch")
        if label == "ShippingPlay":
            expected = reports
        else:
            require(reports == expected, "Checkouts produced different results")
        with closing(sqlite3.connect((folder / "Probe.db").as_uri() + "?mode=ro", uri=True)) as db:
            require(db.execute("PRAGMA integrity_check").fetchall() == [("ok",)], "Invalid snapshot")
            require(db.execute("SELECT * FROM wallet").fetchall() == [("pilot", 25)], "Balance mismatch")
            require(db.execute("SELECT * FROM owned_perk").fetchall() == [("pathfinder",)], "Unexpected purchase")
    require(first["columns"] == ["id", "title", "reward"] and first["table"] == "mission", "Unknown catalog")
    result_rows = [[{"type": t, "value": row[k]} for t, k in (("text", "mission_id"), ("text", "title"), ("integer", "credits_int64"))]
                   for row in expected[0]["missions"]]
    require(result_rows == first["rows"], "Packaged rows differ from the checkout")
    for name in ("Catalog.db", "World.sql", "Manifest.json"):
        require((host / "Content/Expedition" / name).read_bytes() == (second / "Content/Expedition" / name).read_bytes(),
                "Nondeterministic build: " + name)
    run("diff", "--exit-code", "--", "Database/Expedition")
    require(not run("ls-files", "--others", "--", "Database/Expedition").strip(), "Unexpected source files")
    # Exercise a real unresolved delete conflict in a separate disposable index.
    # Stage 2 is deliberately absent. No working-tree file is changed.
    conflict = "Database/Expedition/rows/mission.rows.sql"
    blob = run("rev-parse", ":" + conflict).strip().decode()
    env["GIT_INDEX_FILE"] = str(root / "unmerged.index")
    run("read-tree", "--empty")
    run("update-index", "--index-info", data="".join(f"100644 {blob} {stage}\t{conflict}\n" for stage in (1, 3)).encode())
    stages = run("ls-files", "-u", "--", conflict).decode().splitlines()
    require(len(stages) == 2, "Missing index fixture")
    env.update(GIT_DIR=str(store), GIT_WORK_TREE=str(second))
    marker_path = second / ".git"
    with marker_path.open("x", encoding="utf-8") as f:
        f.write("gitdir: " + store.as_posix() + "\n")
    try:
        blocked = subprocess.run([sys.executable, "-B", str(second / "Plugins/UnrealExtendedSQL/Tools/esql.py"),
                                  "preview", "--source", str(source), "--work", str(work)],
                                 cwd=second, capture_output=True, env=env)
        require(blocked.returncode and "index stages" in json.loads(blocked.stdout)["error"], "Merge conflict ignored")
    finally:
        marker_path.unlink()
    env.pop("GIT_INDEX_FILE")
    report = dict(passed=True, tree=run("write-tree").strip().decode(), tracked_files=len(run("ls-files", "-z").split(b"\0"))-1,
                  typed_rows=len(result_rows), digest=repeated["digest"], source_diff_bytes=0, exports=2, clean_repeat=True,
                  missing_stage_refused=True, verified_snapshots=2,
                  catalog_sha256=sha256((second / "Content/Expedition/Catalog.db").read_bytes()).hexdigest())
    (root / "Replay.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report))


if __name__ == "__main__":
    execute()
