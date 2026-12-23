"""Tests for scripts/ci_firmware.py, the firmware build and simulator checks that CI runs."""

import contextlib
import io
import re
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))

import ci_firmware

OURS = "/w/repo/projects/tuner/components/app_pitch/app_pitch.c:9:5: warning: unused variable 'x' [-Wunused-variable]"


class WorkspaceCase(unittest.TestCase):
    """A temporary workspace with a projects/ folder and a recording command runner."""

    def setUp(self):
        """Create the empty workspace."""
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        (self.root / "projects").mkdir()
        self.commands = []
        self.outputs = {}

    def add_file(self, relative):
        """Create an empty file and its parent folders inside the workspace."""
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.touch()

    def add_app(self, name, host=False):
        """Create an app, optionally with a simulator host backend."""
        self.add_file(f"projects/{name}/CMakeLists.txt")
        if host:
            self.add_file(f"projects/{name}/components/app_{name}/host/CMakeLists.txt")

    def runner(self, command, cwd):
        """Record a command and return the result prepared for its app, or success."""
        self.commands.append(command)
        for name, result in self.outputs.items():
            if any(Path(part).name == name for part in command):
                return result
        return 0, ["tuner_backend: loop=1, last_error=0"]

    def check(self, function):
        """Run a check with the recording runner and return its status and printed text."""
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            status = function(self.root, self.runner)
        return status, output.getvalue()


class AppDiscoveryTest(WorkspaceCase):
    """Which folders under projects/ are apps, and which can be simulated."""

    def test_finds_every_folder_with_a_cmake_project_in_order(self):
        """Every app is found without being listed; other folders are ignored."""
        self.add_app("wake_mac")
        self.add_app("tuner")
        self.add_file("projects/notes/README.md")
        self.assertEqual([app.name for app in ci_firmware.find_apps(self.root)], ["tuner", "wake_mac"])

    def test_host_backend_in_a_component_or_in_pc(self):
        """Both layouts the simulator accepts count as a host backend."""
        self.add_app("tuner", host=True)
        self.add_app("legacy")
        self.add_file("projects/legacy/pc/CMakeLists.txt")
        self.add_app("plain")
        found = {app.name: ci_firmware.has_host_backend(app) for app in ci_firmware.find_apps(self.root)}
        self.assertEqual(found, {"legacy": True, "plain": False, "tuner": True})


class OwnWarningsTest(unittest.TestCase):
    """Which compiler warnings come from this repository's files."""

    def test_reports_warnings_from_main_and_components(self):
        """Warnings in the app's own sources and headers are reported, without color codes."""
        main = "/w/repo/projects/tuner/main/main.c:3:1: warning: something [-Wextra]"
        colored = "\x1b[01m\x1b[K" + OURS.replace(" warning:", "\x1b[m\x1b[K \x1b[01;35m\x1b[Kwarning:\x1b[m\x1b[K")
        self.assertEqual(ci_firmware.own_warnings([main, colored], "tuner"), [main, OURS])

    def test_ignores_other_code_and_other_lines(self):
        """Third-party, submodule and generated code is not ours, and notes are not warnings."""
        lines = [
            "/w/repo/projects/tuner/managed_components/lvgl__lvgl/src/a.c:1:1: warning: x",
            "/w/repo/projects/tuner/build/gen/a.c:1:1: warning: x",
            "/w/repo/submodule/esp-mosaico-bsp/components/bsp/a.c:1:1: warning: x",
            "/w/repo/projects/tuner/main/main.c:3:1: note: declared here",
            "[1/9] Building C object projects/tuner/main/warning.c.obj",
        ]
        self.assertEqual(ci_firmware.own_warnings(lines, "tuner"), [])


class SimulatorOutputTest(unittest.TestCase):
    """The simulator must say last_error=0: it exits with 0 even when the app reports an error."""

    def test_accepts_only_zero(self):
        """Every report has to be exactly zero."""
        self.assertIsNone(ci_firmware.sim_failure(["tuner_backend: loop=1, last_error=0"]))
        for bad in ("5", "-1", "0x1"):
            lines = ["tuner_backend: loop=1, last_error=0", f"tuner_backend: last_error={bad}"]
            self.assertIn(f"last_error={bad}", ci_firmware.sim_failure(lines))

    def test_fails_without_a_report(self):
        """A silent simulator is a failure, not a pass."""
        self.assertIn("no last_error", ci_firmware.sim_failure(["Checking simulator..."]))


class BuildTest(WorkspaceCase):
    """Building every app for the board."""

    def test_builds_every_app_for_the_board(self):
        """Each app gets its own idf.py build for esp32s31."""
        self.add_app("tuner")
        self.add_app("wake_mac")
        status, _ = self.check(ci_firmware.build)
        self.assertEqual(status, 0)
        self.assertEqual(
            self.commands[0],
            ["idf.py", "-C", str(self.root / "projects/tuner"), "-D", "IDF_TARGET=esp32s31", "build"],
        )
        self.assertEqual(len(self.commands), 2)

    def test_fails_on_a_build_error_and_still_builds_the_rest(self):
        """One broken app fails the check without hiding the others."""
        self.add_app("tuner")
        self.add_app("wake_mac")
        self.outputs["tuner"] = (2, ["error"])
        status, text = self.check(ci_firmware.build)
        self.assertEqual(status, 1)
        self.assertIn("tuner: build failed", text)
        self.assertEqual(len(self.commands), 2)

    def test_fails_on_a_warning_from_our_files(self):
        """A build that succeeds with our warnings still fails."""
        self.add_app("tuner")
        self.outputs["tuner"] = (0, [OURS])
        status, text = self.check(ci_firmware.build)
        self.assertEqual(status, 1)
        self.assertIn("unused variable", text)

    def test_fails_when_there_is_nothing_to_build(self):
        """An empty projects/ folder means the check is broken."""
        status, _ = self.check(ci_firmware.build)
        self.assertEqual(status, 1)


class SimulateTest(WorkspaceCase):
    """Running the headless smoke test."""

    def test_simulates_apps_with_a_backend_and_names_the_skipped_ones(self):
        """An app without a host backend is skipped out loud."""
        self.add_app("tuner", host=True)
        self.add_app("wake_mac")
        status, text = self.check(ci_firmware.simulate)
        self.assertEqual(status, 0)
        self.assertEqual(
            self.commands,
            [
                [
                    sys.executable,
                    "mosaico.py",
                    "project",
                    "sim",
                    "--project",
                    str(self.root / "projects/tuner"),
                    "--headless",
                    "--duration",
                    "15",
                ]
            ],
        )
        self.assertIn("wake_mac: no host backend, simulator skipped", text)

    def test_fails_on_an_exit_code_or_a_bad_report(self):
        """Both a failed command and a nonzero last_error fail the check."""
        self.add_app("tuner", host=True)
        for result in ((1, ["tuner_backend: last_error=0"]), (0, ["tuner_backend: last_error=7"])):
            self.outputs["tuner"] = result
            status, text = self.check(ci_firmware.simulate)
            self.assertEqual(status, 1, result)
            self.assertIn("tuner: ", text)

    def test_fails_when_no_app_could_be_simulated(self):
        """Losing the only host backend must not turn the smoke test into a silent pass."""
        self.add_app("tuner")
        status, _ = self.check(ci_firmware.simulate)
        self.assertEqual(status, 1)


class WorkflowTest(unittest.TestCase):
    """CI must build with the toolchain the apps are developed with."""

    def test_ci_installs_the_revision_the_readme_pins(self):
        """The README and the workflow name the same ESP-IDF revision."""
        root = Path(__file__).resolve().parents[1]
        readme = re.findall(r"git checkout ([0-9a-f]{40})", (root / "README.md").read_text(encoding="utf-8"))
        workflow = (root / ".github/workflows/ci.yml").read_text(encoding="utf-8")
        self.assertEqual(len(readme), 1)
        self.assertEqual(re.findall(r"IDF_REVISION: ([0-9a-f]{40})", workflow), readme)


class CommandTest(unittest.TestCase):
    """The command line and the real runner."""

    def test_runner_returns_the_status_and_both_streams(self):
        """Output is captured from stdout and stderr, and echoed for the CI log."""
        script = "import sys; print('out'); print('err', file=sys.stderr); sys.exit(3)"
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            status, lines = ci_firmware.run([sys.executable, "-c", script], Path.cwd())
        self.assertEqual(status, 3)
        self.assertEqual(sorted(lines), ["err", "out"])
        self.assertIn("out", output.getvalue())

    def test_an_unknown_step_is_rejected(self):
        """Only the two steps exist."""
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            ci_firmware.main(["flash"])


if __name__ == "__main__":
    unittest.main()
