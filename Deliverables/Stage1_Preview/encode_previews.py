"""Verify PNGs against the UE manifests, encode at native cadence and decode each MP4."""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess

import cv2

ROOT = Path(__file__).resolve().parent
FFMPEG = shutil.which("ffmpeg")
if not FFMPEG:
    import imageio_ffmpeg
    FFMPEG = imageio_ffmpeg.get_ffmpeg_exe()


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def export(folder, name):
    manifest = json.loads((folder / "CaptureManifest.json").read_text())
    frames = manifest["frames"]
    hashes = []
    for index, frame in enumerate(frames):
        png = folder / f"frame_{index:04d}.png"
        hashes.append(digest(png))
        if (hashes[-1] != frame["sha256"] or frame["frame_index"] != index
                or frame["sim_tick"] != frames[0]["sim_tick"] + index):
            raise ValueError(f"Bad frame or tick at {png}")
    if abs(manifest["dt"] - 1/60) > 1e-9:
        raise ValueError("Expected 60 Hz input")
    video = ROOT / name
    subprocess.run([FFMPEG, "-loglevel", "error", "-y", "-framerate", "60",
                    "-i", str(folder / "frame_%04d.png"), "-frames:v", str(len(frames)),
                    "-c:v", "libx264", "-preset", "medium", "-crf", "15", "-pix_fmt",
                    "yuv420p", "-movflags", "+faststart", str(video)], check=True)
    cap = cv2.VideoCapture(str(video))
    fps = cap.get(cv2.CAP_PROP_FPS)
    count = 0
    changes = []
    previous = None
    edge = 0
    while True:
        ok, image = cap.read()
        if not ok:
            break
        if image.shape[:2] != (manifest["height"], manifest["width"]):
            raise ValueError("Unexpected decoded size")
        edge = max(edge, int(image[[0,-1],:].max()), int(image[:,[0,-1]].max()))
        if previous is not None:
            changes.append(float(cv2.absdiff(previous, image).mean()))
        previous = image
        count += 1
    cap.release()
    if count != len(frames) or abs(fps-60) > 0.001:
        raise ValueError("Unexpected decoded count or cadence")
    return dict(asset=manifest["asset_path"], sha256=digest(video), verified_pngs=count,
                unique_pngs=len(set(hashes)), decoded_frames=count, fps=fps,
                seconds=count/fps, width=manifest["width"], height=manifest["height"],
                max_decoded_border_rgb=edge, mean_adjacent_decoded_delta_8bit=sum(changes)/len(changes),
                first_png_sha256=hashes[0], last_png_sha256=hashes[-1])


if __name__ == "__main__":
    clips = {}
    for src, name in [(ROOT / "V15_3x4", "V15_3x4_Preview.mp4"),
                      (ROOT.parent / "Stage1_P25N_Proof_Active", "Stage1_P25N_Proof_Active.mp4")]:
        clips[name] = export(src, name)
        print(name, clips[name], flush=True)
    (ROOT / "checks.json").write_text(json.dumps(clips, indent=2) + "\n")
