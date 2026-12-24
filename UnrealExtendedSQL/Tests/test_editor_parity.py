"""Runs the tests of Tests/EditorParity together with the other tests of this folder."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent / "EditorParity"))
sys.dont_write_bytecode = True

from test_parity import Compare, Page, Sample  # noqa: E402,F401
from test_schema import Designer  # noqa: E402,F401

if __name__ == "__main__":
    unittest.main()
