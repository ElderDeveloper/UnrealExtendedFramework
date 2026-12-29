"""Check the standalone test entry points."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
import unittest

SQL = Path(__file__).resolve().parents[1]


class Drivers(unittest.TestCase):
    def test_every_test_file_runs_its_tests_when_started_directly(self):
        files = sorted([*(SQL / "Tools").glob("test_*.py"), *(SQL / "Tests").glob("test_*.py")])
        self.assertGreater(len(files), 8)

        def start(path):
            done = subprocess.run([sys.executable, "-B", path, "-k", "no_test_has_this_name"], cwd=path.parent,
                                  capture_output=True, text=True)
            return "Ran 0 tests" in done.stderr

        with ThreadPoolExecutor(4) as pool:
            silent = [path.name for path, ran in zip(files, pool.map(start, files)) if not ran]
        self.assertEqual(silent, [], "python <file> ends with success and runs nothing")


if __name__ == "__main__":
    unittest.main()
