#!/usr/bin/env python3
# Copyright Moon Punch Games. All Rights Reserved.
"""Run the real seven .Build.cs files against fixture target/config objects without Unreal."""
from pathlib import Path
import argparse
import os
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dotnet", default="dotnet", help=".NET 8 SDK executable")
    parser.add_argument("--ios-sdk", type=Path, help="Optional actual install_ios.py output folder")
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="emeta-rules-") as temporary:
        work = Path(temporary)
        for name in ("Profile.csproj", "Fixture.cs", "Profile.cs"):
            shutil.copyfile(ROOT/"Tests"/"Rules"/name, work/name)
        (work/"NuGet.Config").write_text("<configuration><packageSources><clear/></packageSources></configuration>")
        env = dict(os.environ, EMETA_SOURCE=str(ROOT/"Source"), DOTNET_CLI_HOME=temporary,
                   DOTNET_CLI_TELEMETRY_OPTOUT="1", DOTNET_NOLOGO="1",
                   EMETA_RULES_IOS=str(options.ios_sdk.resolve()) if options.ios_sdk else "")
        subprocess.run([options.dotnet,"build","--disable-build-servers","-p:UseSharedCompilation=false"],
                       cwd=work, env=env, check=True,timeout=120)
        subprocess.run([options.dotnet,"bin/Debug/net8.0/Profile.dll"],cwd=work, env=env, check=True,timeout=30)


if __name__ == "__main__":
    main()
