#!/usr/bin/env python3
"""Run the Mosaico tools pinned in submodule/."""

import runpy
import sys
from pathlib import Path

CLI = Path(__file__).resolve().parent / "submodule/esp-mosaico-utils/mosaico-tools/mosaico.py"

if __name__ == "__main__":
    if not CLI.is_file():
        sys.exit("Submodules are missing. Run: git submodule update --init")
    runpy.run_path(str(CLI), run_name="__main__")
