"""The timing plugin must stay independent of Foundation content analysis."""
from pathlib import Path
import tempfile
import unittest

from validate import check_perf_boundary


class AssetBoundaryTests(unittest.TestCase):
    def test_source_and_staging_list(self):
        check_perf_boundary(Path(__file__).resolve().parents[2] / "UnrealExtendedPerfSentinel")

    def test_removed_surface_in_scripts_or_distribution_is_an_error(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            with self.assertRaisesRegex(ValueError, "No PerfSentinel"):
                check_perf_boundary(root, staged=True)
            (root / "perf_sentinel_analyze.py").write_text("print('timings')")
            check_perf_boundary(root, staged=True)
            for file, content in (("perf_sentinel_cook.py", ""), ("perf_sentinel_cook.cpython-312.pyc", ""),
                                  ("Other.py", "def compare_cook_manifests(): pass"),
                                  ("observer.cpp", "EFAssets::OnAssetEvent().AddStatic"),
                                  ("load.cpp", "Provider->CreatePackageDetailsTable(Start, End)"),
                                  ("pages.cpp", 'TEXT("cook_packages")'), ("Old.h", "FString AssetPath;"),
                                  ("menu.h", "FFilePath BaselineCookManifest;"),
                                  ("Plugin.Build.cs", 'new[] { "query", "cook" }')):
                with self.subTest(name=file):
                    path = root / file
                    path.write_text(content)
                    with self.assertRaisesRegex(ValueError, "Retired"):
                        check_perf_boundary(root, staged=True)
                    path.unlink()
