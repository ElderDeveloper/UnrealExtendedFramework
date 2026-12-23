"""What UnrealBuildTool finds in a project that contains the complete plugin folder."""
import json
from pathlib import Path
import unittest

SQL = Path(__file__).resolve().parents[1]


def rules(folder):
    """The search of UE 5.6, EpicGames.Build/System/Rules.cs, FindAllRulesFilesRecursively."""
    if not folder.is_dir():
        return []
    found, deeper, plugin = [], True, False
    entries = sorted(folder.iterdir())
    for path in entries:
        name = path.name.lower()
        if not path.is_file():
            continue
        if name.endswith(".target.cs"):
            found.append(path)
        elif name.endswith((".build.cs", ".automation.csproj", ".ubtplugin.csproj")):
            found.append(path)
            deeper = False
        elif name.endswith(".uplugin"):
            plugin, deeper = True, False
        elif name == ".ubtignore":
            deeper = False
    folders = [folder / "Source", folder / "Build"] if plugin else [p for p in entries if p.is_dir()] if deeper else []
    return found + [path for child in folders for path in rules(child)]


class Consumer(unittest.TestCase):
    def test_a_project_gets_only_the_modules_the_plugins_declare(self):
        # A second Game target stops project file generation and packaging of the consumer.
        # Other plugins of the framework can lie beside these and bring third-party modules that they do not declare.
        for name in ("UnrealExtendedSQL", "UnrealExtendedFoundation"):
            plugin = SQL.parent / name
            with self.subTest(plugin=name):
                declared = {m["Name"] for m in json.loads((plugin / f"{name}.uplugin").read_bytes())["Modules"]}
                found = {p.name.split(".")[0] for p in rules(plugin / "Source")}
                self.assertEqual(found, declared, "The search itself no longer finds the plugin's modules")
                leaked = [p.relative_to(plugin).as_posix() for part in ("Tests", "Build") for p in rules(plugin / part)]
                self.assertEqual(leaked, [], "Every project that contains the plugin gets these rules")

    def test_the_prepared_host_keeps_its_targets(self):
        # PrepareHost.ps1 copies this folder as it is.
        found = {p.name for p in rules(SQL / "Tests/Host/Source")}
        self.assertLessEqual({"ESQLProbe.Target.cs", "ESQLProbeEditor.Target.cs", "ESQLProbe.Build.cs"}, found)


if __name__ == "__main__":
    unittest.main()
