import contextlib
import io
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools" / "perf"))

import frame_stats  # noqa: E402


def make_dump(period_ns, presented, extra=None):
    lines = [str(period_ns)]
    for timestamp in presented:
        lines.append(f"{timestamp - 1000} {timestamp} {timestamp + 500}")
    for timestamp in (extra or ()):
        lines.append(f"{timestamp - 1000} {timestamp} {timestamp + 500}")
    return "\n".join(lines) + "\n"


class FrameStatsTests(unittest.TestCase):
    def test_parse_60_hz_dump(self):
        period = 16666666
        presented = [i * period for i in range(1, 62)]
        refresh, frames = frame_stats.parse_latency_text(make_dump(period, presented))
        self.assertEqual(refresh, period)
        self.assertEqual(len(frames), 61)
        self.assertEqual(frames[0][1], period)
        self.assertEqual(frames[-1][1], 61 * period)

    def test_merge_overlapping_ring_buffers(self):
        period = 8333333
        first = [i * period for i in range(1, 41)]
        second = [i * period for i in range(31, 71)]
        captures = [
            frame_stats.parse_latency_text(make_dump(period, first)),
            frame_stats.parse_latency_text(make_dump(period, second)),
        ]
        periods, frames, duplicates, skipped = frame_stats.merge_samples(captures)
        self.assertEqual(periods, [period, period])
        self.assertEqual(len(frames), 70)
        self.assertEqual(duplicates, 10)
        self.assertEqual(skipped, 0)

    def test_compute_60_hz(self):
        period = 16666666
        presented = [i * period for i in range(1, 62)]
        _, frames, _, _ = frame_stats.merge_samples([frame_stats.parse_latency_text(make_dump(period, presented))])
        stats = frame_stats.compute_stats(frames, period)
        self.assertEqual(stats["presented_count"], 61)
        self.assertAlmostEqual(stats["presented_fps"], 60.0, delta=0.01)
        self.assertAlmostEqual(stats["median_frame_time_ms"], 16.666666, places=3)
        self.assertAlmostEqual(stats["p95_frame_time_ms"], 16.666666, places=3)
        self.assertAlmostEqual(stats["p99_frame_time_ms"], 16.666666, places=3)
        self.assertEqual(stats["long_interval_count"], 0)
        self.assertEqual(stats["estimated_dropped_frames"], 0)

    def test_compute_120_hz(self):
        period = 8333333
        presented = [i * period for i in range(1, 122)]
        _, frames, _, _ = frame_stats.merge_samples([frame_stats.parse_latency_text(make_dump(period, presented))])
        stats = frame_stats.compute_stats(frames, period)
        self.assertEqual(stats["presented_count"], 121)
        self.assertAlmostEqual(stats["presented_fps"], 120.0, delta=0.02)
        self.assertAlmostEqual(stats["median_frame_time_ms"], 8.333333, places=3)
        self.assertEqual(stats["long_interval_count"], 0)

    def test_periodic_drops_are_retained(self):
        period = 16666666
        presented = [i * period for i in range(1, 62) if i % 5 != 0]
        _, frames, _, _ = frame_stats.merge_samples([frame_stats.parse_latency_text(make_dump(period, presented))])
        stats = frame_stats.compute_stats(frames, period)
        self.assertGreater(stats["long_interval_count"], 0)
        self.assertGreater(stats["estimated_dropped_frames"], 0)
        self.assertGreater(stats["max_gap_ms"], 1.5 * period / 1_000_000.0)

    def test_pending_and_zero_samples_are_skipped(self):
        period = 16666666
        text = "\n".join(
            [
                str(period),
                "-1000 0 500",
                "1000 16666666 16667666",
                f"2000 {frame_stats.INT64_MAX} 2001",
            ]
        ) + "\n"
        refresh, frames = frame_stats.parse_latency_text(text)
        periods, merged, duplicates, skipped = frame_stats.merge_samples([(refresh, frames)])
        self.assertEqual(skipped, 2)
        self.assertEqual(len(merged), 1)
        self.assertEqual(merged[0][1], 16666666)

    def test_empty_and_garbage_input(self):
        refresh, frames = frame_stats.parse_latency_text("")
        self.assertIsNone(refresh)
        self.assertEqual(frames, [])
        refresh, frames = frame_stats.parse_latency_text("not a number\nfoo bar\n")
        self.assertIsNone(refresh)
        self.assertEqual(frames, [])

    def test_cli_empty_file_returns_error(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "empty.txt"
            path.write_text("", encoding="utf-8")
            stdout = io.StringIO()
            stderr = io.StringIO()
            with contextlib.redirect_stdout(stdout):
                with contextlib.redirect_stderr(stderr):
                    self.assertEqual(frame_stats.main([str(path)]), 1)

    def test_cli_period_without_frames_returns_insufficient(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "period-only.txt"
            path.write_text("16666666\nfoo bar\n", encoding="utf-8")
            stdout = io.StringIO()
            stderr = io.StringIO()
            with contextlib.redirect_stdout(stdout):
                with contextlib.redirect_stderr(stderr):
                    self.assertEqual(frame_stats.main([str(path)]), 2)

    def test_cli_reports_synthetic_capture(self):
        period = 16666666
        presented = [i * period for i in range(1, 62)]
        content = make_dump(period, presented)
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "capture.txt"
            path.write_text(content, encoding="utf-8")
            stdout = io.StringIO()
            stderr = io.StringIO()
            with contextlib.redirect_stdout(stdout):
                with contextlib.redirect_stderr(stderr):
                    result = frame_stats.main([str(path)])
        self.assertEqual(result, 0)
        output = stdout.getvalue()
        self.assertIn("Unique presented frames: 61", output)
        self.assertIn("Presented FPS: 60.0", output)
        self.assertIn("Median frame time: 16.667 ms", output)
        self.assertIn("Estimated dropped frames: 0", output)


if __name__ == "__main__":
    unittest.main()
