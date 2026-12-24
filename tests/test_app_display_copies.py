"""Every app carries its own copy of app_display, and the copies must stay the same.

The component is copied, not shared, because CI's warning check reads only an app's main/ and components/.
"""

import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def component_files(copy):
    """List the files of one copy that must match the others.

    Args:
        copy: Folder of one app_display component.

    Returns:
        Set of paths relative to the folder, without README.md (each app writes its own) and hidden files.
    """
    paths = (path.relative_to(copy) for path in copy.rglob("*") if path.is_file())
    return {p.as_posix() for p in paths if p.name != "README.md" and not any(part.startswith(".") for part in p.parts)}


class AppDisplayCopiesTest(unittest.TestCase):
    """projects/*/components/app_display, file by file."""

    def test_copies_are_identical(self):
        """A display fix cannot reach one app only."""
        copies = sorted(ROOT.glob("projects/*/components/app_display"))
        self.assertGreater(len(copies), 1)
        names = component_files(copies[0])
        self.assertIn("app_display.c", names)
        for copy in copies[1:]:
            self.assertEqual(component_files(copy), names, f"{copy} and {copies[0]} hold different files")
        for name in sorted(names):
            with self.subTest(file=name):
                self.assertEqual(len({(copy / name).read_bytes() for copy in copies}), 1)


if __name__ == "__main__":
    unittest.main()
