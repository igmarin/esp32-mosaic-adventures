#!/usr/bin/env python3
"""Build every app for the board, or smoke test it in the simulator, failing as CI needs.

Usage, with the ESP-IDF environment active:

    python3 scripts/ci_firmware.py build
    python3 scripts/ci_firmware.py sim

Neither step talks to a board.
"""

import argparse
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TARGET = "esp32s31"
SIM_SECONDS = 15

ANSI = re.compile(r"\x1b\[[0-9;]*[mK]")
LAST_ERROR = re.compile(r"\blast_error=(\S+)")


def find_apps(root):
    """Return the apps: every folder under projects/ that is a CMake project, sorted."""
    return sorted(cmake.parent for cmake in (root / "projects").glob("*/CMakeLists.txt"))


def has_host_backend(app):
    """Tell whether the simulator can run the app's own code, in either supported layout."""
    return (app / "pc/CMakeLists.txt").is_file() or any(app.glob("components/*/host/CMakeLists.txt"))


def own_warnings(lines, name):
    """Return the compiler warnings reported in an app's main/ or components/ folder.

    IDF already makes most warnings errors, but leaves unused code, deprecations and several
    -Wextra checks as warnings. Code from others (managed components, submodules) and
    generated code under build/ is not ours to fix.
    """
    ours = re.compile(rf"projects/{re.escape(name)}/(?:main|components)/[^:]+:\d+(?::\d+)?: warning: ")
    plain = (ANSI.sub("", line) for line in lines)
    return [line for line in plain if ours.search(line)]


def sim_failure(lines):
    """Return why the simulator output is not a pass, or None.

    The simulator exits with 0 even when the app reports an error, so the host backend's
    ``last_error=`` lines are the result: there must be at least one, and all must be 0.
    """
    values = [value for line in lines for value in LAST_ERROR.findall(line)]
    if not values:
        return "the simulator printed no last_error line"
    bad = [value for value in values if value != "0"]
    return f"the simulator reported last_error={bad[0]}" if bad else None


def run(command, cwd):
    """Run a command, echo its output as it arrives and return its status and lines."""
    lines = []
    with subprocess.Popen(
        command, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace"
    ) as process:
        for line in process.stdout:
            print(line, end="", flush=True)
            lines.append(line.rstrip("\n"))
    return process.returncode, lines


def report(failures):
    """Print each failure and return the process exit status."""
    for failure in failures:
        print(f"FAILED: {failure}")
    return 1 if failures else 0


def build(root=ROOT, runner=run):
    """Build every app for the board; fail on a build error or a warning from our files."""
    apps = find_apps(root)
    failures = [] if apps else ["no app found under projects/"]
    for app in apps:
        status, lines = runner(["idf.py", "-C", str(app), "-D", f"IDF_TARGET={TARGET}", "build"], root)
        if status != 0:
            failures.append(f"{app.name}: build failed with status {status}")
        failures.extend(f"{app.name}: {warning}" for warning in own_warnings(lines, app.name))
    return report(failures)


def simulate(root=ROOT, runner=run):
    """Run the headless simulator on every app with a host backend.

    Needs the components a build downloads. Fails when no app can be simulated.
    """
    failures = []
    simulated = 0
    for app in find_apps(root):
        if not has_host_backend(app):
            print(f"{app.name}: no host backend, simulator skipped")
            continue
        simulated += 1
        command = [sys.executable, "mosaico.py", "project", "sim", "--project", str(app)]
        status, lines = runner([*command, "--headless", "--duration", str(SIM_SECONDS)], root)
        failure = f"the simulator exited with status {status}" if status != 0 else sim_failure(lines)
        if failure:
            failures.append(f"{app.name}: {failure}")
    if not simulated:
        failures.append("no app has a host backend to simulate")
    return report(failures)


def main(argv=None):
    """Run the step named on the command line."""
    steps = {"build": build, "sim": simulate}
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("step", choices=steps)
    return steps[parser.parse_args(argv).step]()


if __name__ == "__main__":
    sys.exit(main())
