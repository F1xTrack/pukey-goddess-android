import json
import os
import subprocess
import sys
from pathlib import Path

from PIL import Image

REPO_ROOT = Path(__file__).resolve().parents[3]
VISUAL_DIR = REPO_ROOT / "tools" / "visual"
sys.path.insert(0, str(VISUAL_DIR))

import compare_frames  # noqa: E402


def make_image(path: Path, color, size=(16, 16)) -> None:
    Image.new("RGB", size, color).save(path)


def test_equal_images(tmp_path):
    a = tmp_path / "a.png"
    b = tmp_path / "b.png"
    make_image(a, (10, 20, 30))
    make_image(b, (10, 20, 30))

    report = compare_frames.compare(a, b)

    assert report["mae_rgb"] == 0.0
    assert report["rmse_rgb"] == 0.0
    assert report["psnr_db"] == "inf"
    assert report["differing_pixels"] == 0
    assert report["differing_fraction"] == 0.0


def test_delta_region_manual(tmp_path):
    size = (16, 16)
    a = tmp_path / "a.png"
    b = tmp_path / "b.png"
    make_image(a, (0, 0, 0), size)
    image_b = Image.new("RGB", size, (0, 0, 0))
    for y in range(2, 6):
        for x in range(2, 6):
            image_b.putpixel((x, y), (100, 0, 0))
    image_b.save(b)

    report = compare_frames.compare(a, b, threshold=8)

    assert abs(report["mae_r"] - 6.25) < 1e-9
    assert abs(report["mae_rgb"] - (6.25 / 3.0)) < 1e-9
    assert abs(report["differing_fraction"] - (16 / 256)) < 1e-9
    assert report["differing_fraction_r"] == 16 / 256
    assert report["differing_fraction_g"] == 0.0


def test_shifted_checkerboard(tmp_path):
    size = (32, 32)
    a = tmp_path / "a.png"
    b = tmp_path / "b.png"
    checker_a = Image.new("RGB", size)
    checker_b = Image.new("RGB", size)
    for y in range(size[1]):
        for x in range(size[0]):
            value = 255 if (x // 4 + y // 4) % 2 == 0 else 0
            checker_a.putpixel((x, y), (value, value, value))
            sx = (x + 1) % size[0]
            sy = y
            svalue = 255 if (sx // 4 + sy // 4) % 2 == 0 else 0
            checker_b.putpixel((x, y), (svalue, svalue, svalue))
    checker_a.save(a)
    checker_b.save(b)

    report = compare_frames.compare(a, b, threshold=8)

    assert report["mae_rgb"] > 0.0
    assert report["differing_fraction"] > 0.1


def test_different_aspect_rejected(tmp_path):
    a = tmp_path / "a.png"
    b = tmp_path / "b.png"
    make_image(a, (1, 2, 3), (16, 16))
    make_image(b, (1, 2, 3), (16, 8))

    try:
        compare_frames.compare(a, b)
    except ValueError:
        pass
    else:
        raise AssertionError("different aspect must be rejected")

    result = subprocess.run(
        [sys.executable, str(VISUAL_DIR / "compare_frames.py"), str(a), str(b)],
        cwd=REPO_ROOT,
        capture_output=True,
        text=True,
    )
    assert result.returncode == 2


def test_invalid_input_rejected(tmp_path):
    b = tmp_path / "b.png"
    make_image(b, (1, 2, 3))

    result = subprocess.run(
        [sys.executable, str(VISUAL_DIR / "compare_frames.py"), str(tmp_path / "missing.png"), str(b)],
        cwd=REPO_ROOT,
        capture_output=True,
        text=True,
    )
    assert result.returncode == 2


def test_diff_map_stays_in_analysis(tmp_path):
    cwd = tmp_path
    analysis_dir = cwd / "analysis"
    analysis_dir.mkdir()
    a = cwd / "a.png"
    b = cwd / "b.png"
    make_image(a, (0, 0, 0))
    make_image(b, (255, 255, 255))

    result = subprocess.run(
        [
            sys.executable,
            str(VISUAL_DIR / "compare_frames.py"),
            str(a),
            str(b),
            "--write-diff",
        ],
        cwd=cwd,
        capture_output=True,
        text=True,
    )
    assert result.returncode == 0
    diff_files = list(analysis_dir.glob("frame_diff_*.png"))
    assert len(diff_files) == 1
    assert not (cwd / "a.png").stat().st_size == 0


def test_json_report_round_trip(tmp_path):
    a = tmp_path / "a.png"
    b = tmp_path / "b.png"
    make_image(a, (5, 6, 7))
    make_image(b, (5, 6, 7))
    json_path = tmp_path / "report.json"

    result = subprocess.run(
        [
            sys.executable,
            str(VISUAL_DIR / "compare_frames.py"),
            str(a),
            str(b),
            "--json",
            str(json_path),
        ],
        cwd=tmp_path,
        capture_output=True,
        text=True,
    )
    assert result.returncode == 0
    data = json.loads(json_path.read_text(encoding="utf-8"))
    assert data["verdict"] == "NOT_SUFFICIENT_FOR_GAMEPLAY"
    assert data["mae_rgb"] == 0.0
