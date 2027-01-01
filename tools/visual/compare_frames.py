#!/usr/bin/env python3
"""Offline comparison of two equivalent frame images.

The tool never resizes, crops, aligns or masks images unless an explicit
transform is requested on the command line.  Metrics are plain RGB metrics and
are intentionally insufficient to prove gameplay parity.
"""

from __future__ import annotations

import argparse
import json
import math
import sys
from datetime import datetime
from pathlib import Path

from PIL import Image


FILTERS = {
    "nearest": Image.Resampling.NEAREST,
    "bilinear": Image.Resampling.BILINEAR,
    "bicubic": Image.Resampling.BICUBIC,
    "lanczos": Image.Resampling.LANCZOS,
}


class CompareError(ValueError):
    pass


def load_rgb(path: Path) -> tuple[Image.Image, str, tuple[int, int]]:
    if not path.is_file():
        raise CompareError(f"input file not found: {path}")
    try:
        with Image.open(path) as src:
            src.load()
            original_mode = src.mode
            original_size = src.size
            image = src.convert("RGB")
    except Exception as exc:  # Pillow raises varied errors for bad files.
        raise CompareError(f"cannot read image {path}: {exc}") from exc
    return image, original_mode, original_size


def parse_size(text: str) -> tuple[int, int]:
    parts = text.lower().split("x")
    if len(parts) != 2:
        raise CompareError(f"invalid size {text!r}; expected WIDTHxHEIGHT")
    try:
        width, height = int(parts[0]), int(parts[1])
    except ValueError as exc:
        raise CompareError(f"invalid size {text!r}; expected integers") from exc
    if width <= 0 or height <= 0:
        raise CompareError(f"size must be positive: {text!r}")
    return width, height


def parse_crop(text: str) -> tuple[int, int, int, int]:
    parts = text.split(",")
    if len(parts) != 4:
        raise CompareError(f"invalid crop {text!r}; expected X,Y,W,H")
    try:
        x, y, w, h = (int(v) for v in parts)
    except ValueError as exc:
        raise CompareError(f"invalid crop {text!r}; expected integers") from exc
    if w <= 0 or h <= 0:
        raise CompareError(f"crop width and height must be positive: {text!r}")
    return x, y, w, h


def crop_image(image: Image.Image, crop: tuple[int, int, int, int]) -> Image.Image:
    x, y, w, h = crop
    if x < 0 or y < 0 or x + w > image.width or y + h > image.height:
        raise CompareError(
            f"crop {crop} is outside image size {image.size}"
        )
    return image.crop((x, y, x + w, y + h))


def resize_image(image: Image.Image, size: tuple[int, int], filt: str) -> Image.Image:
    if image.size == size:
        return image
    return image.resize(size, FILTERS[filt])


def resolve_under_analysis(path_text: str, cwd: Path, inputs: set[Path]) -> Path:
    path = Path(path_text)
    if not path.is_absolute():
        path = cwd / path
    path = path.resolve()
    analysis_dir = (cwd / "analysis").resolve()
    if path != analysis_dir and analysis_dir not in path.parents:
        raise CompareError(f"diff map must be under {analysis_dir}: {path}")
    if path in inputs:
        raise CompareError(f"refusing to overwrite an input image: {path}")
    return path


def compare(
    image_a: Path,
    image_b: Path,
    *,
    crop: tuple[int, int, int, int] | None = None,
    fit_to: str | None = None,
    resize_filter: str = "bilinear",
    threshold: int = 8,
) -> dict:
    img_a, mode_a, size_a = load_rgb(image_a)
    img_b, mode_b, size_b = load_rgb(image_b)
    input_paths = {image_a.resolve(), image_b.resolve()}

    original_a = img_a
    original_b = img_b

    if crop is not None:
        img_a = crop_image(img_a, crop)
        img_b = crop_image(img_b, crop)

    if fit_to is not None:
        if fit_to == "first":
            target = img_a.size
        elif fit_to == "second":
            target = img_b.size
        else:
            target = parse_size(fit_to)
        img_a = resize_image(img_a, target, resize_filter)
        img_b = resize_image(img_b, target, resize_filter)

    if img_a.size != img_b.size:
        raise CompareError(
            f"image sizes differ after transforms: {img_a.size} vs {img_b.size}; "
            "use --fit-to or --crop explicitly"
        )

    width, height = img_a.size
    total_pixels = width * height
    bytes_a = img_a.tobytes()
    bytes_b = img_b.tobytes()

    sum_abs = [0, 0, 0]
    sum_sq = [0, 0, 0]
    diff_pixels = 0
    channel_diff_pixels = [0, 0, 0]

    for i in range(total_pixels):
        base = i * 3
        for channel in range(3):
            da = bytes_a[base + channel] - bytes_b[base + channel]
            if da < 0:
                da = -da
            sum_abs[channel] += da
            sum_sq[channel] += da * da
            if da > threshold:
                channel_diff_pixels[channel] += 1
        if (
            abs(bytes_a[base] - bytes_b[base]) > threshold
            or abs(bytes_a[base + 1] - bytes_b[base + 1]) > threshold
            or abs(bytes_a[base + 2] - bytes_b[base + 2]) > threshold
        ):
            diff_pixels += 1

    mae = [sum_abs[c] / total_pixels for c in range(3)]
    rmse = [math.sqrt(sum_sq[c] / total_pixels) for c in range(3)]
    mae_rgb = sum(mae) / 3.0
    rmse_rgb = math.sqrt(sum(sum_sq) / (3 * total_pixels))
    if rmse_rgb == 0:
        psnr = "inf"
    else:
        psnr = 20.0 * math.log10(255.0 / rmse_rgb)

    report = {
        "status": "ok",
        "inputs": {
            "a": str(image_a),
            "b": str(image_b),
        },
        "input_modes": {"a": mode_a, "b": mode_b},
        "original_sizes": {"a": list(size_a), "b": list(size_b)},
        "transform": {
            "crop": list(crop) if crop is not None else None,
            "fit_to": fit_to,
            "resize_filter": resize_filter if fit_to is not None else None,
        },
        "compared_size": [width, height],
        "threshold": threshold,
        "pixel_count": total_pixels,
        "mae_r": mae[0],
        "mae_g": mae[1],
        "mae_b": mae[2],
        "mae_rgb": mae_rgb,
        "rmse_r": rmse[0],
        "rmse_g": rmse[1],
        "rmse_b": rmse[2],
        "rmse_rgb": rmse_rgb,
        "psnr_db": psnr,
        "differing_pixels": diff_pixels,
        "differing_fraction": diff_pixels / total_pixels,
        "differing_fraction_r": channel_diff_pixels[0] / total_pixels,
        "differing_fraction_g": channel_diff_pixels[1] / total_pixels,
        "differing_fraction_b": channel_diff_pixels[2] / total_pixels,
        "verdict": "NOT_SUFFICIENT_FOR_GAMEPLAY",
    }
    report["_images"] = (img_a, img_b)
    report["_input_paths"] = input_paths
    return report


def make_diff_map(img_a: Image.Image, img_b: Image.Image, threshold: int) -> Image.Image:
    width, height = img_a.size
    out = Image.new("RGB", (width, height))
    data = []
    a = img_a.tobytes()
    b = img_b.tobytes()
    for i in range(width * height):
        base = i * 3
        dr = abs(a[base] - b[base])
        dg = abs(a[base + 1] - b[base + 1])
        db = abs(a[base + 2] - b[base + 2])
        if dr > threshold or dg > threshold or db > threshold:
            data.append((min(255, dr * 4), min(255, dg * 4), min(255, db * 4)))
        else:
            value = (dr + dg + db) // 3
            data.append((value, value, value))
    out.putdata(data)
    return out


def print_report(report: dict) -> None:
    print("COMPARE_FRAMES_REPORT")
    print(f"status: {report['status']}")
    print(f"input_a: {report['inputs']['a']}")
    print(f"input_b: {report['inputs']['b']}")
    print(f"input_mode_a: {report['input_modes']['a']}")
    print(f"input_mode_b: {report['input_modes']['b']}")
    print(f"original_size_a: {report['original_sizes']['a'][0]}x{report['original_sizes']['a'][1]}")
    print(f"original_size_b: {report['original_sizes']['b'][0]}x{report['original_sizes']['b'][1]}")
    print(f"crop: {report['transform']['crop']}")
    print(f"fit_to: {report['transform']['fit_to']}")
    print(f"resize_filter: {report['transform']['resize_filter']}")
    print(f"compared_size: {report['compared_size'][0]}x{report['compared_size'][1]}")
    print(f"threshold: {report['threshold']}")
    print(f"pixel_count: {report['pixel_count']}")
    print(f"mae_r: {report['mae_r']:.6f}")
    print(f"mae_g: {report['mae_g']:.6f}")
    print(f"mae_b: {report['mae_b']:.6f}")
    print(f"mae_rgb: {report['mae_rgb']:.6f}")
    print(f"rmse_r: {report['rmse_r']:.6f}")
    print(f"rmse_g: {report['rmse_g']:.6f}")
    print(f"rmse_b: {report['rmse_b']:.6f}")
    print(f"rmse_rgb: {report['rmse_rgb']:.6f}")
    print(f"psnr_db: {report['psnr_db']}")
    print(f"differing_pixels: {report['differing_pixels']}")
    print(f"differing_fraction: {report['differing_fraction']:.6f}")
    print(f"differing_fraction_r: {report['differing_fraction_r']:.6f}")
    print(f"differing_fraction_g: {report['differing_fraction_g']:.6f}")
    print(f"differing_fraction_b: {report['differing_fraction_b']:.6f}")
    print(f"verdict: {report['verdict']}")


def main() -> int:
    parser = argparse.ArgumentParser(description="Offline comparison of two frame images")
    parser.add_argument("image_a")
    parser.add_argument("image_b")
    parser.add_argument("--crop", help="Explicit crop as X,Y,W,H applied to both inputs")
    parser.add_argument("--fit-to", help="Explicit fit target: first, second, or WIDTHxHEIGHT")
    parser.add_argument(
        "--resize-filter",
        choices=sorted(FILTERS),
        default="bilinear",
        help="Filter used only when --fit-to is given",
    )
    parser.add_argument("--threshold", type=int, default=8, help="Per-channel difference threshold")
    parser.add_argument("--diff-map", help="Write a difference map under analysis/")
    parser.add_argument("--write-diff", action="store_true", help="Write analysis/frame_diff_<timestamp>.png")
    parser.add_argument("--json", help="Write the structured report as JSON")
    args = parser.parse_args()

    if args.threshold < 0 or args.threshold > 255:
        print("error: --threshold must be in 0..255", file=sys.stderr)
        return 2

    try:
        crop = parse_crop(args.crop) if args.crop else None
        path_a = Path(args.image_a)
        path_b = Path(args.image_b)
        report = compare(
            path_a,
            path_b,
            crop=crop,
            fit_to=args.fit_to,
            resize_filter=args.resize_filter,
            threshold=args.threshold,
        )
    except (CompareError, ValueError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    img_a, img_b = report.pop("_images")
    input_paths = report.pop("_input_paths")

    cwd = Path.cwd()
    if args.diff_map or args.write_diff:
        if args.diff_map:
            diff_path = resolve_under_analysis(args.diff_map, cwd, input_paths)
        else:
            analysis_dir = (cwd / "analysis").resolve()
            analysis_dir.mkdir(parents=True, exist_ok=True)
            stamp = datetime.now().strftime("%Y%m%dT%H%M%S")
            diff_path = analysis_dir / f"frame_diff_{stamp}.png"
            if diff_path in input_paths:
                diff_path = analysis_dir / f"frame_diff_{stamp}_1.png"
        diff_path.parent.mkdir(parents=True, exist_ok=True)
        diff_map = make_diff_map(img_a, img_b, args.threshold)
        diff_map.save(diff_path)
        report["diff_map"] = str(diff_path)

    if args.json:
        json_path = Path(args.json)
        if not json_path.is_absolute():
            json_path = cwd / json_path
        json_path = json_path.resolve()
        if json_path in input_paths:
            print("error: refusing to overwrite an input image", file=sys.stderr)
            return 2
        json_path.parent.mkdir(parents=True, exist_ok=True)
        with json_path.open("w", encoding="utf-8") as handle:
            json.dump(report, handle, indent=2, ensure_ascii=False)
            handle.write("\n")

    print_report(report)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
