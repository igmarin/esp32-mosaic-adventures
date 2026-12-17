"""Unit tests for the repository launcher mosaico.py."""

import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def run(script, *args):
    """Run a Python script with the current interpreter.

    Args:
        script: Path of the script to run.
        *args: Command-line arguments passed to the script.

    Returns:
        The completed process, with text stdout and stderr. A non-zero exit
        status is returned, not raised.
    """
    return subprocess.run(
        [sys.executable, str(script), *args],
        capture_output=True,
        text=True,
        check=False,
    )


class LauncherTest(unittest.TestCase):
    """Behavior of mosaico.py that does not need the submodules' tools."""

    def test_reports_version(self):
        """The launcher prints its name and version and exits with 0."""
        r = run(ROOT / "mosaico.py", "--version")
        self.assertEqual(r.returncode, 0)
        self.assertIn("mosaico.py", r.stdout)

    def test_explains_missing_submodules(self):
        """Without submodules the launcher exits with 1 and says how to fetch them."""
        with tempfile.TemporaryDirectory() as tmp:
            copy = Path(tmp) / "mosaico.py"
            shutil.copy(ROOT / "mosaico.py", copy)
            r = run(copy, "--version")
        self.assertEqual(r.returncode, 1)
        self.assertIn("git submodule update --init", r.stderr)


if __name__ == "__main__":
    unittest.main()
