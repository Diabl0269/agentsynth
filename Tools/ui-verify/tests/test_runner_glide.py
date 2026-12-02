"""Unit tests for runner_glide.py: a glide filmed under `slow_motion` must land inside its frames. Fake app, no Agent
Synth."""

import os
import sys
import tempfile
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)
import recording  # noqa: E402
import run  # noqa: E402
import runner_glide  # noqa: E402
from test_run import ShotLoggingApp  # noqa: E402


class GlideLandedTests(unittest.TestCase):
    def run_scenario(self, text, out):
        app = ShotLoggingApp({})
        return run.Runner(None, out, run.parse_scenario(text, "demo"), app_factory=lambda *a, **k: app).run()

    def glide_with(self, distinct, steps):
        with tempfile.TemporaryDirectory() as out, mock.patch.object(recording.Recorder, "distinct_frames", return_value=distinct):
            return self.run_scenario("record: true\nsteps:\n" + steps, out)

    def slowed_glide_with(self, left, whole, slowed=True):
        """A glide after `slow_motion`, whose last frame still differs from the landed state on `left` of the pixels (the
        whole glide moving `whole` of them)."""
        steps = ("  - slow_motion: {factor: %d}\n" % (8 if slowed else 1)
                 + "  - glide: {name: g, frames: 6, do: {key: {keys: cmd+z}}}\n")
        fractions = iter([left, whole])
        with mock.patch.object(recording.Recorder, "changed_fraction", side_effect=lambda *a, **k: next(fractions)), \
                mock.patch.object(runner_glide.time, "sleep"):
            return self.glide_with(6, steps)

    def test_a_slowed_glide_that_ends_mid_motion_fails_naming_the_fix(self):
        ok, message = self.slowed_glide_with(left=0.34, whole=0.39)
        self.assertFalse(ok)
        self.assertIn("glide g ended mid-motion", message)
        self.assertIn("lower the slow_motion factor or raise `frames`", message)

    def test_a_slowed_glide_that_landed_or_only_has_a_caption_changing_beside_it_passes(self):
        self.assertTrue(self.slowed_glide_with(left=0.0, whole=0.39)[0])  # the last frame is the landed state
        self.assertTrue(self.slowed_glide_with(left=0.049, whole=0.5)[0])  # a text elsewhere in the crop: a small share
        self.assertTrue(self.slowed_glide_with(left=0.004, whole=0.01)[0])  # under the floor: noise, not motion

    def test_a_glide_at_real_time_is_not_asked_whether_it_landed(self):
        self.assertTrue(self.slowed_glide_with(left=0.9, whole=0.9, slowed=False)[0])

    def test_changed_fraction_counts_the_pixels_that_differ_clearly_inside_the_crop(self):
        if recording.find_ffmpeg() is None:
            self.skipTest("no ffmpeg")
        try:
            import numpy  # noqa: F401
        except ImportError:
            self.skipTest("no numpy")
        with tempfile.TemporaryDirectory() as d:
            paths = []
            for index, colours in enumerate(((0, 0), (0, 255))):  # left half, right half
                path = os.path.join(d, "f%d.ppm" % index)
                with open(path, "wb") as handle:
                    handle.write(b"P6\n4 2\n255\n")
                    for _ in range(2):
                        handle.write(bytes([colours[0]] * 6 + [colours[1]] * 6))
                paths.append(path)
            recorder = recording.Recorder(d)
            self.assertEqual(recorder.changed_fraction(paths[0], paths[1]), 0.5)
            self.assertEqual(recorder.changed_fraction(paths[0], paths[1], {"x": 0, "y": 0, "w": 2, "h": 2}), 0.0)
            self.assertEqual(recorder.changed_fraction(paths[0], paths[0]), 0.0)


class MarkAfterGlideTests(unittest.TestCase):
    CROP = {"x": 230, "y": 410, "w": 170, "h": 100}
    STEPS = ("record: true\nsteps:\n  - wait: {}\n  - glide: {name: g, frames: 6, crop: {x: 230, y: 410, w: 170, h: 100}, "
             "%s do: {key: {keys: cmd+z}}}\n  - wait: {}\n  - mark: {check: 1, name: m%s}\n")

    def run_it(self, hashes, instant="", mark_extra="", distinct=6):
        app = ShotLoggingApp({})
        text = self.STEPS % (instant, mark_extra)
        with tempfile.TemporaryDirectory() as out, \
                mock.patch.object(recording.Recorder, "distinct_frames", return_value=distinct), \
                mock.patch.object(recording.Recorder, "frame_hashes", return_value=hashes), \
                mock.patch.object(recording.Recorder, "write_video", return_value=(False, "no")):
            runner = run.Runner(None, out, run.parse_scenario(text, "demo"), app_factory=lambda *a, **k: app)
            ok, message = runner.run()
        return runner, ok, message

    def test_a_mark_after_a_glide_starts_its_clip_at_the_glides_first_frame_cropped_to_it(self):
        runner, ok, message = self.run_it(list("abcdefg"))
        self.assertTrue(ok, message)
        recorder, mark = runner.recorder, runner.marks[0]
        glide_start = recorder.timeline[len(recorder.frames) - 1 - 1 - 6]  # six glide frames, the wait's frame, then the mark frame
        self.assertAlmostEqual(mark["start"] - mark["before_s"], glide_start - recording.MARK_GLIDE_LEAD_SECONDS, places=3)
        self.assertEqual((mark["crop"], mark["anchored"]), (self.CROP, True))

    def test_a_mark_with_no_glide_or_with_its_own_before_s_keeps_the_old_window(self):
        runner, ok, _ = self.run_it(list("abcdefg"), mark_extra=", before_s: 9")
        self.assertTrue(ok)
        self.assertEqual((runner.marks[0]["before_s"], runner.marks[0]["crop"], runner.marks[0]["anchored"]), (9, None, False))
        app = ShotLoggingApp({})
        with tempfile.TemporaryDirectory() as out:
            runner = run.Runner(None, out, run.parse_scenario(
                "record: true\nsteps:\n  - wait: {}\n  - mark: {check: 1, name: m}\n", "demo"), app_factory=lambda *a, **k: app)
            self.assertTrue(runner.run()[0])
        self.assertEqual((runner.marks[0]["before_s"], runner.marks[0]["crop"], runner.marks[0]["anchored"]), (None, None, False))

    def test_a_mark_whose_clip_holds_fewer_than_three_in_between_frames_in_the_crop_fails(self):
        _, ok, message = self.run_it(["a", "b", "c", "d", "d", "d"])  # before a, landed d: b and c between
        self.assertFalse(ok)
        self.assertIn("mark m: its clip shows glide g with only 2 distinct in-between frames", message)
        self.assertTrue(self.run_it(["a", "b", "c", "d", "e", "e"])[1])  # b, c, d between: enough
        self.assertFalse(self.run_it(["a", "a", "a", "z"])[1])  # nothing moved in the crop

    def test_an_instant_glide_and_a_machine_with_no_ffmpeg_give_no_verdict(self):
        self.assertTrue(self.run_it(["a", "a", "a"], instant='instant: "settles in place",')[1])
        self.assertTrue(self.run_it(None)[1])


class ClipCutTests(unittest.TestCase):
    def recorder(self):
        recorder = recording.Recorder("unused")
        recorder.frames = [("f", 0.1)] * 100  # 9.9 s and the last frame's hold
        return recorder

    def test_an_anchored_clip_runs_from_the_glide_to_the_end_of_the_marks_hold_with_no_minimum_or_cap(self):
        recorder = self.recorder()
        self.assertEqual(recorder.clip_window(8.0, before_s=7.0, anchored=True), (1.0, 7.0 + recording.MARK_HOLD_SECONDS))
        start, length = recorder.clip_window(3.0, before_s=1.0, anchored=True)  # one second long, not stretched to four
        self.assertEqual((start, round(length, 3)), (2.0, 2.5))
        self.assertEqual(recorder.clip_window(3.0, before_s=1.0)[1], 4.0)  # a plain before_s keeps the four second floor

    def test_the_clip_filter_crops_and_scales_a_small_region_to_at_least_720_px(self):
        recorder = self.recorder()
        self.assertEqual(recorder.clip_filter({"x": 230, "y": 410, "w": 170, "h": 100}),
                         "crop=170:100:230:410,scale=720:424:flags=lanczos")
        self.assertEqual(recorder.clip_filter({"x": 0, "y": 0, "w": 1000, "h": 400}),
                         "crop=1000:400:0:0,scale=1000:400:flags=lanczos")  # already large: not shrunk

    def test_cut_clip_passes_the_crop_filter_to_ffmpeg_only_when_given_one(self):
        recorder = self.recorder()
        done = mock.Mock(returncode=0, stderr="")
        with mock.patch.object(recording.subprocess, "run", return_value=done) as runner:
            recorder.cut_clip("v.mp4", 8.0, "c.mp4", ffmpeg="ffmpeg", before_s=7.0, crop={"x": 1, "y": 2, "w": 170, "h": 100},
                              anchored=True)
            command = runner.call_args[0][0]
            self.assertEqual(command[command.index("-vf") + 1], "crop=170:100:1:2,scale=720:424:flags=lanczos")
            self.assertEqual(command[command.index("-ss") + 1], "1.000")
            recorder.cut_clip("v.mp4", 8.0, "c.mp4", ffmpeg="ffmpeg")
            self.assertNotIn("-vf", runner.call_args[0][0])



class WatchBlindTests(unittest.TestCase):
    """A pop after a glide is ignored only when the glide's own frames move inside the region that popped."""

    REPLY = {"framesSeen": 1, "regionX": 240, "regionY": 298, "regionW": 280, "regionH": 560}

    def verdict(self, distinct, framesSeen=1, target=None):
        recorder = mock.Mock(target=target or dict(recording.DEFAULT_TARGET))
        recorder.distinct_frames.return_value = distinct
        runner = mock.Mock(glide_frames=["a", "b"], recorder=recorder)
        return runner_glide.watch_was_blind(runner, dict(self.REPLY, framesSeen=framesSeen)), recorder

    def test_motion_inside_the_popped_region_means_the_watch_was_blind(self):
        blind, recorder = self.verdict(3)
        self.assertTrue(blind)
        recorder.distinct_frames.assert_called_once_with(["a", "b"], crop={"x": 240, "y": 298, "w": 280, "h": 560})

    def test_a_pop_stays_a_pop_without_that_proof(self):
        self.assertFalse(self.verdict(2)[0])  # the region jumped: only before and after
        self.assertFalse(self.verdict(None)[0])  # no ffmpeg, no verdict
        self.assertFalse(self.verdict(9, framesSeen=3)[0])  # the watch saw enough frames to judge
        self.assertFalse(self.verdict(9, target={"id": "card:LFO", "scale": 2})[0])  # frames are not the window

if __name__ == "__main__":
    unittest.main()
