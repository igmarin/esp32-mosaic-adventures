"""Unit tests for the repository launcher mosaico.py."""
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def run(script, *args):
    return subprocess.run(
        [sys.executable, str(script), *args],
        capture_output=True,
        text=True,
    )


class LauncherTest(unittest.TestCase):
    def test_reports_version(self):
        r = run(ROOT / "mosaico.py", "--version")
        self.assertEqual(r.returncode, 0)
        self.assertIn("mosaico.py", r.stdout)

    def test_explains_missing_submodules(self):
        with tempfile.TemporaryDirectory() as tmp:
            copy = Path(tmp) / "mosaico.py"
            shutil.copy(ROOT / "mosaico.py", copy)
            r = run(copy, "--version")
        self.assertEqual(r.returncode, 1)
        self.assertIn("git submodule update --init", r.stderr)


if __name__ == "__main__":
    unittest.main()
