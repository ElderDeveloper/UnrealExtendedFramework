"""Launch one packaged PlanTrial Shipping executable and verify its bounded viewport check."""
import argparse
from pathlib import Path
import re
import subprocess
import sys
import uuid

import validate


def check_proof(saved, token):
    marker = saved / f"PlanTrialShipping-{token}.txt"
    if not marker.is_file() or marker.stat().st_size > 128:
        raise ValueError("No matching Shipping viewport proof")
    match = re.fullmatch(r"Shipping Entry ([1-9][0-9]*) ([1-9][0-9]*)", marker.read_text(encoding="utf-8"))
    if not match:
        raise ValueError("Invalid Shipping map or viewport")
    for folder in ("ExtendedDebug", "PerfSentinel", "Assets"):
        if any(file.is_file() for file in (saved / folder).rglob("*")):
            raise ValueError(f"Unexpected Shipping files under {folder}")
    return tuple(map(int, match.groups()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, required=True, help="Win64 Shipping archive from --package-controls")
    parser.add_argument("--output", type=Path, required=True, help="A new directory for this test's user data")
    args = parser.parse_args()
    if sys.platform != "win32":
        parser.error("This check currently supports Windows packages only")
    archive = args.archive.resolve(strict=True)
    candidates = list(archive.glob("*/PlanTrial/Binaries/Win64/PlanTrial-Win64-Shipping.exe"))
    if len(candidates) != 1:
        parser.error("Expected one packaged PlanTrial Shipping executable")
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    token = uuid.uuid4()
    command = [str(candidates[0]), "-unattended", "-windowed", "-nosplash", "-NoSaveConfig", "-ResX=960", "-ResY=540",
               f"-UserDir={output}", f"-PlanTrialShippingCheck={token.hex}", "-EDbgScenario=DepotDoor",
               f"-EDbgRunId=Run_{token.hex}", "-EDbgQuit", "-EDbgDepotExample", "-EDbgAssetTrace", "-EDbgGameplayTrace",
               "-PlanInventory", "-PlanInventoryCapture",
               "-ini:Game:[/Script/ExtendedFoundation.EFAssetSettings]:bEnableAssetMetrics=True"]
    with (output / "process.log").open("wb") as log:
        subprocess.run(validate.windows_editor_command(command), timeout=120, check=True,
                       stdout=log, stderr=subprocess.STDOUT)
    width, height = check_proof(output / "Saved", token)
    print(f"PlanTrial Shipping {token}: live Entry viewport {width}x{height}, no Debug, PerfSentinel or Foundation asset files")


if __name__ == "__main__":
    main()
