#!/usr/bin/env python3
"""Offline analyzer for saved `adb shell dumpsys SurfaceFlinger --latency` output."""

from __future__ import annotations

import argparse
import json
import math
import statistics
import sys
from collections import Counter, OrderedDict
from pathlib import Path
from typing import Iterable, List, Optional, Sequence, Tuple

INT64_MAX = 9223372036854775807


def parse_latency_text(text: str) -> Tuple[Optional[int], List[Tuple[int, int, int]]]:
    """Parse one dumpsys latency capture.

    The first standalone integer is the display refresh period in ns.  Every
    following row must contain at least three integer timestamps; the second
    column is the actual presentation time used for frame statistics.
    """
    refresh_period = None
    frames: List[Tuple[int, int, int]] = []
    for raw_line in text.splitlines():
        line = raw_line.strip()
        if not line:
            continue
        parts = line.split()
        if len(parts) == 1:
            try:
                refresh_period = int(parts[0])
            except ValueError:
                continue
            continue
        if len(parts) < 3:
            continue
        try:
            a = int(parts[0])
            b = int(parts[1])
            c = int(parts[2])
        except ValueError:
            continue
        frames.append((a, b, c))
    return refresh_period, frames


def load_captures(paths: Iterable[str]) -> List[Tuple[Optional[int], List[Tuple[int, int, int]]]]:
    captures = []
    for path in paths:
        with open(path, "r", encoding="utf-8", errors="replace") as handle:
            captures.append(parse_latency_text(handle.read()))
    return captures


def merge_samples(
    captures: Sequence[Tuple[Optional[int], Sequence[Tuple[int, int, int]]]]
) -> Tuple[List[int], List[Tuple[int, int, int]], int, int]:
    """Merge ring-buffer captures and remove duplicate presented frames.

    Deduplication is by the actual presentation timestamp (second column).
    Zero and pending (INT64_MAX) presentation timestamps are ignored.
    """
    periods: List[int] = []
    unique: "OrderedDict[int, Tuple[int, int, int]]" = OrderedDict()
    duplicates = 0
    skipped_invalid = 0

    for period, frames in captures:
        if period is not None:
            periods.append(period)
        for frame in frames:
            _submitted, actual, _completed = frame
            if actual <= 0 or actual == INT64_MAX:
                skipped_invalid += 1
                continue
            if actual in unique:
                duplicates += 1
                continue
            unique[actual] = frame

    merged = sorted(unique.values(), key=lambda item: item[1])
    return periods, merged, duplicates, skipped_invalid


def choose_target_period(periods: Sequence[int], override: Optional[int] = None) -> Optional[int]:
    if override is not None:
        return override
    if not periods:
        return None
    return Counter(periods).most_common(1)[0][0]


def percentile(values: Sequence[float], percent: float) -> float:
    if not values:
        return 0.0
    data = sorted(values)
    if len(data) == 1:
        return float(data[0])
    rank = (percent / 100.0) * (len(data) - 1)
    lower = math.floor(rank)
    upper = math.ceil(rank)
    if lower == upper:
        return float(data[lower])
    fraction = rank - lower
    return float(data[lower] + (data[upper] - data[lower]) * fraction)


def compute_stats(
    frames: Sequence[Tuple[int, int, int]],
    target_period_ns: int,
    tolerance_ms: float = 1.0,
) -> dict:
    actuals = [frame[1] for frame in frames]
    if len(actuals) < 2:
        raise ValueError("at least two presented frames are required")
    elapsed_ns = actuals[-1] - actuals[0]
    if elapsed_ns <= 0:
        raise ValueError("presented timestamps must span a positive interval")

    intervals_ns = [actuals[index + 1] - actuals[index] for index in range(len(actuals) - 1)]
    intervals_ms = [value / 1_000_000.0 for value in intervals_ns]
    tolerance_ns = int(round(tolerance_ms * 1_000_000.0))
    long_threshold_ns = target_period_ns + tolerance_ns

    long_gaps = [value for value in intervals_ns if value > long_threshold_ns]
    dropped_estimates = []
    for value in intervals_ns:
        if value > long_threshold_ns:
            dropped_estimates.append(max(0, int(round(value / target_period_ns)) - 1))
        else:
            dropped_estimates.append(0)

    return {
        "presented_count": len(actuals),
        "duration_seconds": elapsed_ns / 1_000_000_000.0,
        "presented_fps": (len(actuals) - 1) / (elapsed_ns / 1_000_000_000.0),
        "median_frame_time_ms": percentile(intervals_ms, 50.0),
        "p95_frame_time_ms": percentile(intervals_ms, 95.0),
        "p99_frame_time_ms": percentile(intervals_ms, 99.0),
        "target_period_ns": target_period_ns,
        "target_period_ms": target_period_ns / 1_000_000.0,
        "target_hz": 1_000_000_000.0 / target_period_ns,
        "tolerance_ms": tolerance_ms,
        "long_interval_count": len(long_gaps),
        "estimated_dropped_frames": sum(dropped_estimates),
        "max_gap_ms": max(intervals_ms),
        "interval_count": len(intervals_ms),
    }


def format_report(stats: dict, duplicates: int = 0, skipped_invalid: int = 0) -> str:
    lines = [
        "SurfaceFlinger latency summary",
        f"Unique presented frames: {stats['presented_count']}",
        f"Duplicate presented samples removed: {duplicates}",
        f"Invalid or pending samples skipped: {skipped_invalid}",
        f"Duration: {stats['duration_seconds']:.6f} s",
        f"Presented FPS: {stats['presented_fps']:.3f}",
        f"Median frame time: {stats['median_frame_time_ms']:.3f} ms",
        f"p95 frame time: {stats['p95_frame_time_ms']:.3f} ms",
        f"p99 frame time: {stats['p99_frame_time_ms']:.3f} ms",
        f"Target period: {stats['target_period_ms']:.3f} ms ({stats['target_hz']:.3f} Hz)",
        f"Long intervals: {stats['long_interval_count']}",
        f"Estimated dropped frames: {stats['estimated_dropped_frames']}",
        f"Max gap: {stats['max_gap_ms']:.3f} ms",
        "Limitations:",
        "- Presented timestamps describe SurfaceFlinger presentation, not app render time or game logic.",
        "- SurfaceFlinger keeps a small ring buffer; repeated captures overlap and must be merged.",
        "- A short or synthetic capture cannot establish stable 60/120 FPS behaviour.",
        "- Dropped-frame counts are heuristic estimates based on the target period and tolerance.",
    ]
    return "\n".join(lines) + "\n"


def parse_args(argv: Optional[Sequence[str]] = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Analyze saved SurfaceFlinger --latency captures offline."
    )
    parser.add_argument("files", nargs="*", help="saved dumpsys captures; stdin is used when omitted")
    parser.add_argument("--target-fps", type=float, default=None, help="target frame rate used to derive the target period")
    parser.add_argument("--target-period-ns", type=int, default=None, help="target frame period in nanoseconds")
    parser.add_argument("--tolerance-ms", type=float, default=1.0, help="tolerance added to the target period for long-gap detection")
    parser.add_argument("--json", action="store_true", help="print machine-readable JSON instead of the text report")
    return parser.parse_args(argv)


def main(argv: Optional[Sequence[str]] = None) -> int:
    args = parse_args(argv)

    if args.files:
        captures = load_captures(args.files)
    else:
        captures = [parse_latency_text(sys.stdin.read())]

    periods, frames, duplicates, skipped_invalid = merge_samples(captures)
    target_period = args.target_period_ns
    if target_period is None and args.target_fps is not None:
        target_period = int(round(1_000_000_000.0 / args.target_fps))
    if target_period is None:
        target_period = choose_target_period(periods)

    if target_period is None or target_period <= 0:
        print("error: target period is required or must be present in the capture", file=sys.stderr)
        return 1
    if len(set(periods)) > 1:
        print(f"warning: conflicting refresh periods {sorted(set(periods))}; using {target_period}", file=sys.stderr)

    try:
        stats = compute_stats(frames, target_period, args.tolerance_ms)
    except ValueError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    if args.json:
        payload = dict(stats)
        payload["duplicate_samples_removed"] = duplicates
        payload["invalid_or_pending_samples_skipped"] = skipped_invalid
        print(json.dumps(payload, indent=2, sort_keys=True))
    else:
        print(format_report(stats, duplicates, skipped_invalid), end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
