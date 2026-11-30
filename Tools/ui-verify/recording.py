"""Turns a scenario run into a silent MP4: screen frames through the test-mode protocol, joined by ffmpeg.

Frames come from the app's own `screenshot` command (id `screen`: the main window with every other window of the app,
such as a menu, a call-out or the shape editor window, and the pointer), so recording needs no Screen Recording
permission and works while the window is hidden. A recorded `click` is preceded by a short pointer approach (four
`hover` frames at DRAG_HOLD_SECONDS, see Runner._recorded_approach), so a proof clip of a static state holds distinct
frames. The protocol answers one command at a time, so a recorded drag is sent as its press, moves and
release with a frame after each move (see Runner._recorded_drag), and plays back at DRAG_HOLD_SECONDS per frame.
"""

import os
import shutil
import subprocess

from agentsynth_testmode import TestModeError

STEP_HOLD_SECONDS = 0.8
DRAG_HOLD_SECONDS = 0.1  # ten frames a second
GLIDE_HOLD_SECONDS = 0.1  # the frames of a `glide` step play back at ten a second too
GLIDE_DEFAULT_FRAMES = 12
GLIDE_LANDED_PIXEL_GAP = 48  # a pixel differs clearly when its channel sum moves by more than this
GLIDE_LANDED_MIN_CHANGED = 0.005  # a slowed glide ends mid-motion when its last frame still differs from the landed state ...
GLIDE_LANDED_MAX_SHARE = 0.3  # ... on more than this share of the pixels the whole glide moved (and over the minimum)
GLIDE_STRIP_COLUMNS = 4
GLIDE_STRIP_CROP_COLUMNS = 2
GLIDE_STRIP_FRAME_WIDTH = 640  # per tile in a four-column strip; the same width in all across a cropped one
LAST_FRAME_HOLD_SECONDS = 1.5
MARK_LEAD_SECONDS = 2.5  # a proof clip starts this long before its mark frame ...
MARK_TAIL_SECONDS = 3.0  # ... and ends this long after it
MARK_MIN_SECONDS = 4.0
MARK_MAX_SECONDS = 6.0
MARK_HOLD_SECONDS = 1.5
MARK_GLIDE_LEAD_SECONDS = 0.3  # a clip anchored on a glide starts this long (three frames) before the glide's first frame
MARK_CLIP_LONG_SIDE = 720  # a cropped clip is scaled up to at least this many pixels on its long side
DEFAULT_TARGET = {"id": "screen", "scale": 1}
FFMPEG_FALLBACKS = ("/opt/homebrew/bin/ffmpeg", "/usr/local/bin/ffmpeg")


def find_ffmpeg():
    found = shutil.which("ffmpeg")
    if found:
        return found
    return next((path for path in FFMPEG_FALLBACKS if os.path.isfile(path)), None)


def even(value):
    return value + value % 2  # yuv420p needs even dimensions


class Recorder:
    def __init__(self, frames_dir, target=None):
        self.frames_dir = frames_dir
        self.target = target or dict(DEFAULT_TARGET)  # what a frame shows
        self.frames = []  # [(path, seconds on screen)]
        self.timeline = []  # the second each frame appears at in the video, parallel to `frames`
        self.size = None  # the first frame's; a later frame of another size is fitted inside it

    def frame(self, app, hold=STEP_HOLD_SECONDS, copy_to=None):
        """One frame of the target (the screen by default). A frame that cannot be taken is skipped: the step's own
        result decides pass or fail. Returns the second it starts at in the video, or None when skipped; `copy_to` also
        keeps the frame's image at that path."""
        path = os.path.join(self.frames_dir, "frame-%05d.png" % len(self.frames))
        try:
            reply = app.call("screenshot", id=self.target["id"], scale=self.target["scale"], path=path)
            if copy_to:
                os.makedirs(os.path.dirname(copy_to), exist_ok=True)
                shutil.copyfile(path, copy_to)
        except (TestModeError, OSError):
            return None
        if self.size is None:
            self.size = (even(reply["width"]), even(reply["height"]))
        start = self.duration()
        self.frames.append((path, hold))
        self.timeline.append(start)
        return start

    def duration(self):
        """Seconds the video lasts: every frame's hold, the last one for LAST_FRAME_HOLD_SECONDS."""
        if not self.frames:
            return 0.0
        return sum(hold for _, hold in self.frames[:-1]) + LAST_FRAME_HOLD_SECONDS

    def clip_window(self, mark_start, before_s=None, anchored=False):
        """(start, length) of the clip around a mark frame: 2.5 s before to 3 s after, clamped to the video, at least 4 s
        and at most 6 s when the video allows. With `before_s` the clip starts that long before the mark frame, ends when
        the mark frame's hold does and has no 6 s cap (a walk of several steps). `anchored` (the clip of a glide, `before_s`
        computed from the glide's first frame) also drops the 4 s minimum, so it never runs on past the landed frame."""
        total = self.duration()
        if before_s is not None:
            start = max(0.0, mark_start - before_s)
            end = min(total, mark_start + MARK_HOLD_SECONDS)
            if end - start < MARK_MIN_SECONDS and not anchored:
                end = min(total, start + MARK_MIN_SECONDS)
                start = max(0.0, min(start, end - MARK_MIN_SECONDS))
            return start, end - start
        start = max(0.0, mark_start - MARK_LEAD_SECONDS)
        end = min(total, mark_start + MARK_TAIL_SECONDS)
        if end - start < MARK_MIN_SECONDS:
            end = min(total, start + MARK_MIN_SECONDS)
            start = max(0.0, min(start, end - MARK_MIN_SECONDS))
        return start, min(end - start, MARK_MAX_SECONDS)

    @staticmethod
    def clip_filter(crop):
        """The ffmpeg -vf argument of a cropped clip: the `crop` {x, y, w, h} part of each frame, scaled up (even sizes) to
        at least MARK_CLIP_LONG_SIDE pixels on its long side so a small lane fills the frame."""
        factor = max(1.0, MARK_CLIP_LONG_SIDE / max(crop["w"], crop["h"]))
        width, height = (int(round(crop[side] * factor / 2)) * 2 for side in ("w", "h"))
        return "crop=%d:%d:%d:%d,scale=%d:%d:flags=lanczos" % (crop["w"], crop["h"], crop["x"], crop["y"], width, height)

    def cut_clip(self, video_path, mark_start, clip_path, ffmpeg=None, before_s=None, crop=None, anchored=False):
        """Re-encodes the clip around a mark out of the written video. With `crop` (a glide's {x, y, w, h}) the clip is
        that part of the frame, scaled up, and, `anchored`, starts at the glide (`before_s` set). Returns (ok, message)."""
        ffmpeg = ffmpeg or find_ffmpeg()
        if not ffmpeg:
            return False, "ffmpeg not found; install it to get a clip"
        start, length = self.clip_window(mark_start, before_s, anchored=anchored)
        zoom = ["-vf", self.clip_filter(crop)] if crop else []
        command = [ffmpeg, "-y", "-loglevel", "error", "-ss", "%.3f" % start, "-i", video_path, "-t", "%.3f" % length] + zoom + [
                   "-c:v", "libx264", "-crf", "28", "-pix_fmt", "yuv420p", "-movflags", "+faststart", "-an", clip_path]
        try:
            done = subprocess.run(command, capture_output=True, text=True, timeout=300)
        except (OSError, subprocess.TimeoutExpired) as error:
            return False, "ffmpeg did not finish: %s" % error
        if done.returncode != 0:
            return False, "ffmpeg failed: %s" % done.stderr.strip()
        return True, clip_path

    def distinct_frames(self, paths, crop=None, ffmpeg=None):
        """How many different images the given frames hold inside `crop` {x, y, w, h} (the whole frame when None), by an
        MD5 of each cropped frame's pixels. None when ffmpeg is missing or a frame cannot be read: no verdict."""
        hashes = self.frame_hashes(paths, crop, ffmpeg)
        return None if hashes is None else len(set(hashes))

    def frame_hashes(self, paths, crop=None, ffmpeg=None):
        """The MD5 of each given frame's pixels inside `crop`, in order. None when ffmpeg is missing or a frame cannot be read."""
        ffmpeg = ffmpeg or find_ffmpeg()
        if not ffmpeg:
            return None
        seen = []
        for path in paths:
            command = [ffmpeg, "-loglevel", "error", "-i", path]
            if crop:
                command += ["-vf", "crop=%d:%d:%d:%d" % (crop["w"], crop["h"], crop["x"], crop["y"])]
            command += ["-f", "md5", "-"]
            try:
                done = subprocess.run(command, capture_output=True, text=True, timeout=60)
            except (OSError, subprocess.TimeoutExpired):
                return None
            if done.returncode != 0 or not done.stdout.strip():
                return None
            seen.append(done.stdout.strip())
        return seen

    def changed_fraction(self, path_a, path_b, crop=None, ffmpeg=None):
        """The share of pixels (0 to 1) that differ clearly (a channel sum over 48) between two frames inside `crop`
        {x, y, w, h} (the whole frame when None). None when ffmpeg or numpy is missing or a frame cannot be read."""
        ffmpeg = ffmpeg or find_ffmpeg()
        if not ffmpeg:
            return None
        try:
            import numpy
        except ImportError:
            return None
        pixels = []
        for path in (path_a, path_b):
            command = [ffmpeg, "-nostdin", "-loglevel", "error", "-i", path]
            if crop:
                command += ["-vf", "crop=%d:%d:%d:%d" % (crop["w"], crop["h"], crop["x"], crop["y"])]
            command += ["-f", "rawvideo", "-pix_fmt", "rgb24", "-"]
            try:
                done = subprocess.run(command, capture_output=True, timeout=60, stdin=subprocess.DEVNULL)
            except (OSError, subprocess.TimeoutExpired):
                return None
            if done.returncode != 0 or not done.stdout:
                return None
            pixels.append(numpy.frombuffer(done.stdout, numpy.uint8).astype(numpy.int16))
        if pixels[0].shape != pixels[1].shape:
            return 1.0
        gap = numpy.abs(pixels[0] - pixels[1]).reshape(-1, 3).sum(axis=1)
        return float((gap > GLIDE_LANDED_PIXEL_GAP).mean())

    def write_strip(self, paths, strip_path, crop=None, ffmpeg=None):
        """Tiles the given frames into one PNG, the frame strip across a glide: four to a row, or two to a row of the `crop`
        {x, y, w, h} part of each frame when one is given. Returns (ok, message)."""
        ffmpeg = ffmpeg or find_ffmpeg()
        if not ffmpeg:
            return False, "ffmpeg not found; install it to get a strip"
        os.makedirs(os.path.dirname(strip_path), exist_ok=True)
        list_path = os.path.join(self.frames_dir, "strip-%s.txt" % os.path.basename(strip_path))
        with open(list_path, "w", encoding="utf-8") as handle:
            for path in paths:
                handle.write("file '%s'\nduration 0.1\n" % path)
            handle.write("file '%s'\n" % paths[-1])
        columns = GLIDE_STRIP_CROP_COLUMNS if crop else GLIDE_STRIP_COLUMNS
        rows = -(-len(paths) // columns)
        tile = "scale=%d:-2,tile=%dx%d" % (GLIDE_STRIP_FRAME_WIDTH * GLIDE_STRIP_COLUMNS // columns, columns, rows)
        if crop:
            tile = "crop=%d:%d:%d:%d,%s" % (crop["w"], crop["h"], crop["x"], crop["y"], tile)
        command = [ffmpeg, "-y", "-loglevel", "error", "-f", "concat", "-safe", "0", "-i", list_path, "-vf", tile,
                   "-frames:v", "1", strip_path]
        try:
            done = subprocess.run(command, capture_output=True, text=True, timeout=120)
        except (OSError, subprocess.TimeoutExpired) as error:
            return False, "ffmpeg did not finish: %s" % error
        if done.returncode != 0:
            return False, "ffmpeg failed: %s" % done.stderr.strip()
        return True, strip_path

    def write_video(self, video_path, ffmpeg=None):
        """Returns (ok, message). A scenario with no frames, or a machine with no ffmpeg, gets no video."""
        ffmpeg = ffmpeg or find_ffmpeg()
        if not self.frames:
            return False, "no frames to join"
        if not ffmpeg:
            return False, "ffmpeg not found; install it to get a video"
        list_path = os.path.join(self.frames_dir, "frames.txt")
        with open(list_path, "w", encoding="utf-8") as handle:
            for index, (path, hold) in enumerate(self.frames):
                last = index == len(self.frames) - 1
                handle.write("file '%s'\nduration %.3f\n" % (path, LAST_FRAME_HOLD_SECONDS if last else hold))
            handle.write("file '%s'\n" % self.frames[-1][0])  # the concat demuxer ignores the last duration otherwise
        width, height = self.size
        fit = "scale=%d:%d:force_original_aspect_ratio=decrease,pad=%d:%d:(ow-iw)/2:(oh-ih)/2,format=yuv420p" % (
            width, height, width, height)
        command = [ffmpeg, "-y", "-loglevel", "error", "-f", "concat", "-safe", "0", "-i", list_path, "-vf", fit,
                   "-r", "30", "-c:v", "libx264", "-crf", "28", "-movflags", "+faststart", "-an", video_path]
        try:
            done = subprocess.run(command, capture_output=True, text=True, timeout=300)
        except (OSError, subprocess.TimeoutExpired) as error:
            return False, "ffmpeg did not finish: %s" % error
        if done.returncode != 0:
            return False, "ffmpeg failed: %s" % done.stderr.strip()
        return True, video_path
