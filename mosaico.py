#!/usr/bin/env python3
"""Ejecuta las herramientas del Mosaico fijadas en submodule/."""
import runpy
import sys
from pathlib import Path

CLI = Path(__file__).resolve().parent / "submodule/esp-mosaico-utils/mosaico-tools/mosaico.py"

if __name__ == "__main__":
    if not CLI.is_file():
        sys.exit("Faltan los submódulos. Ejecuta: git submodule update --init")
    runpy.run_path(str(CLI), run_name="__main__")
