from __future__ import annotations
import argparse
import shutil
import subprocess
from pathlib import Path
import cv2
import numpy as np

# ==============================================================================
# CLEAN VFR-SAFE SIDE-BY-SIDE BUILDER (STRICT 0 TEXT HEADERS / VERSION BANNERS!)
# Left: Dance of Serenity (1168x1168 crop, exact CAP_PROP_POS_MSEC VFR timing)
# Right: UE 5.9 Straight-On 1080p60 render (center 960x1080)
# Center: Clean 2px neutral divider at x=959..961
# ==============================================================================

TOOLS_DIR = Path(__file__).resolve().parent
HANDOFF_ROOT = TOOLS_DIR.parents[1]
DEFAULT_REF = HANDOFF_ROOT / "References/ScreenRecording_11-08-2026 19-10-11_1.mov"


def get_ref_time_frames(mov_path: Path) -> tuple[list[float], list[np.ndarray]]:
    cap = cv2.VideoCapture(str(mov_path))
    ts_list: list[float] = []
    fr_list: list[np.ndarray] = []
    while True:
        ok, fr = cap.read()
        if not ok:
            break
        t_ms = cap.get(cv2.CAP_PROP_POS_MSEC)
        sq = fr[416:1584, 0:1168].copy()
        ts_list.append(t_ms / 1000.0)
        fr_list.append(sq)
    cap.release()
    if ts_list:
        t0 = ts_list[0]
        ts_list = [max(0.0, t - t0) for t in ts_list]
        if ts_list[-1] < 1.0:
            dur = len(fr_list) / 40.5670665
            ts_list = [i * (dur / max(1, len(fr_list) - 1)) for i in range(len(fr_list))]
    return ts_list, fr_list


def sample_ref_at(t_sec: float, ts_list: list[float], fr_list: list[np.ndarray]) -> np.ndarray:
    t_clamped = min(max(t_sec, ts_list[0]), ts_list[-1])
    idx = int(np.searchsorted(ts_list, t_clamped, side="left"))
    if idx <= 0:
        return fr_list[0]
    if idx >= len(fr_list):
        return fr_list[-1]
    t_prev, t_next = ts_list[idx - 1], ts_list[idx]
    if t_next - t_prev < 1e-4:
        return fr_list[idx]
    alpha = (t_clamped - t_prev) / (t_next - t_prev)
    return fr_list[idx - 1] if alpha < 0.5 else fr_list[idx]


def build_clean_compare(ue_so_mp4: Path, out_mp4: Path, ref_mov: Path = DEFAULT_REF) -> None:
    ts_ref, fr_ref = get_ref_time_frames(ref_mov)
    t_offset = 1.0 if ts_ref[-1] >= 16.0 else max(0.0, ts_ref[-1] - 15.0)

    cap_ue = cv2.VideoCapture(str(ue_so_mp4))
    n_ue = int(cap_ue.get(cv2.CAP_PROP_FRAME_COUNT))
    assert n_ue == 900, f"Expected 900 frames in {ue_so_mp4}, got {n_ue}"
    ok0, ue0 = cap_ue.read()
    assert ok0
    bg_bgr = np.median(ue0[20:80, 20:80], axis=(0, 1)).astype(np.uint8)
    cap_ue.set(cv2.CAP_PROP_POS_FRAMES, 0)

    ref_sz = 960
    y_pad = (1080 - ref_sz) // 2
    ffmpeg_bin = shutil.which("ffmpeg")
    assert ffmpeg_bin, "ffmpeg not found in PATH"

    out_mp4.parent.mkdir(parents=True, exist_ok=True)
    proc = subprocess.Popen([
        ffmpeg_bin, "-y", "-loglevel", "error",
        "-f", "rawvideo", "-vcodec", "rawvideo", "-pix_fmt", "bgr24",
        "-s", "1920x1080", "-r", "60", "-i", "-",
        "-c:v", "libx264", "-preset", "medium", "-crf", "16",
        "-pix_fmt", "yuv420p", "-movflags", "+faststart", str(out_mp4),
    ], stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)

    left_canvas = np.tile(bg_bgr, (1080, 960, 1))
    for i in range(n_ue):
        ok, f_ue = cap_ue.read()
        if not ok:
            break
        f_r = sample_ref_at(t_offset + (i / 60.0), ts_ref, fr_ref)
        f_r_scaled = cv2.resize(f_r, (ref_sz, ref_sz), interpolation=cv2.INTER_AREA)
        left = left_canvas.copy()
        left[y_pad:y_pad + ref_sz, 0:ref_sz] = f_r_scaled
        right = f_ue[:, 480:1440]
        frame = np.hstack([left, right])
        frame[:, 959:961] = np.array([38, 40, 44], dtype=np.uint8)
        proc.stdin.write(frame.tobytes())

    cap_ue.release()
    proc.stdin.close()
    _, err = proc.communicate()
    assert proc.returncode == 0, err.decode("utf-8", errors="ignore")
    print(f"DONE_CLEAN_REF_COMPARE: {out_mp4} ({out_mp4.stat().st_size / (1024*1024):.2f} MB)")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--ue-so", required=True, type=Path, help="Path to UE 5.9 Straight-On 1080p60 15s MP4 (900 frames)")
    ap.add_argument("--out", required=True, type=Path, help="Output path for clean Compare MP4 (0 text banners)")
    ap.add_argument("--ref", default=DEFAULT_REF, type=Path, help="Path to Dance of Serenity reference .mov")
    args = ap.parse_args()
    build_clean_compare(args.ue_so, args.out, args.ref)
