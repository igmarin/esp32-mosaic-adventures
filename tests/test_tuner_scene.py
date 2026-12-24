"""Checks that the tuner's scene, fonts and C screen logic agree.

`tuner_screen.c` centers the note and octave labels with glyph-width tables. Here the
widths are read again from the font and sizes named in `ui/main.json`, so changing
either fails until the tables are regenerated: the failure message holds the new rows.
The scene's text colors are checked against its background too, each label's font_charset
against the text the C code sends it, and the drawn scale against the marker's positions.
"""

import json
import math
import re
import struct
import unittest
from pathlib import Path

COMPONENT = Path(__file__).resolve().parent.parent / "projects/tuner/components/app_tuner"
SCENE_DIR = COMPONENT / "ui"
SCREEN_C = COMPONENT / "tuner_screen.c"
SCREEN_H = COMPONENT / "include/tuner_screen.h"
MODEL_C = COMPONENT / "tuner_model.c"


class Font:
    """The horizontal glyph metrics of a TrueType font, read with the standard library."""

    def __init__(self, path):
        """Read the table directory of the font at `path`."""
        self.data = Path(path).read_bytes()
        count = struct.unpack_from(">H", self.data, 4)[0]
        self.tables = {}
        for index in range(count):
            tag, _, offset, _ = struct.unpack_from(">4sIII", self.data, 12 + 16 * index)
            self.tables[tag.decode("ascii")] = offset
        self.units_per_em = self._read(">H", "head", 18)
        self.long_loca = self._read(">h", "head", 50) == 1
        self.metric_count = self._read(">H", "hhea", 34)

    def _read(self, layout, table, offset):
        """Return the first value of `layout` at `offset` bytes into `table`."""
        return struct.unpack_from(layout, self.data, self.tables[table] + offset)[0]

    def glyph_id(self, character):
        """Return the glyph of a Basic Multilingual Plane character (cmap format 4)."""
        code = ord(character)
        cmap = self.tables["cmap"]
        for index in range(self._read(">H", "cmap", 2)):
            platform, encoding, offset = struct.unpack_from(">HHI", self.data, cmap + 4 + 8 * index)
            if (platform, encoding) == (3, 1):
                break
        else:
            raise ValueError("font has no Windows Unicode cmap")
        sub = cmap + offset
        layout, segments_x2 = struct.unpack_from(">H4xH", self.data, sub)
        if layout != 4:
            raise ValueError(f"unsupported cmap format {layout}")
        for segment in range(segments_x2 // 2):
            ends = sub + 14 + 2 * segment
            starts = ends + segments_x2 + 2
            end = struct.unpack_from(">H", self.data, ends)[0]
            start = struct.unpack_from(">H", self.data, starts)[0]
            if start <= code <= end:
                delta = struct.unpack_from(">H", self.data, starts + segments_x2)[0]
                range_at = starts + 2 * segments_x2
                range_offset = struct.unpack_from(">H", self.data, range_at)[0]
                if range_offset == 0:
                    return (code + delta) & 0xFFFF
                at = range_at + range_offset + 2 * (code - start)
                glyph = struct.unpack_from(">H", self.data, at)[0]
                return (glyph + delta) & 0xFFFF if glyph else 0
        raise ValueError(f"font has no glyph for {character!r}")

    def extents(self, character, size):
        """Return (xMin, xMax, advance) of `character` in whole px at `size` px per em.

        The ink rounds outward and the advance to the nearest pixel, as the scene
        compiler's rasterizer draws it (compare `gspc asset-info --text`).
        """
        glyph = self.glyph_id(character)
        if self.long_loca:
            start = self._read(">I", "loca", 4 * glyph)
        else:
            start = 2 * self._read(">H", "loca", 2 * glyph)
        x_min, _, x_max = struct.unpack_from(">hhh", self.data, self.tables["glyf"] + start + 2)
        advance = self._read(">H", "hmtx", 4 * min(glyph, self.metric_count - 1))
        scale = size / self.units_per_em
        return math.floor(x_min * scale), math.ceil(x_max * scale), round(advance * scale)


def scene():
    """Return the parsed ui/main.json."""
    return json.loads((SCENE_DIR / "main.json").read_text(encoding="utf-8"))


def table_rows(name):
    """Return the {left, right, advance} rows of the glyph_t table `name` in tuner_screen.c."""
    source = SCREEN_C.read_text(encoding="utf-8")
    body = re.search(rf"static const glyph_t {name}(?:\[\d+\])? = (\{{.*?\}});", source, re.DOTALL)
    if not body:
        raise AssertionError(f"tuner_screen.c has no glyph_t table {name}")
    rows = re.findall(r"\{\s*(-?\d+),\s*(-?\d+),\s*(-?\d+)\s*\}", body.group(1))
    return [tuple(int(value) for value in row) for row in rows]


def contrast(first, second):
    """Return the WCAG contrast ratio of two "#RRGGBB" colors."""

    def luminance(color):
        """Return the WCAG relative luminance of a "#RRGGBB" color."""
        channels = (int(color[at : at + 2], 16) / 255 for at in (1, 3, 5))
        linear = [c / 12.92 if c <= 0.03928 else ((c + 0.055) / 1.055) ** 2.4 for c in channels]
        return 0.2126 * linear[0] + 0.7152 * linear[1] + 0.0722 * linear[2]

    light, dark = sorted((luminance(first), luminance(second)), reverse=True)
    return (light + 0.05) / (dark + 0.05)


class TunerSceneTest(unittest.TestCase):
    """ui/main.json against tuner_screen.c and tuner_screen.h."""

    def test_glyph_tables_match_the_fonts(self):
        """LETTER and SHARP use the note label's font and size, DIGIT the octave label's."""
        labels = {item.get("name"): item for item in scene()["objects"]}
        tables = (
            ("LETTER", "note", "ABCDEFG"),
            ("SHARP", "note", "#"),
            ("DIGIT", "octave", "0123456789"),
        )
        for table, label, characters in tables:
            with self.subTest(table=table):
                font = Font(SCENE_DIR / labels[label]["font"])
                size = labels[label]["font_size"]
                expected = [font.extents(character, size) for character in characters]
                rows = ", ".join(f"{{{left}, {right}, {advance}}}" for left, right, advance in expected)
                self.assertEqual(
                    table_rows(table),
                    expected,
                    f"\n{table} in tuner_screen.c does not match the {label} label "
                    f"({labels[label]['font']} at {size} px). Expected rows: {rows}",
                )

    def test_charsets_hold_every_character_the_code_sends(self):
        """A character missing from a label's font_charset is not drawn correctly."""
        screen = SCREEN_C.read_text(encoding="utf-8")
        names = re.search(r"NOTE_NAMES\[12\] = \{(.*?)\};", MODEL_C.read_text(encoding="utf-8"))
        hints = re.findall(r'return "([^"]*)";', screen[screen.index("*tuner_screen_hint_text(") :])
        self.assertEqual(len(hints), 4)
        zero, offset = re.search(r'cents == 0 \? "([^"]*)" : "([^"]*)"', screen).groups()
        cents = [offset.replace("%+d", f"{value:+d}") for value in range(-50, 51) if value]
        sent = {
            "note": [*re.findall(r'"([^"]*)"', names.group(1)), " "],
            "octave": ["0123456789", " "],
            "cents": [zero, *cents, " "],
            "hint": hints,
        }
        labels = {item.get("name"): item for item in scene()["objects"]}
        for name, texts in sent.items():
            with self.subTest(label=name):
                missing = set("".join(texts)) - set(labels[name]["font_charset"])
                self.assertEqual(missing, set(), f"add them to the font_charset of {name}")

    def test_marker_scale_matches_the_constants(self):
        """The marker's range, the track and the five ticks match the header's marker positions."""
        header = SCREEN_H.read_text(encoding="utf-8")
        low, center, high = (
            int(re.search(rf"#define TUNER_SCREEN_MARKER_X_{name} (\d+)", header).group(1))
            for name in ("MIN", "CENTER", "MAX")
        )
        objects = scene()["objects"]
        marker = next(item for item in objects if item.get("name") == "marker")
        self.assertEqual(marker["x"], {"default": center, "min": low, "max": high})
        half = marker["w"] // 2
        bars = [item for item in objects if item["type"] == "container" and item is not marker]
        track = max(bars, key=lambda item: item["w"])
        self.assertEqual((track["x"], track["x"] + track["w"]), (low + half, high + half))
        ticks = sorted((item for item in bars if item is not track), key=lambda item: item["x"])
        self.assertEqual(len(ticks), 5)
        # The end ticks are flush with the track's ends; the inner three are centered on their offsets.
        self.assertEqual((ticks[0]["x"], ticks[-1]["x"] + ticks[-1]["w"]), (low + half, high + half))
        self.assertEqual(
            [tick["x"] + tick["w"] // 2 for tick in ticks[1:-1]],
            [x + half for x in ((low + center) // 2, center, (center + high) // 2)],
        )
        self.assertIs(max(ticks, key=lambda item: item["h"]), ticks[2], "0 cents has the tallest tick")

    def test_text_colors_are_readable(self):
        """Every label is at least 4.5:1 on the background."""
        layout = scene()
        for item in layout["objects"]:
            if item["type"] == "label":
                with self.subTest(label=item["name"]):
                    self.assertGreaterEqual(contrast(item["fg_color"], layout["screen_bg"]), 4.5)

    def test_idle_color_matches_the_scene(self):
        """The labels the controller colors start in TUNER_SCREEN_COLOR_IDLE."""
        header = SCREEN_H.read_text(encoding="utf-8")
        idle = re.search(r"#define TUNER_SCREEN_COLOR_IDLE 0x([0-9A-F]{6})", header).group(1)
        labels = {item.get("name"): item for item in scene()["objects"]}
        for name in ("note", "octave", "hint"):
            with self.subTest(label=name):
                self.assertEqual(labels[name]["fg_color"], f"#{idle}")


if __name__ == "__main__":
    unittest.main()
