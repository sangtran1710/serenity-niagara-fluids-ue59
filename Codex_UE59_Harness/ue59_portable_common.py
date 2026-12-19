from __future__ import annotations
import csv
import hashlib
import json
import os
import shutil
import subprocess
import time
import urllib.request
from pathlib import Path
from typing import Any

import cv2
import numpy as np

# ==============================================================================
# PORTABLE UE 5.9 HARNESS FOR CODEX (ZERO HARDCODED DRIVE LETTERS!)
# Auto-discovers UE 5.9 installation, ffmpeg, VFXForge MCP (port 19090),
# Standalone 60s CSV benchmarks, 4-camera 1080p60 capture, and 4-edge audit.
# ==============================================================================

HARNESS_DIR = Path(__file__).resolve().parent
HANDOFF_ROOT = HARNESS_DIR.parent
PROJECT_DIR = HANDOFF_ROOT / "SerenityNiagaraFluids"
UPROJECT = PROJECT_DIR / "SerenityNiagaraFluids.uproject"
REFERENCES_DIR = HANDOFF_ROOT / "References"
REF_MOV = REFERENCES_DIR / "ScreenRecording_11-08-2026 19-10-11_1.mov"
REF_BACTHOMSEN = REFERENCES_DIR / "ArtDirection_Notes_Dec19_0921AM/Instagram_DUrV0NWksl9_Cover.jpg"

RESEARCH_PKG = "/Game/VFX/SonatFlow/Research/"
TARGET_SYSTEM = RESEARCH_PKG + "NS_Research_P25_IntegratedSerenityMaster"
TARGET_MAP = RESEARCH_PKG + "L_SonatFlow_ResearchStudio_P25"
PALETTE_V16B = RESEARCH_PKG + "T_SonatFlow_SerenityMasterPalette_V16b"
PALETTE_CHK = "/Game/VFX/SonatFlow/Textures/T_SonatFlow_UVChecker"
GROUND_EMITTER = "Grid3D_FLIP_FluidControl_Emitter"
VEIL_EMITTER = "Serenity_CurlVeils"


def find_ue59_exe() -> Path:
    candidates: list[Path] = []
    if os.environ.get("UE59_EXE"):
        candidates.append(Path(os.environ["UE59_EXE"]))
    if os.environ.get("UE59_ROOT"):
        candidates.append(Path(os.environ["UE59_ROOT"]) / "Engine/Binaries/Win64/UnrealEditor.exe")
    for base in (
        r"C:\Program Files\Epic Games\UE_5.9",
        r"D:\Program Files\Epic Games\UE_5.9",
        r"D:\08_UnrealEngine\UE_5.9",
        r"E:\Epic Games\UE_5.9",
    ):
        candidates.append(Path(base) / "Engine/Binaries/Win64/UnrealEditor.exe")

    dat = Path(r"C:\ProgramData\Epic\UnrealEngineLauncher\LauncherInstalled.dat")
    if dat.exists():
        try:
            data = json.loads(dat.read_text(encoding="utf-8"))
            for app in data.get("InstallationList", []):
                if app.get("AppName") == "UE_5.9" and app.get("InstallLocation"):
                    candidates.insert(0, Path(app["InstallLocation"]) / "Engine/Binaries/Win64/UnrealEditor.exe")
        except Exception:
            pass

    for c in candidates:
        if c.exists():
            return c
    raise FileNotFoundError("Could not find UE 5.9 UnrealEditor.exe! Set UE59_ROOT or UE59_EXE environment variable.")


def find_ffmpeg() -> str:
    ff = shutil.which("ffmpeg")
    if ff:
        return ff
    raise FileNotFoundError("ffmpeg not found in PATH! Install ffmpeg (e.g. winget install Gyan.FFmpeg).")


def sha256_file(p: Path) -> str:
    h = hashlib.sha256()
    with p.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


class PortableForgeMcpClient:
    """Lightweight HTTP JSON-RPC client for VFXForge Editor MCP Server (http://127.0.0.1:19090/mcp)."""

    def __init__(self, url: str = "http://127.0.0.1:19090/mcp", timeout_s: float = 220.0):
        self.url = url
        self.timeout_s = timeout_s
        self._req_id = 0

    def _rpc(self, method: str, params: dict[str, Any]) -> Any:
        self._req_id += 1
        payload = {"jsonrpc": "2.0", "id": self._req_id, "method": method, "params": params}
        req = urllib.request.Request(
            self.url,
            data=json.dumps(payload).encode("utf-8"),
            headers={"Content-Type": "application/json", "Accept": "application/json"},
            method="POST",
        )
        with urllib.request.urlopen(req, timeout=self.timeout_s) as resp:
            body = json.loads(resp.read().decode("utf-8"))
        if "error" in body:
            raise RuntimeError(f"MCP RPC error: {body['error']}")
        return body.get("result", {})

    def call(self, toolset: str, tool: str, arguments: dict[str, Any]) -> dict[str, Any]:
        res = self._rpc("tools/call", {
            "name": "call_tool",
            "arguments": {"toolset": toolset, "tool": tool, "arguments": arguments},
        })
        if isinstance(res, dict) and "content" in res:
            for item in res["content"]:
                if item.get("type") == "text":
                    txt = item["text"]
                    try:
                        parsed = json.loads(txt)
                        if isinstance(parsed, dict) and parsed.get("isError"):
                            raise RuntimeError(f"VFXForge tool error ({toolset}.{tool}): {txt}")
                        return parsed
                    except json.JSONDecodeError:
                        return {"raw_text": txt}
        return res

    def exec_python(self, code: str) -> dict[str, Any]:
        return self.call("Python", "execute_python", {"code": code})


def get_editor_pid(port: int = 19090) -> int | None:
    pid_s = subprocess.check_output(
        ["powershell.exe", "-NoProfile", "-Command",
         f"(Get-NetTCPConnection -LocalPort {port} -State Listen -ErrorAction SilentlyContinue).OwningProcess | Select-Object -First 1"],
        text=True,
    ).strip()
    return int(pid_s) if pid_s.isdigit() else None


def close_editor_cleanly() -> None:
    subprocess.run(
        ["powershell.exe", "-NoProfile", "-Command",
         "$ps = Get-Process UnrealEditor -ErrorAction SilentlyContinue; "
         "foreach ($p in $ps) { $null = $p.CloseMainWindow(); if (-not $p.WaitForExit(15000)) { Stop-Process -Id $p.Id -Force } }"],
        check=False,
    )
    time.sleep(3.0)


def launch_persistent_editor(map_path: str = TARGET_MAP, wait_mcp: bool = True, timeout_s: int = 180) -> int:
    ue_exe = find_ue59_exe()
    proc = subprocess.Popen([str(ue_exe), str(UPROJECT), map_path, "-nop4", "-nosplash"])
    if not wait_mcp:
        return proc.pid
    t0 = time.time()
    cli = PortableForgeMcpClient(timeout_s=10.0)
    while time.time() - t0 < timeout_s:
        try:
            r = cli.exec_python("import unreal; print('MCP_READY')")
            if "MCP_READY" in json.dumps(r):
                return proc.pid
        except Exception:
            time.sleep(2.0)
    raise TimeoutError(f"UE 5.9 Editor launched (PID {proc.pid}) but MCP port 19090 did not respond within {timeout_s}s.")


def parse_csv_benchmark(csv_path: Path) -> dict[str, Any]:
    ft, gt, rt, gamt = [], [], [], []
    with csv_path.open("r", encoding="utf-8", errors="ignore") as f:
        reader = csv.DictReader(f)
        gpu_col = next((c for c in (reader.fieldnames or []) if c in ("GPUTime", "GPU", "Exclusive/GPU")), None)
        for row in reader:
            try:
                v_ft = float(row.get("FrameTime", ""))
                if 1.0 < v_ft < 1000.0:
                    ft.append(v_ft)
                    if gpu_col and row.get(gpu_col):
                        gt.append(float(row[gpu_col]))
                    if row.get("RenderThreadTime"):
                        rt.append(float(row["RenderThreadTime"]))
                    if row.get("GameThreadTime"):
                        gamt.append(float(row["GameThreadTime"]))
            except ValueError:
                continue
    arr = np.array(ft, dtype=np.float64)
    garr = np.array(gt, dtype=np.float64) if gt else arr
    mean_ms = float(np.mean(arr))
    p95_ms = float(np.percentile(arr, 95))
    p99_ms = float(np.percentile(arr, 99))
    gp95_ms = float(np.percentile(garr, 95))
    return {
        "frames": int(len(arr)),
        "frame_time_mean_ms": round(mean_ms, 3),
        "frame_time_mean_fps": round(1000.0 / mean_ms, 2),
        "frame_time_p95_ms": round(p95_ms, 3),
        "frame_time_p95_fps": round(1000.0 / p95_ms, 2),
        "frame_time_p99_ms": round(p99_ms, 3),
        "frame_time_max_ms": round(float(np.max(arr)), 3),
        "hitches_gt_50ms": int(np.sum(arr > 50.0)),
        "gpu_p95_ms": round(gp95_ms, 3),
        "gpu_p95_fps": round(1000.0 / gp95_ms, 2),
        "render_thread_mean_ms": round(float(np.mean(rt)), 3) if rt else 0.0,
        "game_thread_mean_ms": round(float(np.mean(gamt)), 3) if gamt else 0.0,
    }


def audit_all_900_4edge_clipping(mp4_path: Path, luma_thresh: int = 18) -> dict[str, Any]:
    cap = cv2.VideoCapture(str(mp4_path))
    n = 0
    tc = bc = lc = rc = 0
    mt = mb = ml = mr = 0
    while True:
        ok, fr = cap.read()
        if not ok:
            break
        n += 1
        g = cv2.cvtColor(fr, cv2.COLOR_BGR2GRAY)
        t_v = int(g[:3, :].max())
        b_v = int(g[-3:, :].max())
        l_v = int(g[:, :3].max())
        r_v = int(g[:, -3:].max())
        mt, mb, ml, mr = max(mt, t_v), max(mb, b_v), max(ml, l_v), max(mr, r_v)
        tc += int(t_v > luma_thresh)
        bc += int(b_v > luma_thresh)
        lc += int(l_v > luma_thresh)
        rc += int(r_v > luma_thresh)
    cap.release()
    return {
        "frames_checked": n,
        "top_edge_clipped_frames": tc,
        "bot_edge_clipped_frames": bc,
        "left_edge_clipped_frames": lc,
        "right_edge_clipped_frames": rc,
        "total_4edge_clipped_frames": tc + bc + lc + rc,
        "max_edge_luma": {"top": mt, "bot": mb, "left": ml, "right": mr},
    }
