#!/usr/bin/env python3
"""Bookmark 4.3 (v1.1) — 100%-Frame 1080p 4-Edge Framing Auditor, Clean H.264 Side-by-Side Builder & Matched-ROI Motion/Grain Auditor.

Key production contracts:
  1. Scans 100% of rendered frames (e.g. 900/900 frames, ZERO frame skipping) at exact `1920x1080`
     (or user `--expected-res`), auditing all 4 borders (`top`, `bottom`, `left`, `right`) and optional
     target safe-box ROI leakage (catching high `+Z` perspective wave-crest clipping at top/side edges).
  2. Builds a Side-by-Side comparison MP4 against a Reference `.mov` / `.mp4` or frame directory using
     true VFR-safe `cv2.CAP_PROP_POS_MSEC` timestamp interpolation so screen-recorded `.mov` clips never drift
     against fixed 60fps UE renders:
     - `horizontal_1920x1080` outputs STRICT `1920x1080` (`959px` left + `2px` neutral divider at `x = 959..961` + `959px` right; NEVER `1922x1080`).
     - Prefers `ffmpeg` H.264 (`-c:v libx264 -pix_fmt yuv420p -crf 15`), falling back cleanly to OpenCV `mp4v` when `ffmpeg` is absent.
     - Automatically post-scans exported letterbox bands to certify `0` text/banner/version overlay pixels.
  3. Provides `audit_matched_roi_motion_and_grain(...)`: crops the EXACT SAME Inner Active ROI on both Reference
     and UE (excluding static walls/frames & letterbox bars to eliminate 2x area dilution skew), reporting
     `corner_p50`, `center_p50`, `corner_to_center_ratio` at `dt = (0.10, 0.25)` seconds plus particle micro-grain
     sharpness `HP / Mid-band DoG`.
"""

from __future__ import annotations

import argparse
import bisect
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Any, Sequence

import cv2
import numpy as np

_SUITE_ROOT = Path(__file__).resolve().parents[3]
_LINT_DIR = _SUITE_ROOT / "ue-plugin" / "VFXForge" / "Tools" / "PhysicsLint"
if _LINT_DIR.is_dir() and str(_LINT_DIR) not in sys.path:
    sys.path.insert(0, str(_LINT_DIR))

try:
    from stage1_gate_fuse import Stage1GateFuseError, assert_stage1_gate_passed
except ImportError:  # pragma: no cover
    Stage1GateFuseError = AssertionError  # type: ignore[misc,assignment]
    assert_stage1_gate_passed = None  # type: ignore[assignment]


def _natural_key(p: Path) -> list[Any]:
    return [int(tok) if tok.isdigit() else tok.lower() for tok in re.split(r"(\d+)", p.name)]


def load_timed_frames(source: str | Path, assumed_fps: float = 60.0) -> tuple[list[np.ndarray], list[float]]:
    """Load RGB uint8 frames + monotonic timestamps in seconds (VFR-safe `CAP_PROP_POS_MSEC` for `.mov`/`.mp4`)."""
    src = Path(source).resolve()
    if src.is_dir():
        exts = {".png", ".jpg", ".jpeg", ".bmp", ".tif", ".tiff"}
        files = sorted([p for p in src.iterdir() if p.is_file() and p.suffix.lower() in exts], key=_natural_key)
        if not files:
            raise ValueError(f"No image frames found in directory: {src}")
        frames: list[np.ndarray] = []
        pts: list[float] = []
        for idx, fp in enumerate(files):
            bgr = cv2.imread(str(fp), cv2.IMREAD_COLOR)
            if bgr is None:
                raise ValueError(f"Failed decoding image frame: {fp}")
            frames.append(cv2.cvtColor(bgr, cv2.COLOR_BGR2RGB))
            pts.append(idx / max(assumed_fps, 1e-3))
        return frames, pts

    if not src.is_file():
        raise FileNotFoundError(f"Media source does not exist: {src}")

    cap = cv2.VideoCapture(str(src))
    if not cap.isOpened():
        raise ValueError(f"OpenCV could not open video file: {src}")

    nominal_fps = float(cap.get(cv2.CAP_PROP_FPS) or 0.0)
    if not np.isfinite(nominal_fps) or nominal_fps <= 1.0:
        nominal_fps = assumed_fps

    frames = []
    raw_msec: list[float] = []
    while True:
        ok, bgr = cap.read()
        if not ok or bgr is None:
            break
        msec = float(cap.get(cv2.CAP_PROP_POS_MSEC))
        frames.append(cv2.cvtColor(bgr, cv2.COLOR_BGR2RGB))
        raw_msec.append(msec)
    cap.release()

    if not frames:
        raise ValueError(f"Decoded 0 frames from video: {src}")

    pts_sec: list[float] = []
    has_valid_vfr = len(raw_msec) >= 2 and any(m > 0.0 for m in raw_msec[1:])
    if has_valid_vfr:
        t0 = raw_msec[0] if raw_msec[0] >= 0.0 else 0.0
        fallback_dt = 1.0 / nominal_fps
        for i, m in enumerate(raw_msec):
            t = max(0.0, (m - t0) / 1000.0)
            if i > 0 and t <= pts_sec[-1]:
                t = pts_sec[-1] + fallback_dt
            pts_sec.append(t)
    else:
        pts_sec = [i / nominal_fps for i in range(len(frames))]

    return frames, pts_sec


def sample_vfr_frame_at_time(
    ref_frames: list[np.ndarray],
    ref_pts_sec: list[float],
    target_t_sec: float,
    blend_vfr: bool = True,
    loop_ref: bool = True,
) -> np.ndarray:
    """Sample/interpolate a VFR reference sequence at exact physical timestamp `target_t_sec`."""
    if len(ref_frames) == 1:
        return ref_frames[0]

    duration = max(ref_pts_sec[-1], 1e-6)
    t = (target_t_sec % duration) if (loop_ref and target_t_sec > duration) else min(max(target_t_sec, 0.0), duration)

    hi = bisect.bisect_left(ref_pts_sec, t)
    if hi <= 0:
        return ref_frames[0]
    if hi >= len(ref_frames):
        return ref_frames[-1]

    lo = hi - 1
    t0, t1 = ref_pts_sec[lo], ref_pts_sec[hi]
    if not blend_vfr or (t1 - t0) <= 1e-6:
        return ref_frames[lo] if (t - t0) <= (t1 - t) else ref_frames[hi]

    alpha = float(np.clip((t - t0) / (t1 - t0), 0.0, 1.0))
    if alpha <= 0.02:
        return ref_frames[lo]
    if alpha >= 0.98:
        return ref_frames[hi]
    blended = (1.0 - alpha) * ref_frames[lo].astype(np.float32) + alpha * ref_frames[hi].astype(np.float32)
    return np.clip(np.rint(blended), 0, 255).astype(np.uint8)


def audit_full_sequence_framing(
    frames_rgb: list[np.ndarray],
    *,
    expected_width: int = 1920,
    expected_height: int = 1080,
    edge_band_px: int = 4,
    active_srgb_threshold: int = 8,
    max_edge_touch_fraction: float = 0.001,
    safe_roi_norm: tuple[float, float, float, float] | None = None,
    max_safe_roi_leak_fraction: float = 0.005,
) -> dict[str, Any]:
    """Audit 100% of frames (`N/N`) for 4-edge screen clipping & perspective `+Z` crest boundary leakage."""
    if not frames_rgb:
        raise ValueError("frames_rgb must be non-empty.")

    n_frames = len(frames_rgb)
    band = max(1, int(edge_band_px))
    thr = float(active_srgb_threshold)

    res_mismatch_frames: list[int] = []
    clipped_frames: list[dict[str, Any]] = []
    roi_leak_frames: list[dict[str, Any]] = []

    worst_top = 0.0
    worst_bottom = 0.0
    worst_left = 0.0
    worst_right = 0.0
    worst_roi_leak = 0.0

    for idx, rgb in enumerate(frames_rgb):
        h, w = rgb.shape[:2]
        if w != expected_width or h != expected_height:
            res_mismatch_frames.append(idx)

        luma = (
            0.2126 * rgb[..., 0].astype(np.float32)
            + 0.7152 * rgb[..., 1].astype(np.float32)
            + 0.0722 * rgb[..., 2].astype(np.float32)
        )
        peak = np.max(rgb, axis=-1).astype(np.float32)
        active = (luma > thr) | (peak > thr * 1.25)

        top_r = float(np.mean(active[:band, :]))
        bot_r = float(np.mean(active[h - band :, :]))
        left_r = float(np.mean(active[:, :band]))
        right_r = float(np.mean(active[:, w - band :]))

        worst_top = max(worst_top, top_r)
        worst_bottom = max(worst_bottom, bot_r)
        worst_left = max(worst_left, left_r)
        worst_right = max(worst_right, right_r)

        max_e = max(top_r, bot_r, left_r, right_r)
        if max_e > max_edge_touch_fraction:
            clipped_frames.append(
                {
                    "frame_index": idx,
                    "top": round(top_r, 6),
                    "bottom": round(bot_r, 6),
                    "left": round(left_r, 6),
                    "right": round(right_r, 6),
                }
            )

        if safe_roi_norm is not None:
            u0, v0, u1, v1 = safe_roi_norm
            x0 = max(0, min(w, int(round(u0 * w))))
            y0 = max(0, min(h, int(round(v0 * h))))
            x1 = max(x0, min(w, int(round(u1 * w))))
            y1 = max(y0, min(h, int(round(v1 * h))))
            total_active = int(np.sum(active))
            inside_active = int(np.sum(active[y0:y1, x0:x1]))
            outside_active = max(0, total_active - inside_active)
            leak_frac = outside_active / max(1, w * h)
            worst_roi_leak = max(worst_roi_leak, leak_frac)
            if leak_frac > max_safe_roi_leak_fraction:
                roi_leak_frames.append({"frame_index": idx, "outside_roi_fraction": round(leak_frac, 6)})

    framing_pass = (
        len(res_mismatch_frames) == 0
        and len(clipped_frames) == 0
        and len(roi_leak_frames) == 0
    )
    return {
        "scanned_frames": n_frames,
        "total_frames": n_frames,
        "full_coverage_ratio": 1.0,
        "expected_resolution": [expected_width, expected_height],
        "resolution_mismatch_frame_count": len(res_mismatch_frames),
        "edge_band_px": band,
        "max_allowed_edge_touch_fraction": max_edge_touch_fraction,
        "worst_edge_touch": {
            "top": round(worst_top, 6),
            "bottom": round(worst_bottom, 6),
            "left": round(worst_left, 6),
            "right": round(worst_right, 6),
            "max_any_edge": round(max(worst_top, worst_bottom, worst_left, worst_right), 6),
        },
        "clipped_frame_count": len(clipped_frames),
        "first_clipped_frames": clipped_frames[:15],
        "safe_roi_norm": list(safe_roi_norm) if safe_roi_norm else None,
        "worst_safe_roi_leak_fraction": round(worst_roi_leak, 6),
        "roi_leak_frame_count": len(roi_leak_frames),
        "four_edge_full_frame_pass": bool(framing_pass),
    }


def _fit_letterbox_with_box(frame_rgb: np.ndarray, target_w: int, target_h: int) -> tuple[np.ndarray, tuple[int, int, int, int]]:
    """Letterbox `frame_rgb` into `(target_h, target_w)` and return `(canvas_rgb, (ox, oy, ox+nw, oy+nh))`."""
    h, w = frame_rgb.shape[:2]
    if w == target_w and h == target_h:
        return frame_rgb, (0, 0, target_w, target_h)
    scale = min(target_w / max(w, 1), target_h / max(h, 1))
    nw = max(1, min(target_w, int(round(w * scale))))
    nh = max(1, min(target_h, int(round(h * scale))))
    interp = cv2.INTER_AREA if scale < 1.0 else cv2.INTER_LINEAR
    resized = cv2.resize(frame_rgb, (nw, nh), interpolation=interp)
    canvas = np.zeros((target_h, target_w, 3), dtype=np.uint8)
    ox = (target_w - nw) // 2
    oy = (target_h - nh) // 2
    canvas[oy : oy + nh, ox : ox + nw] = resized
    return canvas, (ox, oy, ox + nw, oy + nh)


def _fit_letterbox_rgb(frame_rgb: np.ndarray, target_w: int, target_h: int) -> np.ndarray:
    canvas, _ = _fit_letterbox_with_box(frame_rgb, target_w, target_h)
    return canvas


def _write_rgb_frames_to_mp4(
    frames_rgb: list[np.ndarray],
    out_path: Path,
    fps: float,
    prefer_ffmpeg_h264: bool = True,
    crf: int = 15,
) -> str:
    """Encode RGB frames to MP4 using `ffmpeg` (`libx264 yuv420p -crf 15`) when available, else OpenCV `mp4v`."""
    if not frames_rgb:
        raise ValueError("Cannot write empty frame sequence.")
    out_h, out_w = frames_rgb[0].shape[:2]

    ffmpeg_bin = shutil.which("ffmpeg") if prefer_ffmpeg_h264 else None
    if ffmpeg_bin:
        cmd = [
            ffmpeg_bin,
            "-y",
            "-hide_banner",
            "-loglevel",
            "error",
            "-f",
            "rawvideo",
            "-pix_fmt",
            "rgb24",
            "-s",
            f"{out_w}x{out_h}",
            "-r",
            f"{float(fps):.6f}",
            "-i",
            "-",
            "-c:v",
            "libx264",
            "-pix_fmt",
            "yuv420p",
            "-crf",
            str(int(crf)),
            "-movflags",
            "+faststart",
            str(out_path),
        ]
        try:
            proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            assert proc.stdin is not None
            for rgb in frames_rgb:
                proc.stdin.write(np.ascontiguousarray(rgb, dtype=np.uint8).tobytes())
            proc.stdin.close()
            _, stderr_bytes = proc.communicate(timeout=max(60.0, len(frames_rgb) * 0.25))
            if proc.returncode == 0 and out_path.is_file() and out_path.stat().st_size > 0:
                return "ffmpeg_libx264_yuv420p_crf15"
            _ = stderr_bytes
        except Exception:
            pass

    fourcc = cv2.VideoWriter_fourcc(*"mp4v")
    writer = cv2.VideoWriter(str(out_path), fourcc, float(fps), (out_w, out_h))
    if not writer.isOpened():
        raise RuntimeError(f"Could not open VideoWriter for: {out_path}")
    try:
        for rgb in frames_rgb:
            writer.write(cv2.cvtColor(rgb, cv2.COLOR_RGB2BGR))
    finally:
        writer.release()
    return "opencv_mp4v_fallback"


def verify_exported_video_zero_letterbox_banners(
    video_path: str | Path,
    *,
    left_box: tuple[int, int, int, int],
    right_box: tuple[int, int, int, int],
    divider_x_range: tuple[int, int],
    reference_clean_frame0: np.ndarray | None = None,
    pixel_noise_ceiling: int = 16,
    max_sample_frames: int = 12,
) -> dict[str, Any]:
    """Post-export audit scanning decoded MP4 letterbox strips to guarantee `0` text/banner/version pixels."""
    vp = Path(video_path).resolve()
    cap = cv2.VideoCapture(str(vp))
    if not cap.isOpened():
        raise RuntimeError(f"Post-export verification failed opening output video: {vp}")

    total = int(cap.get(cv2.CAP_PROP_FRAME_COUNT) or 0)
    stride = max(1, total // max(1, max_sample_frames)) if total > max_sample_frames else 1

    decoded_samples: list[np.ndarray] = []
    idx = 0
    while True:
        ok, bgr = cap.read()
        if not ok or bgr is None:
            break
        if idx % stride == 0:
            decoded_samples.append(cv2.cvtColor(bgr, cv2.COLOR_BGR2RGB))
        idx += 1
    cap.release()

    if not decoded_samples:
        raise RuntimeError(f"Post-export verification decoded 0 frames from: {vp}")

    h, w = decoded_samples[0].shape[:2]
    div_x0, div_x1 = divider_x_range
    lx0, ly0, lx1, ly1 = left_box
    rx0, ry0, rx1, ry1 = right_box

    # Build strict letterbox mask (4px safety margin away from active content & center divider to avoid YUV420 chroma bleed)
    margin = 4
    lb_mask = np.zeros((h, w), dtype=bool)
    if ly0 > margin * 2:
        lb_mask[: ly0 - margin, : max(0, div_x0 - margin)] = True
    if h - ly1 > margin * 2:
        lb_mask[ly1 + margin :, : max(0, div_x0 - margin)] = True
    if lx0 > margin * 2:
        lb_mask[:, : lx0 - margin] = True
    if div_x0 - lx1 > margin * 2:
        lb_mask[:, lx1 + margin : max(0, div_x0 - margin)] = True

    if ry0 > margin * 2:
        lb_mask[: ry0 - margin, min(w, div_x1 + margin) :] = True
    if h - ry1 > margin * 2:
        lb_mask[ry1 + margin :, min(w, div_x1 + margin) :] = True
    if rx0 - div_x1 > margin * 2:
        lb_mask[:, min(w, div_x1 + margin) : rx0 - margin] = True
    if w - rx1 > margin * 2:
        lb_mask[:, rx1 + margin :] = True

    has_letterbox = bool(np.any(lb_mask))
    banner_pixel_count = 0
    max_letterbox_val = 0

    if has_letterbox:
        for rgb in decoded_samples:
            vals = rgb[lb_mask]
            max_letterbox_val = max(max_letterbox_val, int(np.max(vals)))
            banner_pixel_count = max(banner_pixel_count, int(np.sum(np.max(vals, axis=-1) > pixel_noise_ceiling)))
    elif reference_clean_frame0 is not None and reference_clean_frame0.shape == decoded_samples[0].shape:
        # Full-height layout without letterbox bars: verify top/bottom 48px bands match clean pre-encode frame (0 injected glyphs)
        diff_top = np.abs(decoded_samples[0][:48].astype(np.int16) - reference_clean_frame0[:48].astype(np.int16))
        banner_pixel_count = int(np.sum(np.max(diff_top, axis=-1) > 48))

    return {
        "verified_resolution": [w, h],
        "sampled_frames": len(decoded_samples),
        "has_letterbox_bands": has_letterbox,
        "max_letterbox_srgb": int(max_letterbox_val),
        "letterbox_banner_pixel_count": int(banner_pixel_count),
        "letterbox_zero_banner_pass": bool(banner_pixel_count == 0),
    }


def build_clean_side_by_side_video(
    ref_source: str | Path,
    render_source: str | Path,
    client_clean_out: str | Path,
    *,
    fps: float = 60.0,
    panel_width: int = 959,
    panel_height: int = 1080,
    divider_px: int = 2,
    layout: str = "horizontal_1920x1080",
    prefer_ffmpeg_h264: bool = True,
    crf: int = 15,
    diagnostic_labeled_out: str | Path | None = None,
    diagnostic_note: str = "INTERNAL DIAGNOSTIC ONLY",
) -> dict[str, Any]:
    """Write a client-clean Side-by-Side MP4 (ZERO text/banners/version tags, 2px neutral divider only).

    For `layout == "horizontal_1920x1080"`, total frame resolution is locked strictly to `1920x1080`
    with left panel `x = 0..959` (`959px`), neutral `2px` divider at `x = 959..961`, and right panel
    `x = 961..1920` (`959px`) — NEVER `1922x1080`.
    """
    ref_frames, ref_pts = load_timed_frames(ref_source, assumed_fps=fps)
    ren_frames, ren_pts = load_timed_frames(render_source, assumed_fps=fps)

    out_path = Path(client_clean_out).resolve()
    out_path.parent.mkdir(parents=True, exist_ok=True)

    div = max(2, int(divider_px))
    if layout == "horizontal_1920x1080":
        out_w, out_h = 1920, 1080
        div = 2
        left_w = 959
        right_w = 959
        div_x0, div_x1 = 959, 961
    elif layout == "full_3842x1080":
        left_w = right_w = 1920
        out_h = 1080
        div_x0, div_x1 = left_w, left_w + div
        out_w = left_w + div + right_w
    else:
        left_w = right_w = int(panel_width)
        out_h = int(panel_height)
        if out_h % 2 != 0:
            out_h += 1
        out_w = left_w + div + right_w
        if out_w % 2 != 0:
            right_w += 1
            out_w += 1
        div_x0, div_x1 = left_w, left_w + div

    if diagnostic_labeled_out:
        dp = Path(diagnostic_labeled_out).resolve()
        if dp == out_path:
            raise ValueError("diagnostic_labeled_out MUST NOT equal client_clean_out (client video prohibits text overlays!).")

    divider_strip = np.full((out_h, div, 3), (48, 50, 56), dtype=np.uint8)
    composed_frames: list[np.ndarray] = []
    diag_frames: list[np.ndarray] = []

    left_active_box = (0, 0, left_w, out_h)
    right_active_box = (div_x1, 0, out_w, out_h)

    for idx, ren_rgb in enumerate(ren_frames):
        t_sec = ren_pts[idx] if idx < len(ren_pts) else (idx / fps)
        ref_rgb = sample_vfr_frame_at_time(ref_frames, ref_pts, t_sec, blend_vfr=True, loop_ref=True)

        left_panel, lbox = _fit_letterbox_with_box(ref_rgb, left_w, out_h)
        right_panel, rbox = _fit_letterbox_with_box(ren_rgb, right_w, out_h)
        if idx == 0:
            left_active_box = lbox
            right_active_box = (div_x1 + rbox[0], rbox[1], div_x1 + rbox[2], rbox[3])

        composed = np.zeros((out_h, out_w, 3), dtype=np.uint8)
        composed[:out_h, :left_w] = left_panel
        composed[:out_h, div_x0:div_x1] = divider_strip
        composed[:out_h, div_x1 : div_x1 + right_w] = right_panel
        composed_frames.append(composed)

        if diagnostic_labeled_out:
            diag_bgr = cv2.cvtColor(composed.copy(), cv2.COLOR_RGB2BGR)
            cv2.putText(
                diag_bgr,
                f"REF | {diagnostic_note} | t={t_sec:.3f}s (f={idx})",
                (16, 32),
                cv2.FONT_HERSHEY_SIMPLEX,
                0.65,
                (220, 225, 230),
                2,
                cv2.LINE_AA,
            )
            diag_frames.append(cv2.cvtColor(diag_bgr, cv2.COLOR_BGR2RGB))

    encoder_used = _write_rgb_frames_to_mp4(
        composed_frames,
        out_path,
        fps=fps,
        prefer_ffmpeg_h264=prefer_ffmpeg_h264,
        crf=crf,
    )

    diag_path_str = None
    if diagnostic_labeled_out and diag_frames:
        dp = Path(diagnostic_labeled_out).resolve()
        dp.parent.mkdir(parents=True, exist_ok=True)
        _write_rgb_frames_to_mp4(diag_frames, dp, fps=fps, prefer_ffmpeg_h264=prefer_ffmpeg_h264, crf=crf)
        diag_path_str = str(dp)

    post_scan = verify_exported_video_zero_letterbox_banners(
        out_path,
        left_box=left_active_box,
        right_box=right_active_box,
        divider_x_range=(div_x0, div_x1),
        reference_clean_frame0=composed_frames[0],
    )
    if not post_scan["letterbox_zero_banner_pass"]:
        raise RuntimeError(
            f"Post-export letterbox scan detected {post_scan['letterbox_banner_pixel_count']} unexpected bright pixels in client video!"
        )

    return {
        "client_clean_video_path": str(out_path),
        "client_text_or_version_overlay": False,
        "video_encoder": encoder_used,
        "divider_width_px": div,
        "divider_x_range": [div_x0, div_x1],
        "output_resolution": [out_w, out_h],
        "left_active_content_box": list(left_active_box),
        "right_active_content_box": list(right_active_box),
        "fps": float(fps),
        "rendered_frame_count": len(ren_frames),
        "reference_frame_count": len(ref_frames),
        "vfr_timestamp_interpolated": True,
        "letterbox_post_scan": post_scan,
        "diagnostic_internal_video_path": diag_path_str,
    }


def _detect_non_letterbox_content_box(frames_rgb: Sequence[np.ndarray], srgb_thr: int = 8) -> tuple[int, int, int, int]:
    """Detect active panel bounds `(x0, y0, x1, y1)` excluding pure-black top/bottom/side letterbox bars."""
    h, w = frames_rgb[0].shape[:2]
    sample_indices = np.linspace(0, len(frames_rgb) - 1, num=min(len(frames_rgb), 12), dtype=int)
    max_proj = np.zeros((h, w), dtype=np.uint8)
    for idx in sample_indices:
        peak = np.max(frames_rgb[int(idx)], axis=-1)
        max_proj = np.maximum(max_proj, peak)

    row_active = np.any(max_proj > srgb_thr, axis=1)
    col_active = np.any(max_proj > srgb_thr, axis=0)
    if not np.any(row_active) or not np.any(col_active):
        return (0, 0, w, h)

    ys = np.where(row_active)[0]
    xs = np.where(col_active)[0]
    # Only strip genuine symmetric letterbox/pillarbox bars (if content is centered inside black bars)
    y0, y1 = int(ys[0]), int(ys[-1]) + 1
    x0, x1 = int(xs[0]), int(xs[-1]) + 1

    # Snap near-16:9 letterbox inside 959x1080 (`oy ~ 270`, `nh ~ 539`) cleanly if detected
    top_bar = y0
    bot_bar = h - y1
    if min(top_bar, bot_bar) >= 20 and abs(top_bar - bot_bar) <= max(24, int(0.06 * h)):
        sym_y = min(top_bar, bot_bar)
        y0, y1 = sym_y, h - sym_y
    else:
        y0, y1 = 0, h

    left_bar = x0
    right_bar = w - x1
    if min(left_bar, right_bar) >= 20 and abs(left_bar - right_bar) <= max(24, int(0.06 * w)):
        sym_x = min(left_bar, right_bar)
        x0, x1 = sym_x, w - sym_x
    else:
        x0, x1 = 0, w

    return (x0, y0, max(x0 + 8, x1), max(y0 + 8, y1))


def _crop_inner_roi_sequence(
    panel_frames: Sequence[np.ndarray],
    content_box: tuple[int, int, int, int],
    inner_roi_norm: tuple[float, float, float, float],
    target_size: tuple[int, int] | None = None,
) -> list[np.ndarray]:
    cx0, cy0, cx1, cy1 = content_box
    cw = max(8, cx1 - cx0)
    ch = max(8, cy1 - cy0)
    u0, v0, u1, v1 = inner_roi_norm
    if not (0.0 <= u0 < u1 <= 1.0 and 0.0 <= v0 < v1 <= 1.0):
        raise ValueError(f"inner_active_roi_norm must satisfy 0 <= u0 < u1 <= 1 and 0 <= v0 < v1 <= 1, got {inner_roi_norm}")

    x0 = cx0 + int(round(u0 * cw))
    x1 = max(x0 + 8, cx0 + int(round(u1 * cw)))
    y0 = cy0 + int(round(v0 * ch))
    y1 = max(y0 + 8, cy0 + int(round(v1 * ch)))

    crops: list[np.ndarray] = []
    for f in panel_frames:
        c = f[y0:y1, x0:x1]
        if target_size is not None and (c.shape[1], c.shape[0]) != target_size:
            interp = cv2.INTER_AREA if (c.shape[1] > target_size[0] or c.shape[0] > target_size[1]) else cv2.INTER_LINEAR
            c = cv2.resize(c, target_size, interpolation=interp)
        crops.append(c)
    return crops


def _measure_grain_hp_over_mid_dog(roi_frames_rgb: Sequence[np.ndarray]) -> dict[str, float]:
    """Compute particle micro-grain sharpness `HP (sigma=1.0) / Mid-band DoG (sigma=1.5..4.5)` inside matched ROI."""
    sample_idx = np.linspace(0, len(roi_frames_rgb) - 1, num=min(len(roi_frames_rgb), 16), dtype=int)
    hp_vals: list[float] = []
    mid_vals: list[float] = []
    for i in sample_idx:
        rgb = roi_frames_rgb[int(i)].astype(np.float32)
        luma = 0.2126 * rgb[..., 0] + 0.7152 * rgb[..., 1] + 0.0722 * rgb[..., 2]
        g1 = cv2.GaussianBlur(luma, (0, 0), sigmaX=1.0, sigmaY=1.0)
        g15 = cv2.GaussianBlur(luma, (0, 0), sigmaX=1.5, sigmaY=1.5)
        g45 = cv2.GaussianBlur(luma, (0, 0), sigmaX=4.5, sigmaY=4.5)
        hp = luma - g1
        mid_dog = g15 - g45
        hp_vals.append(float(np.sqrt(np.mean(hp * hp))))
        mid_vals.append(float(np.sqrt(np.mean(mid_dog * mid_dog))))

    hp_rms = float(np.median(hp_vals)) if hp_vals else 0.0
    mid_rms = float(np.median(mid_vals)) if mid_vals else 0.0
    ratio = hp_rms / max(mid_rms, 1e-6)
    return {
        "hp_rms": round(hp_rms, 5),
        "mid_band_dog_rms": round(mid_rms, 5),
        "hp_to_mid_dog_ratio": round(ratio, 5),
    }


def _measure_flow_center_vs_corners(
    roi_frames_rgb: Sequence[np.ndarray],
    pts_sec: Sequence[float],
    dt_target: float,
    fps_fallback: float,
    max_pairs: int = 24,
) -> dict[str, Any]:
    n = len(roi_frames_rgb)
    if n < 2:
        return {
            "pair_count": 0,
            "corner_p50_px_per_sec": 0.0,
            "center_p50_px_per_sec": 0.0,
            "corner_to_center_ratio": 0.0,
        }

    mean_dt = (pts_sec[-1] - pts_sec[0]) / max(1, n - 1) if len(pts_sec) == n and pts_sec[-1] > pts_sec[0] else (1.0 / max(fps_fallback, 1.0))
    step = max(1, min(n - 1, int(round(dt_target / max(mean_dt, 1e-4)))))

    candidate_starts = list(range(0, n - step))
    if len(candidate_starts) > max_pairs:
        pick = np.linspace(0, len(candidate_starts) - 1, num=max_pairs, dtype=int)
        starts = [candidate_starts[int(k)] for k in pick]
    else:
        starts = candidate_starts

    h, w = roi_frames_rgb[0].shape[:2]
    yy, xx = np.meshgrid(
        np.linspace(0.0, 1.0, h, endpoint=False),
        np.linspace(0.0, 1.0, w, endpoint=False),
        indexing="ij",
    )
    center_mask = (xx >= 0.25) & (xx <= 0.75) & (yy >= 0.25) & (yy <= 0.75)
    corner_mask = ((xx <= 0.30) | (xx >= 0.70)) & ((yy <= 0.30) | (yy >= 0.70))

    corner_p50s: list[float] = []
    center_p50s: list[float] = []

    for s in starts:
        e = s + step
        actual_dt = (pts_sec[e] - pts_sec[s]) if (len(pts_sec) == n and pts_sec[e] > pts_sec[s]) else (step * mean_dt)
        actual_dt = max(actual_dt, 1e-4)

        g0 = cv2.cvtColor(roi_frames_rgb[s], cv2.COLOR_RGB2GRAY)
        g1 = cv2.cvtColor(roi_frames_rgb[e], cv2.COLOR_RGB2GRAY)
        flow = cv2.calcOpticalFlowFarneback(
            g0, g1, None, pyr_scale=0.5, levels=3, winsize=15, iterations=3, poly_n=5, poly_sigma=1.2, flags=0
        )
        speed_px_sec = np.linalg.norm(flow, axis=-1) / actual_dt
        center_p50s.append(float(np.percentile(speed_px_sec[center_mask], 50.0)))
        corner_p50s.append(float(np.percentile(speed_px_sec[corner_mask], 50.0)))

    c_med = float(np.median(center_p50s)) if center_p50s else 0.0
    k_med = float(np.median(corner_p50s)) if corner_p50s else 0.0
    return {
        "step_frames": int(step),
        "pair_count": len(starts),
        "corner_p50_px_per_sec": round(k_med, 4),
        "center_p50_px_per_sec": round(c_med, 4),
        "corner_to_center_ratio": round(k_med / max(c_med, 1e-6), 4) if c_med > 1e-6 else 0.0,
    }


def audit_matched_roi_motion_and_grain(
    compare_mp4_or_pair: str | Path | tuple[Any, Any],
    inner_active_roi_norm: tuple[float, float, float, float] = (0.18, 0.18, 0.82, 0.82),
    dt_seconds: Sequence[float] = (0.10, 0.25),
    *,
    fps: float = 60.0,
    strip_letterbox: bool = True,
) -> dict[str, Any]:
    """Audit Optical Flow (`corner_p50`, `center_p50`, `corner_to_center_ratio`) & Grain (`HP / Mid-band DoG`)
    on the EXACT SAME matched Inner Active ROI for both Reference and UE, eliminating static wall & letterbox skew.
    """
    if isinstance(compare_mp4_or_pair, tuple) and len(compare_mp4_or_pair) == 2:
        ref_src, ue_src = compare_mp4_or_pair
        if isinstance(ref_src, (str, Path)):
            ref_raw, ref_pts = load_timed_frames(ref_src, assumed_fps=fps)
        else:
            ref_raw = list(ref_src)
            ref_pts = [i / max(fps, 1.0) for i in range(len(ref_raw))]

        if isinstance(ue_src, (str, Path)):
            ue_raw, ue_pts = load_timed_frames(ue_src, assumed_fps=fps)
        else:
            ue_raw = list(ue_src)
            ue_pts = [i / max(fps, 1.0) for i in range(len(ue_raw))]

        # Time-align reference frames to UE timestamps if lengths or frame rates differ
        if len(ref_raw) != len(ue_raw):
            ref_panel = [sample_vfr_frame_at_time(ref_raw, ref_pts, t, blend_vfr=True, loop_ref=True) for t in ue_pts]
            ref_pts_aligned = list(ue_pts)
        else:
            ref_panel = ref_raw
            ref_pts_aligned = ref_pts
        ue_panel = ue_raw
    else:
        if isinstance(compare_mp4_or_pair, (str, Path)):
            sbs_frames, ue_pts = load_timed_frames(compare_mp4_or_pair, assumed_fps=fps)
        else:
            sbs_frames = list(compare_mp4_or_pair)
            ue_pts = [i / max(fps, 1.0) for i in range(len(sbs_frames))]
        ref_pts_aligned = list(ue_pts)
        total_w = sbs_frames[0].shape[1]
        if total_w == 1920:
            # 959 + 2px divider (959..961) + 959
            ref_panel = [f[:, :959] for f in sbs_frames]
            ue_panel = [f[:, 961:1920] for f in sbs_frames]
        else:
            half_w = (total_w - 2) // 2
            ref_panel = [f[:, :half_w] for f in sbs_frames]
            ue_panel = [f[:, total_w - half_w :] for f in sbs_frames]

    ref_box = _detect_non_letterbox_content_box(ref_panel) if strip_letterbox else (0, 0, ref_panel[0].shape[1], ref_panel[0].shape[0])
    ue_box = _detect_non_letterbox_content_box(ue_panel) if strip_letterbox else (0, 0, ue_panel[0].shape[1], ue_panel[0].shape[0])

    # Normalize both matched inner crops to identical pixel dimensions so optical flow px/sec & DoG sigma are 1:1 comparable!
    ue_crops = _crop_inner_roi_sequence(ue_panel, ue_box, inner_active_roi_norm, target_size=None)
    matched_wh = (ue_crops[0].shape[1], ue_crops[0].shape[0])
    ref_crops = _crop_inner_roi_sequence(ref_panel, ref_box, inner_active_roi_norm, target_size=matched_wh)

    dt_reports: dict[str, Any] = {}
    for dt_val in dt_seconds:
        key = f"dt_{dt_val:.2f}s"
        ref_m = _measure_flow_center_vs_corners(ref_crops, ref_pts_aligned, float(dt_val), fps_fallback=fps)
        ue_m = _measure_flow_center_vs_corners(ue_crops, ue_pts, float(dt_val), fps_fallback=fps)
        dt_reports[key] = {
            "dt_seconds": float(dt_val),
            "ref": ref_m,
            "ue": ue_m,
            "ue_to_ref_center_p50_ratio": round(
                ue_m["center_p50_px_per_sec"] / max(ref_m["center_p50_px_per_sec"], 1e-6), 4
            )
            if ref_m["center_p50_px_per_sec"] > 1e-6
            else None,
            "ue_to_ref_corner_p50_ratio": round(
                ue_m["corner_p50_px_per_sec"] / max(ref_m["corner_p50_px_per_sec"], 1e-6), 4
            )
            if ref_m["corner_p50_px_per_sec"] > 1e-6
            else None,
        }

    ref_grain = _measure_grain_hp_over_mid_dog(ref_crops)
    ue_grain = _measure_grain_hp_over_mid_dog(ue_crops)

    return {
        "inner_active_roi_norm": [float(x) for x in inner_active_roi_norm],
        "matched_roi_resolution_px": [matched_wh[0], matched_wh[1]],
        "ref_active_panel_box": list(ref_box),
        "ue_active_panel_box": list(ue_box),
        "motion_by_dt": dt_reports,
        "particle_grain_sharpness": {
            "ref": ref_grain,
            "ue": ue_grain,
            "ue_to_ref_hp_over_mid_dog_ratio": round(
                ue_grain["hp_to_mid_dog_ratio"] / max(ref_grain["hp_to_mid_dog_ratio"], 1e-6), 4
            )
            if ref_grain["hp_to_mid_dog_ratio"] > 1e-6
            else None,
        },
    }


def main() -> int:
    ap = argparse.ArgumentParser(description="100%-Frame 1080p 4-Edge Framing Auditor, Clean 1920x1080 H.264 Compare & Matched-ROI Auditor.")
    ap.add_argument("--render", required=True, help="Rendered 1080p frame directory or .mp4")
    ap.add_argument("--ref", default="", help="Optional Reference .mov/.mp4 or frame directory for clean Side-by-Side output")
    ap.add_argument("--out-video", default="", help="Output client-clean Side-by-Side .mp4 (ZERO banners/text, 2px divider only)")
    ap.add_argument("--diagnostic-labeled-out", default="", help="Optional separate internal-only labeled diagnostic .mp4")
    ap.add_argument("--fps", type=float, default=60.0)
    ap.add_argument("--expected-width", type=int, default=1920)
    ap.add_argument("--expected-height", type=int, default=1080)
    ap.add_argument("--edge-band-px", type=int, default=4)
    ap.add_argument("--max-edge-touch", type=float, default=0.001)
    ap.add_argument("--safe-roi", default="", help="Optional normalized 'u0,v0,u1,v1' safe region to check +Z perspective leakage")
    ap.add_argument("--matched-inner-roi", default="0.18,0.18,0.82,0.82", help="Normalized 'u0,v0,u1,v1' Inner Active ROI for matched Ref-vs-UE motion & grain audit")
    ap.add_argument("--layout", choices=["horizontal_1920x1080", "full_3842x1080"], default="horizontal_1920x1080")
    ap.add_argument("--stage1-gate-json", default="", help="Optional Stage-1 gate JSON enforced via hard assert fuse")
    ap.add_argument("--hlsl-file", action="append", default=[], help="Optional HLSL source path(s) verified against Stage-1 gate hlsl_sha256")
    ap.add_argument("--out-json", default="", help="Optional JSON audit report path")
    ap.add_argument("--require-pass", action="store_true")
    args = ap.parse_args()

    if args.stage1_gate_json and assert_stage1_gate_passed is not None:
        try:
            assert_stage1_gate_passed(args.stage1_gate_json, hlsl_source_paths=args.hlsl_file or None)
        except Stage1GateFuseError as exc:
            print(f"ERROR: {exc}", file=sys.stderr)
            return 3

    ren_frames, _ = load_timed_frames(args.render, assumed_fps=args.fps)
    safe_roi = None
    if args.safe_roi:
        parts = [float(x.strip()) for x in args.safe_roi.split(",")]
        if len(parts) != 4:
            raise SystemExit("ERROR: --safe-roi must be 'u0,v0,u1,v1'")
        safe_roi = (parts[0], parts[1], parts[2], parts[3])

    framing = audit_full_sequence_framing(
        ren_frames,
        expected_width=args.expected_width,
        expected_height=args.expected_height,
        edge_band_px=args.edge_band_px,
        max_edge_touch_fraction=args.max_edge_touch,
        safe_roi_norm=safe_roi,
    )

    compare_info = None
    matched_roi_audit = None
    if args.ref and args.out_video:
        compare_info = build_clean_side_by_side_video(
            args.ref,
            args.render,
            args.out_video,
            fps=args.fps,
            layout=args.layout,
            diagnostic_labeled_out=args.diagnostic_labeled_out or None,
        )
    if args.ref and args.matched_inner_roi:
        mparts = [float(x.strip()) for x in args.matched_inner_roi.split(",")]
        if len(mparts) != 4:
            raise SystemExit("ERROR: --matched-inner-roi must be 'u0,v0,u1,v1'")
        matched_roi_audit = audit_matched_roi_motion_and_grain(
            (args.ref, args.render),
            inner_active_roi_norm=(mparts[0], mparts[1], mparts[2], mparts[3]),
            dt_seconds=(0.10, 0.25),
            fps=args.fps,
        )

    report = {
        "schema": "vfxforge.framing_and_clean_compare/v1.1",
        "framing_audit": framing,
        "clean_side_by_side": compare_info,
        "matched_roi_motion_and_grain": matched_roi_audit,
    }
    if args.out_json:
        op = Path(args.out_json).resolve()
        op.parent.mkdir(parents=True, exist_ok=True)
        op.write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8")

    print(json.dumps(report, indent=2, ensure_ascii=False))
    if args.require_pass and not framing["four_edge_full_frame_pass"]:
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
