import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools" / "perf"))

import engine_stats  # noqa: E402


def line(frames, intervals, elapsed_ns, fps, max_ms):
    return (
        f"GLES_STATS: frames={frames} intervals={intervals} "
        f"elapsed_ns={elapsed_ns} render_fps={fps:.3f} max_frame_ms={max_ms:.3f}"
    )


class EngineStatsTests(unittest.TestCase):
    def test_parse_valid_window(self):
        text = line(601, 600, 5000000000, 120.0, 9.5) + "\n"
        windows, invalid = engine_stats.parse_stats_text(text)
        self.assertEqual(invalid, 0)
        self.assertEqual(len(windows), 1)
        self.assertEqual(windows[0]["intervals"], 600)
        self.assertAlmostEqual(windows[0]["computed_fps"], 120.0)

    def test_aggregate_unequal_windows_is_80_not_90(self):
        text = "\n".join(
            [
                line(601, 600, 5000000000, 120.0, 9.5),
                line(601, 600, 10000000000, 60.0, 18.0),
            ]
        ) + "\n"
        windows, invalid = engine_stats.parse_stats_text(text)
        self.assertEqual(invalid, 0)
        stats = engine_stats.aggregate_windows(windows)
        self.assertEqual(stats["windows"], 2)
        self.assertEqual(stats["intervals"], 1200)
        self.assertEqual(stats["frames"], 1202)
        self.assertAlmostEqual(stats["covered_seconds"], 15.0)
        self.assertAlmostEqual(stats["aggregate_fps"], 80.0)
        self.assertAlmostEqual(stats["max_frame_ms"], 18.0)

    def test_frames_minus_one_must_equal_intervals(self):
        text = line(601, 599, 5000000000, 120.0, 9.5) + "\n"
        windows, invalid = engine_stats.parse_stats_text(text)
        self.assertEqual(windows, [])
        self.assertEqual(invalid, 1)

    def test_reported_fps_mismatch_is_invalid(self):
        text = line(601, 600, 5000000000, 119.999, 9.5) + "\n"
        windows, invalid = engine_stats.parse_stats_text(text)
        self.assertEqual(windows, [])
        self.assertEqual(invalid, 1)

    def test_invalid_and_missing_data_do_not_pass(self):
        with tempfile.TemporaryDirectory() as directory:
            bad = Path(directory) / "bad.txt"
            bad.write_text("garbage\n", encoding="utf-8")
            stdout = io.StringIO()
            stderr = io.StringIO()
            with contextlib.redirect_stdout(stdout):
                with contextlib.redirect_stderr(stderr):
                    self.assertEqual(engine_stats.main([str(bad)]), 2)

            empty = Path(directory) / "empty.txt"
            empty.write_text("", encoding="utf-8")
            stdout = io.StringIO()
            stderr = io.StringIO()
            with contextlib.redirect_stdout(stdout):
                with contextlib.redirect_stderr(stderr):
                    self.assertEqual(engine_stats.main([str(empty)]), 1)

    def test_cli_reports_aggregate(self):
        text = "\n".join(
            [
                line(601, 600, 5000000000, 120.0, 9.5),
                line(601, 600, 10000000000, 60.0, 18.0),
            ]
        ) + "\n"
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "stats.txt"
            path.write_text(text, encoding="utf-8")
            stdout = io.StringIO()
            stderr = io.StringIO()
            with contextlib.redirect_stdout(stdout):
                with contextlib.redirect_stderr(stderr):
                    result = engine_stats.main([str(path)])
        self.assertEqual(result, 0)
        output = stdout.getvalue()
        self.assertIn("Windows: 2", output)
        self.assertIn("Covered duration: 15.000000 s", output)
        self.assertIn("Aggregate render FPS: 80.000", output)
        self.assertIn("Max frame time: 18.000 ms", output)
        self.assertIn("Validation: OK", output)


if __name__ == "__main__":
    unittest.main()
