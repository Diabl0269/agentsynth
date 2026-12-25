"""Unit tests for TestModeApp.start against fake executables (no Agent Synth): a build without test mode is refused
before it runs, every launch carries the keychain and audio-device opt-outs, and the startup timeout holds when the
app prints nothing."""

import os
import signal
import stat
import subprocess
import sys
import tempfile
import time
import types
import unittest
import unittest.mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
from agentsynth_testmode import TestModeApp, TestModeError, stale_library  # noqa: E402


def fake_app(folder, body):
    path = os.path.join(folder, "Agent Synth")
    with open(path, "w") as f:
        f.write("#!/bin/sh\n" + body + "\n")
    os.chmod(path, os.stat(path).st_mode | stat.S_IEXEC)
    return path


class LaunchTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)

    def test_a_build_without_test_mode_is_refused_before_it_runs(self):
        ran = os.path.join(self.tmp.name, "ran")
        app = TestModeApp(app_path=fake_app(self.tmp.name, "touch '%s'" % ran), settings_dir=self.tmp.name)
        with self.assertRaisesRegex(TestModeError, "without test mode"):
            app.start()
        self.assertFalse(os.path.exists(ran), "an old build would read the keychain, so it must never start")

    def test_every_launch_opts_out_of_the_keychain_and_the_audio_device(self):
        seen = os.path.join(self.tmp.name, "seen")
        body = (
            "# AGENTSYNTH_AUTOMATION_PORT\n"
            'echo "$@ $AGENTSYNTH_NO_KEYCHAIN $AGENTSYNTH_NO_AUDIO_DEVICE" > \'%s\'\n'
            "echo AGENTSYNTH_AUTOMATION_PORT 1 $$\nsleep 5" % seen
        )
        app = TestModeApp(app_path=fake_app(self.tmp.name, body), settings_dir=self.tmp.name, startup_timeout=5)
        with self.assertRaises(OSError):  # nothing listens on port 1; the launch itself is what is checked
            app.start()
        app.stop()
        with open(seen) as f:
            words = f.read().split()
        for word in ("--automation", "--no-keychain", "--no-audio-device"):
            self.assertIn(word, words)
        self.assertEqual(words[-2:], ["1", "1"], "AGENTSYNTH_NO_KEYCHAIN and AGENTSYNTH_NO_AUDIO_DEVICE set")

    def test_an_app_killed_as_it_starts_says_its_signature_is_stale(self):
        app = TestModeApp(app_path=fake_app(self.tmp.name, "# AGENTSYNTH_AUTOMATION_PORT\nkill -9 $$"), settings_dir=self.tmp.name)
        started = time.time()
        with self.assertRaisesRegex(TestModeError, "signature is probably stale"):
            app.start()
        self.assertLess(time.time() - started, 10, "a killed launch is reported at once, not after the startup timeout")

    def test_an_app_older_than_its_libraries_is_refused_before_it_runs(self):
        # Regression test for FRO2392: a scenario passed against an app built before the fix, because the fast gate
        # rebuilt only the tests.
        build = self.tmp.name
        bundle = os.path.join(build, "AgentSynth_artefacts", "Release")
        os.makedirs(bundle)
        ran = os.path.join(build, "ran")
        app_path = fake_app(bundle, "# AGENTSYNTH_AUTOMATION_PORT\ntouch '%s'" % ran)
        library = os.path.join(build, "libAppUI.a")
        open(library, "w").close()
        now = time.time()
        os.utime(app_path, (now - 60, now - 60))
        with unittest.mock.patch.dict(os.environ, {"AGENTSYNTH_ALLOW_STALE_APP": ""}):
            with self.assertRaisesRegex(TestModeError, "older than .*libAppUI.a"):
                TestModeApp(app_path=app_path, settings_dir=build).start()
            self.assertFalse(os.path.exists(ran))
            os.utime(app_path, (now + 60, now + 60))
            self.assertIsNone(stale_library(app_path), "a relinked app is fine")

    def launched_words(self, **options):
        seen = os.path.join(self.tmp.name, "seen")
        body = "# AGENTSYNTH_AUTOMATION_PORT\necho \"$@\" > '%s'\necho AGENTSYNTH_AUTOMATION_PORT 1 $$\nsleep 5" % seen
        app = TestModeApp(app_path=fake_app(self.tmp.name, body), settings_dir=self.tmp.name, startup_timeout=5, **options)
        with self.assertRaises(OSError):
            app.start()
        app.stop()
        with open(seen) as f:
            return f.read().split()

    def test_the_app_is_told_which_process_launched_it(self):
        words = self.launched_words()
        self.assertEqual(words[words.index("--automation-parent") + 1], str(os.getpid()))

    def test_the_app_is_hidden_unless_visible_is_asked(self):
        self.assertNotIn("--automation-visible", self.launched_words())
        self.assertIn("--automation-visible", self.launched_words(visible=True))

    def test_a_hidden_app_is_never_activated(self):
        app = TestModeApp(app_path="unused", settings_dir=self.tmp.name)
        app.pid = 1
        fake_appkit = types.ModuleType("AppKit")
        fake_appkit.NSRunningApplication = unittest.mock.MagicMock()
        with unittest.mock.patch.dict(sys.modules, {"AppKit": fake_appkit}):
            app.activate()
            fake_appkit.NSRunningApplication.runningApplicationWithProcessIdentifier_.assert_not_called()
            app.visible = True
            app.activate()
            fake_appkit.NSRunningApplication.runningApplicationWithProcessIdentifier_.assert_called_once_with(1)

    def test_the_startup_timeout_holds_when_the_app_prints_nothing(self):
        body = "# AGENTSYNTH_AUTOMATION_PORT\nsleep 30"
        app = TestModeApp(app_path=fake_app(self.tmp.name, body), settings_dir=self.tmp.name, startup_timeout=1)
        started = time.time()
        with self.assertRaisesRegex(TestModeError, "did not announce"):
            app.start()
        self.assertLess(time.time() - started, 20, "the old readline loop waited for the app forever")

    def stopped(self, body, connected=True):
        """A TestModeApp as start() leaves it (no socket server: ports may be closed to tests), running `body`."""
        app = TestModeApp(app_path="unused", settings_dir=self.tmp.name)
        app.process = subprocess.Popen(["/bin/sh", "-c", body], stdout=subprocess.DEVNULL)
        if connected:
            app._sock = unittest.mock.MagicMock()
            app.call = unittest.mock.MagicMock()
        return app

    # Regression test for FRO2796: a scenario passed although the app crashed on quit
    def test_stop_reports_an_app_that_ends_on_a_signal_or_an_error_code_once(self):
        for body, how in (("kill -SEGV $$", "SIGSEGV"), ("kill -ABRT $$", "SIGABRT"), ("exit 3", "exit code 3")):
            app = self.stopped(body)
            with self.assertRaisesRegex(TestModeError, how):
                app.stop()
            app.stop()

    def test_stop_accepts_a_clean_exit_and_an_app_that_never_connected(self):
        self.stopped("exit 0").stop()
        self.stopped("kill -KILL $$", connected=False).stop()

    def test_stop_does_not_call_its_own_terminate_a_crash(self):
        app = self.stopped("exec sleep 30")
        real_wait, waits = app.process.wait, []

        def wait(timeout=None):
            waits.append(timeout)
            if len(waits) == 1:
                raise subprocess.TimeoutExpired("app", timeout)
            return real_wait(timeout)

        app.process.wait = wait
        app.stop()
        self.assertEqual(app.process.returncode, -signal.SIGTERM)


if __name__ == "__main__":
    unittest.main()
