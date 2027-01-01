#!/usr/bin/env python3
"""Offline validator for filtered GLES_STATS lines from the native renderer."""

from __future__ import annotations

import argparse
import json
import math
import re
import sys
from typing import Iterable, List, Optional, Sequence, Tuple

STATS_RE = re.compile(
    r"GLES_STATS:\s*"
    r"frames=(\d+)\s+"
    r"intervals=(\d+)\s+"
    r"elapsed_ns=(\d+)\s+"
    r"render_fps=(\S+)\s+"
    r"max_frame_ms=(\S+)"
)


def _finite(value: float) -> bool:
    return math.isfinite(value)


def parse_stats_line(line: str) -> Optional[dict]:
    match = STATS_RE.search(line)
    if match is None:
        return None
    try:
        frames = int(match.group(1))
        intervals = int(match.group(2))
        elapsed_ns = int(match.group(3))
        reported_fps = float(match.group(4))
        max_frame_ms = float(match.group(5))
    except ValueError:
        return None

    if frames < 2 or intervals < 1:
        return None
    if frames - 1 != intervals:
        return None
    if elapsed_ns <= 0 or intervals <= 0:
        return None
    if not _finite(reported_fps) or reported_fps <= 0.0 or reported_fps > 100000.0:
        return None
    if not _finite(max_frame_ms) or max_frame_ms < 0.0:
        return None
    if max_frame_ms * 1_000_000.0 > elapsed_ns:
        return None

    computed_fps = intervals * 1_000_000_000.0 / elapsed_ns
    if abs(reported_fps - computed_fps) > 0.0005:
        return None
    return {
        "frames": frames,
        "intervals": intervals,
        "elapsed_ns": elapsed_ns,
        "reported_fps": reported_fps,
        "computed_fps": computed_fps,
        "max_frame_ms": max_frame_ms,
    }


def parse_stats_text(text: str) -> Tuple[List[dict], int]:
    windows: List[dict] = []
    invalid = 0
    for raw_line in text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue
        if "GLES_STATS" not in line:
            invalid += 1
            continue
        window = parse_stats_line(line)
        if window is None:
            invalid += 1
        else:
            windows.append(window)
    return windows, invalid


def load_captures(paths: Iterable[str]) -> Tuple[List[dict], int]:
    windows: List[dict] = []
    invalid = 0
    for path in paths:
        with open(path, "r", encoding="utf-8", errors="replace") as handle:
            parsed_windows, parsed_invalid = parse_stats_text(handle.read())
        windows.extend(parsed_windows)
        invalid += parsed_invalid
    return windows, invalid


def aggregate_windows(windows: Sequence[dict]) -> dict:
    if not windows:
        raise ValueError("at least one valid GLES_STATS window is required")
    total_intervals = sum(window["intervals"] for window in windows)
    total_elapsed_ns = sum(window["elapsed_ns"] for window in windows)
    if total_intervals <= 0 or total_elapsed_ns <= 0:
        raise ValueError("intervals and elapsed time must be positive")
    reported_values = [window["reported_fps"] for window in windows]
    return {
        "windows": len(windows),
        "intervals": total_intervals,
        "frames": sum(window["frames"] for window in windows),
        "covered_seconds": total_elapsed_ns / 1_000_000_000.0,
        "aggregate_fps": total_intervals * 1_000_000_000.0 / total_elapsed_ns,
        "reported_fps_min": min(reported_values),
        "reported_fps_max": max(reported_values),
        "max_frame_ms": max(window["max_frame_ms"] for window in windows),
    }


def format_report(stats: dict, invalid: int = 0) -> str:
    lines = [
        "GLES render stats summary",
        f"Windows: {stats['windows']}",
        f"Intervals: {stats['intervals']}",
        f"Frames: {stats['frames']}",
        f"Covered duration: {stats['covered_seconds']:.6f} s",
        f"Aggregate render FPS: {stats['aggregate_fps']:.3f}",
        f"Reported window FPS range: {stats['reported_fps_min']:.3f}-{stats['reported_fps_max']:.3f}",
        f"Max frame time: {stats['max_frame_ms']:.3f} ms",
        f"Invalid lines: {invalid}",
        "Validation: OK",
        "Limitations:",
        "- Covered windows exclude pauses and a final partial window.",
        "- Debug renderer callbacks and presented frames are different metrics.",
        "- This is diagnostic data for a demo scene, not proof of game speed.",
    ]
    return "\n".join(lines) + "\n"


def parse_args(argv: Optional[Sequence[str]] = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Validate filtered GLES_STATS lines offline.")
    parser.add_argument("files", nargs="*", help="filtered GLES_STATS captures; stdin is used when omitted")
    parser.add_argument("--json", action="store_true", help="print machine-readable JSON")
    return parser.parse_args(argv)


def main(argv: Optional[Sequence[str]] = None) -> int:
    args = parse_args(argv)
    if args.files:
        windows, invalid = load_captures(args.files)
    else:
        windows, invalid = parse_stats_text(sys.stdin.read())

    if invalid:
        print(f"error: {invalid} invalid GLES_STATS line(s)", file=sys.stderr)
        return 2
    try:
        stats = aggregate_windows(windows)
    except ValueError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1

    if args.json:
        payload = dict(stats)
        payload["invalid_lines"] = invalid
        print(json.dumps(payload, indent=2, sort_keys=True))
    else:
        print(format_report(stats, invalid), end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
