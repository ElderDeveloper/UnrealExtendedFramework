"""Generate a private, standalone HTML report for one closed JSONL file."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
MODEL = ROOT / "Source/ExtendedAnalyticsEditor/Private/Model"


def build(binary):
    units = ["EASessionReader", "EASessionImport", "EAReports", "EADashboard"]
    sources = [MODEL / (name + ".cpp") for name in units] + [HERE / "StudioReport.cpp"]
    compiler = os.environ.get("CXX", "cl" if os.name == "nt" else "c++")
    if Path(compiler).stem.lower() in ("cl", "clang-cl"):
        flags = ["/nologo", "/std:c++20", "/O2", "/EHsc", "/utf-8", "/I", MODEL, "/Fe:" + str(binary)]
    else:
        flags = ["-std=c++20", "-O1", "-fno-exceptions", "-fno-rtti", "-Wall", "-Wextra", "-Wshadow",
                 "-Werror", "-pedantic", "-I", MODEL, "-o", binary]
    subprocess.run([compiler, *flags, *sources], cwd=binary.parent, check=True)


def data(binary, source, legacy, compare):
    source = source.absolute()
    if (not source.is_file() or source.suffix.lower() != ".jsonl" or source.resolve() != source
            or source.stat().st_nlink != 1 or source.stat().st_size > 32 * 1024 * 1024 or managed(source)):
        raise ValueError("Use one closed, regular .jsonl file outside the managed store")
    with source.open("rb") as stream:
        result = subprocess.run([binary, legacy, *compare], stdin=stream, stdout=subprocess.PIPE, timeout=45)
    if result.returncode:
        raise ValueError({2: "Need 1–5,000 approved events and up to 256 windows",
                          3: "Use one project and up to twelve builds",
                          4: "Choose two different builds present in the file"}.get(result.returncode, "Cannot render report"))
    return json.loads(result.stdout)


def managed(path):
    return any(p.name.lower() == "unrealextendedanalytics" and p.parent.name.lower() == "saved"
               for p in path.parents)


def render(payload):
    wire = json.dumps(payload, ensure_ascii=True, separators=(",", ":")).replace("<", "\\u003c")
    return (HERE / "ReportTemplate.html").read_text(encoding="utf-8").replace("/*REPORT_DATA*/null", wire)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", type=Path, help="One approved external file. Defaults to the synthetic acceptance fixture")
    parser.add_argument("--legacy-project", default="")
    parser.add_argument("--compare", nargs=2, metavar=("A", "B"))
    parser.add_argument("--output", type=Path, help="New HTML destination. Without this option, preview counts only")
    args = parser.parse_args()
    source = args.input or ROOT / "Resources/Samples/Acceptance.jsonl"
    compare = args.compare or ([] if args.input else ["A", "B"])
    try:
        with tempfile.TemporaryDirectory(prefix="analytics-report-") as tmp:
            binary = Path(tmp) / ("report.exe" if os.name == "nt" else "report")
            build(binary)
            payload = data(binary, source, args.legacy_project, compare)
        count = payload["reports"][0]["events"]
        print(f"{count} approved events, {payload['rejected']} rejected, {payload['omitted']} fields omitted.")
        print("Includes all approved game fields, UTC timestamps and build labels. Excludes UUID headers and paths.")
        if args.output:
            path = args.output.absolute()
            if path.suffix.lower() != ".html" or path.parent.resolve() != path.parent or managed(path):
                raise ValueError("Choose a new .html file outside the managed store")
            html = render(payload)
            with os.fdopen(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w", encoding="utf-8") as out:
                out.write(html)
    except (OSError, ValueError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
