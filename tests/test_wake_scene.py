"""Checks that Wake the Mac's scene and C screen logic agree.

The texts are read from `wake_screen.c` and compared with the `font_charset` of their label in
`ui/main.json`: a character missing from it is not drawn correctly on the board, and nothing else
fails. The constants of `wake_screen.h` that repeat values of the scene are compared with it.
"""

import json
import re
import unittest
from collections import Counter
from pathlib import Path

COMPONENT = Path(__file__).resolve().parent.parent / "projects/wake_mac/components/app_wake"
SCENE = COMPONENT / "ui/main.json"
SCREEN_C = COMPONENT / "wake_screen.c"
SCREEN_H = COMPONENT / "include/wake_screen.h"

STRING = r'"((?:[^"\\\n]|\\.)*)"'
# Where wake_screen.c writes the texts of each label.
TEXT_SOURCES = {
    "title": r"\.title_text = [^\n]*",
    "link": r"LINK_TEXT\[\] = \{[^}]*\}",
    "presence": r"PRESENCE_TEXT\[\] = \{[^}]*\}",
    "notice": r"\.notice_text = [^\n]*",
    "wake": r"snprintf\([^;]*;",
    "pause_label": r"\.pause_text = [^\n]*",
    "pair_label": r"\.pair_text = [^\n]*",
}


def objects():
    """Return the objects of ui/main.json by name."""
    scene = json.loads(SCENE.read_text(encoding="utf-8"))
    return {item["name"]: item for item in scene["objects"]}


def code(path):
    """Return a C file without its comments and #include lines."""
    source = path.read_text(encoding="utf-8")
    return re.sub(r"/\*.*?\*/|//[^\n]*|#include[^\n]*", "", source, flags=re.DOTALL)


def label_texts():
    """Return the string literals of wake_screen.c for each label."""
    source = code(SCREEN_C)
    return {
        label: [text for part in re.findall(pattern, source) for text in re.findall(STRING, part)]
        for label, pattern in TEXT_SOURCES.items()
    }


def constant(name):
    """Return the value of `#define WAKE_SCREEN_<name>` in wake_screen.h."""
    header = SCREEN_H.read_text(encoding="utf-8")
    return int(re.search(rf"#define WAKE_SCREEN_{name} (\w+)", header).group(1), 0)


def color(name):
    """Return the color constant WAKE_SCREEN_COLOR_<name> as the scene writes colors."""
    return f"#{constant(f'COLOR_{name}'):06X}"


class WakeSceneTest(unittest.TestCase):
    """ui/main.json against wake_screen.c and wake_screen.h."""

    def test_every_text_has_a_label(self):
        """A text written somewhere new in wake_screen.c must be added to TEXT_SOURCES."""
        texts = label_texts()
        for label, found in texts.items():
            with self.subTest(label=label):
                self.assertTrue(found)
        self.assertEqual(
            Counter(text for found in texts.values() for text in found),
            Counter(re.findall(STRING, code(SCREEN_C))),
        )
        labels = {name for name, item in objects().items() if item["type"] == "label"}
        self.assertEqual(set(texts), labels)

    def test_header_defines_no_text(self):
        """A text defined in wake_screen.h would be on screen without its characters being checked."""
        header = code(SCREEN_H).replace("\\\n", " ")
        defines = re.findall(r"^[ \t]*#[ \t]*define\b.*", header, flags=re.MULTILINE)
        self.assertTrue(defines)
        self.assertEqual([define for define in defines if '"' in define], [])

    def test_charsets_hold_every_text(self):
        """Each label's font_charset has every character the label can show."""
        scene = objects()
        for label, texts in label_texts().items():
            for text in [scene[label]["text"], *texts]:
                # The only conversion in use is %u, which can show any digit.
                shown = text.replace("%u", "0123456789")
                with self.subTest(label=label, text=text):
                    self.assertNotIn("%", shown)
                    self.assertNotIn("\\", shown)
                    self.assertEqual(set(shown) - set(scene[label]["font_charset"]), set())

    def test_pause_positions_match_the_constants(self):
        """The pause button and its label move between the two positions of the header."""
        left, center = constant("PAUSE_X_LEFT"), constant("PAUSE_X_CENTER")
        scene = objects()
        for name in ("pause", "pause_label"):
            with self.subTest(object=name):
                self.assertEqual(scene[name]["x"], {"default": left, "min": left, "max": center})

    def test_background_matches_the_constant(self):
        """The scene starts on WAKE_SCREEN_COLOR_BG, which the contrast tests assume."""
        layout = json.loads(SCENE.read_text(encoding="utf-8"))
        self.assertEqual(layout["screen_bg"], color("BG"))
        self.assertEqual(objects()["background"]["bg_color"], color("BG"))

    def test_pressed_color_matches_the_constant(self):
        """Pressed buttons are the color the C contrast test reads the labels against."""
        buttons = [item for item in objects().values() if item["type"] == "button"]
        self.assertTrue(buttons)
        for button in buttons:
            with self.subTest(button=button["name"]):
                self.assertEqual(button["pressed_color"], color("PRESSED"))


if __name__ == "__main__":
    unittest.main()
