"""Every app carries its own copy of app_display, and the copies must stay the same.

The component is copied, not shared, because CI's warning check reads only an app's main/ and components/.
"""

import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FILES = ("app_display.c", "include/app_display.h", "CMakeLists.txt")


class AppDisplayCopiesTest(unittest.TestCase):
    """projects/*/components/app_display, file by file."""

    def test_copies_are_identical(self):
        """A display fix cannot reach one app only."""
        copies = sorted(ROOT.glob("projects/*/components/app_display"))
        self.assertGreater(len(copies), 1)
        for name in FILES:
            with self.subTest(file=name):
                self.assertEqual(len({(copy / name).read_bytes() for copy in copies}), 1)


if __name__ == "__main__":
    unittest.main()
