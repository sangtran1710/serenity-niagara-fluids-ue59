#!/usr/bin/env python3
"""Bookmark 4.2 (v1.1) — Real-Time Wall-Clock UE5 `-game` 60s CSV Profiler Runner & Parser.

Key production guarantees (v1.1):
  1. Hard Stage-1 Gate Fuse (`assert_stage1_gate_passed`): Refuses to launch a multi-minute Standalone `-game`
     run unless 100% of Stage-1 fast gates + recursive `pass_flags` are strictly `True` AND `hlsl_sha256` matches.
  2. Real-time wall-clock D3D12 invocation (NEVER uses `-Benchmark` or `-BenchmarkSeconds`, which force fixed-dt
     and distort real wall-clock FPS!):
     - Passes `-NoVSync -csvGpuStats -ExitAfterCsvProfiling`
     - Comma-separated `-ExecCmds="r.VSync 0, r.GPUCsvStatsEnabled 1, ..., CsvProfile EXITONCOMPLETION, CsvProfile Start"`
     - Frame-scheduled `-csvExecCmds="<stop_frame>:CsvProfile Stop,<stop_frame+6>:Quit"` so `CsvProfile Stop`
       always flushes RenderThread `GPUTime` columns and the `[Startup]`/`CaptureDuration` CSV footer cleanly BEFORE `Quit`.
  3. Pre-flight GPU Contention Guard (`detect_gpu_process_contention`): Detects any concurrent `UnrealEditor.exe`
     or heavy D3D12 DCC holding the GPU and blocks/warns before benchmark pollution occurs.
  4. Headroom-Aware Certification (`--safety-headroom-ms 0.50`): Distinguishes `PASS_WITH_HEADROOM` vs
     `MARGINAL_AT_RISK` (`0 <= target_p95_ms - measured_p95_ms < 0.50 ms`) vs `FAIL`.
"""

from __future__ import annotations

import argparse
import csv
import io
import json
import os
import subprocess
import sys
import time
from pathlib import Path
from typing import Any, Sequence

import numpy as np

_SUITE_ROOT = Path(__file__).resolve().parents[1]
_LINT_DIR = _SUITE_ROOT / "ue-plugin" / "VFXForge" / "Tools" / "PhysicsLint"
if str(_LINT_DIR) not in sys.path:
    sys.path.insert(0, str(_LINT_DIR))

from stage1_gate_fuse import Stage1GateFuseError, assert_stage1_gate_passed  # noqa: E402


_COLUMN_ALIASES: dict[str, tuple[str, ...]] = {
    "frame_time_ms": ("FrameTime", "FrameTime (ms)", "Total", "Frame"),
    "gpu_time_ms": ("GPUTime", "GPU", "RHI/GPUTime", "GPU/Total", "Exclusive/GPU"),
    "render_thread_time_ms": ("RenderThreadTime", "RenderThread", "RTTime", "Exclusive/RenderThread"),
    "game_thread_time_ms": ("GameThreadTime", "GameThread", "GTTime", "Exclusive/GameThread"),
}

_GPU_CONTENTION_IMAGE_NAMES = {
    "unrealeditor.exe",
    "unrealeditor-cmd.exe",
    "embergen.exe",
    "illugen.exe",
    "houdini.exe",
    "houdinifx.exe",
    "houdinicore.exe",
}


def _resolve_column(headers: list[str], aliases: tuple[str, ...]) -> str | None:
    lower_map = {h.strip().lower(): h for h in headers if h}
    for cand in aliases:
        if cand.lower() in lower_map:
            return lower_map[cand.lower()]
    return None


def _compute_series_stats(values_ms: np.ndarray) -> dict[str, Any]:
    arr = np.asarray(values_ms, dtype=np.float64)
    arr = arr[np.isfinite(arr) & (arr > 0.0)]
    if arr.size == 0:
        return {
            "sample_count": 0,
            "mean_ms": None,
            "p50_ms": None,
            "p95_ms": None,
            "p99_ms": None,
            "max_ms": None,
            "hitches_gt_33_3ms": 0,
            "hitches_gt_50_0ms": 0,
        }
    return {
        "sample_count": int(arr.size),
        "mean_ms": round(float(np.mean(arr)), 4),
        "p50_ms": round(float(np.percentile(arr, 50.0)), 4),
        "p95_ms": round(float(np.percentile(arr, 95.0)), 4),
        "p99_ms": round(float(np.percentile(arr, 99.0)), 4),
        "max_ms": round(float(np.max(arr)), 4),
        "hitches_gt_33_3ms": int(np.sum(arr > 33.3333)),
        "hitches_gt_50_0ms": int(np.sum(arr > 50.0)),
    }


def detect_gpu_process_contention(
    process_rows: Sequence[dict[str, Any]] | None = None,
    ignore_pids: set[int] | None = None,
) -> dict[str, Any]:
    """Check whether another `UnrealEditor.exe` or heavy D3D12 DCC process is currently occupying the GPU."""
    ignored = set(ignore_pids or set())
    ignored.add(os.getpid())

    rows: list[dict[str, Any]] = []
    if process_rows is not None:
        rows = list(process_rows)
    elif os.name == "nt":
        try:
            proc = subprocess.run(
                ["tasklist", "/FO", "CSV", "/NH"],
                capture_output=True,
                text=True,
                timeout=10.0,
                check=False,
            )
            if proc.returncode == 0 and proc.stdout:
                for parsed in csv.reader(io.StringIO(proc.stdout)):
                    if len(parsed) >= 2:
                        name = parsed[0].strip()
                        try:
                            pid = int(parsed[1].strip())
                        except ValueError:
                            continue
                        rows.append({"name": name, "pid": pid})
        except Exception:
            pass
    else:
        try:
            proc = subprocess.run(["ps", "-eo", "pid,comm"], capture_output=True, text=True, timeout=5.0, check=False)
            for line in (proc.stdout or "").splitlines()[1:]:
                parts = line.strip().split(None, 1)
                if len(parts) == 2 and parts[0].isdigit():
                    rows.append({"name": Path(parts[1]).name, "pid": int(parts[0])})
        except Exception:
            pass

    conflicts: list[dict[str, Any]] = []
    has_unreal_editor = False
    for r in rows:
        pid = int(r.get("pid", -1))
        if pid in ignored:
            continue
        name = str(r.get("name", "")).strip()
        lname = name.lower()
        if lname in _GPU_CONTENTION_IMAGE_NAMES or lname.startswith("unrealeditor"):
            conflicts.append({"name": name, "pid": pid})
            if lname.startswith("unrealeditor"):
                has_unreal_editor = True

    return {
        "contention_detected": len(conflicts) > 0,
        "concurrent_unreal_editor_detected": has_unreal_editor,
        "conflicting_processes": conflicts,
    }


def parse_ue_csv_profile(
    csv_path: str | Path,
    *,
    build_configuration: str = "Development -game",
    warmup_frames: int = 1,
    target_p95_frame_ms: float = 16.67,
    safety_headroom_ms: float = 0.50,
    max_allowed_hitches_50ms: int = 0,
) -> dict[str, Any]:
    """Parse a UE5 `CsvProfiler` `.csv` into warmup vs steady-state stats + headroom certification."""
    path = Path(csv_path).resolve()
    if not path.is_file():
        raise FileNotFoundError(f"CSV profile not found: {path}")

    footer_metadata: dict[str, str] = {}
    csv_footer_flushed = False

    with path.open("r", encoding="utf-8-sig", newline="") as f:
        raw_rows = list(csv.reader(f))

    if not raw_rows:
        raise ValueError(f"CSV '{path.name}' is empty.")

    headers = [h.strip() for h in raw_rows[0]]
    resolved_cols = {
        metric: _resolve_column(headers, aliases)
        for metric, aliases in _COLUMN_ALIASES.items()
    }
    if resolved_cols["frame_time_ms"] is None:
        raise ValueError(f"CSV '{path.name}' does not contain a recognized FrameTime column. Headers: {headers[:20]}")

    col_indices: dict[str, int | None] = {
        key: (headers.index(col) if col is not None and col in headers else None)
        for key, col in resolved_cols.items()
    }
    ft_idx = col_indices["frame_time_ms"]
    assert ft_idx is not None

    raw_series: dict[str, list[float]] = {k: [] for k in _COLUMN_ALIASES}
    for row in raw_rows[1:]:
        if not row:
            continue
        first_tok = row[0].strip()
        # UE5 FinalizeCsvFile() writes a metadata footer row starting with `[Startup]` or key-value pairs after frame rows
        if first_tok.startswith("[") and first_tok.endswith("]"):
            csv_footer_flushed = True
            for i in range(1, len(row) - 1, 2):
                k = row[i].strip()
                v = row[i + 1].strip()
                if k:
                    footer_metadata[k] = v
            continue

        if ft_idx >= len(row):
            continue
        ft_raw = row[ft_idx].strip()
        if not ft_raw:
            continue
        try:
            ft_val = float(ft_raw)
        except ValueError:
            # Non-numeric trailing metadata row
            if len(row) >= 2:
                csv_footer_flushed = True
                footer_metadata[first_tok] = row[1].strip()
            continue

        if not np.isfinite(ft_val) or ft_val <= 0.0:
            continue
        raw_series["frame_time_ms"].append(ft_val)

        for key in ("gpu_time_ms", "render_thread_time_ms", "game_thread_time_ms"):
            c_idx = col_indices[key]
            if c_idx is not None and c_idx < len(row):
                cell = row[c_idx].strip()
                try:
                    val = float(cell)
                    if np.isfinite(val) and val >= 0.0:
                        raw_series[key].append(val)
                except ValueError:
                    pass

    total_frames = len(raw_series["frame_time_ms"])
    if total_frames == 0:
        raise ValueError(f"CSV '{path.name}' contained 0 valid numeric frame rows.")

    w_cut = max(1, min(int(warmup_frames), max(1, total_frames - 1))) if total_frames > 1 else 0

    ft_all = np.asarray(raw_series["frame_time_ms"], dtype=np.float64)
    ft_warmup = ft_all[:w_cut] if w_cut > 0 else ft_all[:1]
    ft_steady = ft_all[w_cut:] if total_frames > w_cut else ft_all
    wall_clock_duration_s = float(np.sum(ft_all) / 1000.0)
    if "CaptureDuration" in footer_metadata:
        try:
            wall_clock_duration_s = float(footer_metadata["CaptureDuration"])
        except ValueError:
            pass

    metrics_steady: dict[str, Any] = {}
    for key, vals in raw_series.items():
        arr = np.asarray(vals, dtype=np.float64)
        steady_slice = arr[w_cut:] if arr.size > w_cut else arr
        metrics_steady[key] = _compute_series_stats(steady_slice)

    ft_stats = metrics_steady["frame_time_ms"]
    gpu_stats = metrics_steady["gpu_time_ms"]
    gpu_time_flushed = bool(resolved_cols["gpu_time_ms"] is not None and gpu_stats["sample_count"] > 0)

    mean_fps = (1000.0 / ft_stats["mean_ms"]) if ft_stats["mean_ms"] and ft_stats["mean_ms"] > 0 else 0.0
    worst_k = max(1, int(np.ceil(0.01 * ft_steady.size)))
    worst_1pct_mean_ms = float(np.mean(np.sort(ft_steady)[-worst_k:]))
    one_pct_low_fps = (1000.0 / worst_1pct_mean_ms) if worst_1pct_mean_ms > 0 else 0.0

    hitches_50 = int(ft_stats["hitches_gt_50_0ms"])
    p95_ft = float(ft_stats["p95_ms"] or 1e9)
    target_ms = float(target_p95_frame_ms)
    headroom_req_ms = max(0.0, float(safety_headroom_ms))
    measured_headroom_ms = round(target_ms - p95_ft, 4)

    p95_pass = p95_ft <= target_ms
    hitch_pass = hitches_50 <= int(max_allowed_hitches_50ms)
    overall_pass = bool(p95_pass and hitch_pass)

    if not overall_pass:
        verdict_status = "FAIL"
    elif measured_headroom_ms < headroom_req_ms:
        verdict_status = "MARGINAL_AT_RISK"
    else:
        verdict_status = "PASS_WITH_HEADROOM"

    return {
        "schema": "vfxforge.standalone_csv_benchmark/v1.1",
        "csv_path": str(path),
        "build_configuration": build_configuration,
        "timing_mode": "realtime_wall_clock_novsync",
        "resolution": [1920, 1080],
        "total_recorded_frames": total_frames,
        "wall_clock_capture_seconds": round(wall_clock_duration_s, 3),
        "csv_footer_flushed": csv_footer_flushed,
        "gpu_time_column_flushed": gpu_time_flushed,
        "footer_metadata": footer_metadata,
        "warmup_frames_excluded": int(w_cut),
        "steady_state_frames": int(ft_steady.size),
        "frame_0_warmup_ms": round(float(ft_all[0]), 4),
        "warmup_max_ms": round(float(np.max(ft_warmup)), 4) if ft_warmup.size else None,
        "resolved_csv_columns": resolved_cols,
        "steady_state_summary": {
            "mean_fps": round(mean_fps, 2),
            "one_percent_low_fps": round(one_pct_low_fps, 2),
            "worst_one_percent_mean_ms": round(worst_1pct_mean_ms, 4),
            **metrics_steady,
        },
        "certification": {
            "target_p95_frame_ms": target_ms,
            "safety_headroom_ms": headroom_req_ms,
            "measured_p95_headroom_ms": measured_headroom_ms,
            "max_allowed_hitches_gt_50ms": int(max_allowed_hitches_50ms),
            "p95_frame_time_pass": bool(p95_pass),
            "zero_hitches_gt_50ms_pass": bool(hitch_pass),
            "headroom_pass": bool(overall_pass and measured_headroom_ms >= headroom_req_ms),
            "verdict_status": verdict_status,
            "overall_benchmark_pass": overall_pass,
        },
    }


def build_standalone_command(
    editor_or_game_exe: str | Path,
    uproject_path: str | Path | None,
    map_path: str,
    duration_seconds: float = 60.0,
    cameras: list[str] | None = None,
    *,
    capture_frames: int | None = None,
    expected_fps_estimate: float = 120.0,
) -> list[str]:
    """Construct clean real-time wall-clock 1080p D3D12 Standalone `-game` CSV profiling command line.

    Verified against UE 5.8 `CsvProfiler.cpp:1063,4309,5098,5204` and `ParseExecCommands.cpp:28`:
      - NEVER passes `-Benchmark` or `-BenchmarkSeconds` (which force fixed-dt and corrupt real wall-clock FPS).
      - Enables `-NoVSync -csvGpuStats -ExitAfterCsvProfiling`.
      - Uses comma-separated `-ExecCmds` to disable VSync, enable GPU CSV stats, switch to initial camera, and start capture.
      - Schedules `CsvProfile Stop` strictly BEFORE `Quit` via `-csvExecCmds` so RenderThread `GPUTime` and CSV footer flush 100%.
    """
    exe = str(Path(editor_or_game_exe).resolve())
    cmd: list[str] = [exe]
    if uproject_path:
        cmd.append(str(Path(uproject_path).resolve()))
    if map_path:
        cmd.append(map_path)

    clean_cams = [c.strip() for c in (cameras or []) if c.strip()]
    stop_frame = (
        max(60, int(capture_frames))
        if capture_frames is not None and capture_frames > 0
        else max(120, int(round(max(1.0, float(duration_seconds)) * max(30.0, float(expected_fps_estimate)))))
    )

    # ParseExecCommands.cpp:28 splits -ExecCmds on commas `,`
    exec_parts = ["r.VSync 0", "r.GPUCsvStatsEnabled 1"]
    if clean_cams:
        exec_parts.append(f"ViewActor {clean_cams[0]}")
    exec_parts.extend(["CsvProfile EXITONCOMPLETION", "CsvProfile Start"])

    # CsvProfiler.cpp:5204 schedules frame-accurate commands; CsvProfile Stop runs 6 frames before backup Quit
    csv_frame_cmds: list[str] = []
    if len(clean_cams) > 1:
        segment = max(1, stop_frame // len(clean_cams))
        for idx in range(1, len(clean_cams)):
            switch_f = min(stop_frame - 2, idx * segment)
            csv_frame_cmds.append(f"{switch_f}:ViewActor {clean_cams[idx]}")
    csv_frame_cmds.append(f"{stop_frame}:CsvProfile Stop")
    csv_frame_cmds.append(f"{stop_frame + 6}:Quit")

    cmd.extend(
        [
            "-game",
            "-ResX=1920",
            "-ResY=1080",
            "-windowed",
            "-NoVSync",
            "-d3d12",
            "-csvGpuStats",
            "-ExitAfterCsvProfiling",
            "-Nosplash",
            "-NOP4",
            "-Unattended",
            f"-ExecCmds={', '.join(exec_parts)}",
            f"-csvExecCmds={','.join(csv_frame_cmds)}",
        ]
    )
    return cmd


def main() -> int:
    ap = argparse.ArgumentParser(description="Real-Time Wall-Clock UE5 Standalone 1080p 60s CSV Profiler Runner & Parser.")
    ap.add_argument("--parse-csv", help="Parse an existing UE5 CsvProfiler .csv file without launching Unreal")
    ap.add_argument("--editor-exe", help="Path to UnrealEditor.exe (for `Development -game`) or packaged Shipping `.exe`")
    ap.add_argument("--uproject", help="Path to .uproject (omit when running a packaged Shipping executable)")
    ap.add_argument("--map", default="", help="Map path or name to load in -game")
    ap.add_argument("--cameras", default="", help="Optional comma-separated camera actor names")
    ap.add_argument("--duration-seconds", type=float, default=60.0)
    ap.add_argument("--capture-frames", type=int, default=0, help="Optional explicit capture frame count before CsvProfile Stop")
    ap.add_argument("--expected-fps", type=float, default=120.0, help="Estimated unlocked FPS used to size real-time capture_frames = duration * expected_fps")
    ap.add_argument("--build-config", default="Development -game", help="Explicit label, e.g. 'Development -game' or 'Shipping'")
    ap.add_argument("--warmup-frames", type=int, default=60, help="Initial warmup frames excluded from steady-state stats (frame 0 always logged separately)")
    ap.add_argument("--target-p95-ms", type=float, default=16.67)
    ap.add_argument("--safety-headroom-ms", type=float, default=0.50, help="Headroom margin (ms) below target-p95-ms required for PASS_WITH_HEADROOM vs MARGINAL_AT_RISK")
    ap.add_argument("--max-hitches-50ms", type=int, default=0)
    ap.add_argument("--stage1-gate-json", help="Path to Stage-1 gate JSON (required before launching Standalone -game unless --allow-unverified-stage1)")
    ap.add_argument("--hlsl-file", action="append", default=[], help="Optional HLSL source path(s) verified against Stage-1 hlsl_sha256")
    ap.add_argument("--allow-unverified-stage1", action="store_true", help="Bypass Stage-1 fuse ONLY for standalone infra tests")
    ap.add_argument("--allow-concurrent-gpu", action="store_true", help="Warn instead of blocking if another UnrealEditor.exe or D3D12 DCC is open")
    ap.add_argument("--out-json", help="Optional output report JSON path")
    ap.add_argument("--require-pass", action="store_true")
    ap.add_argument("--require-headroom", action="store_true", help="Require PASS_WITH_HEADROOM (treat MARGINAL_AT_RISK as non-zero exit)")
    args = ap.parse_args()

    contention = None
    if args.parse_csv:
        report = parse_ue_csv_profile(
            args.parse_csv,
            build_configuration=args.build_config,
            warmup_frames=args.warmup_frames,
            target_p95_frame_ms=args.target_p95_ms,
            safety_headroom_ms=args.safety_headroom_ms,
            max_allowed_hitches_50ms=args.max_hitches_50ms,
        )
    else:
        if not args.allow_unverified_stage1:
            if not args.stage1_gate_json:
                print(
                    "ERROR: Stage-1 Hard Fuse requires --stage1-gate-json with 100% Stage-1 flags == True before launching Standalone -game.",
                    file=sys.stderr,
                )
                return 3
            try:
                assert_stage1_gate_passed(args.stage1_gate_json, hlsl_source_paths=args.hlsl_file or None)
            except Stage1GateFuseError as exc:
                print(f"ERROR: {exc}", file=sys.stderr)
                return 3

        if not args.editor_exe:
            print("ERROR: Provide either --parse-csv <file.csv> or --editor-exe <UnrealEditor.exe>.", file=sys.stderr)
            return 2

        contention = detect_gpu_process_contention()
        if contention["contention_detected"]:
            msg = (
                "GPU CONTENTION DETECTED — Active D3D12/DCC processes would skew Standalone CSV GPUTime/FrameTime: "
                + ", ".join(f"{p['name']}(PID={p['pid']})" for p in contention["conflicting_processes"])
            )
            if not args.allow_concurrent_gpu:
                print(f"ERROR: {msg}. Close the conflicting process or pass --allow-concurrent-gpu to force with warning.", file=sys.stderr)
                return 4
            print(f"WARNING: {msg}", file=sys.stderr)

        proj_dir = Path(args.uproject).resolve().parent if args.uproject else Path(args.editor_exe).resolve().parent
        csv_dir = proj_dir / "Saved" / "Profiling" / "CSV"
        before_csvs = set(csv_dir.glob("*.csv")) if csv_dir.is_dir() else set()

        cams = [c.strip() for c in args.cameras.split(",") if c.strip()] if args.cameras else None
        cmd = build_standalone_command(
            args.editor_exe,
            args.uproject,
            args.map,
            args.duration_seconds,
            cams,
            capture_frames=(args.capture_frames if args.capture_frames > 0 else None),
            expected_fps_estimate=args.expected_fps,
        )
        t_start = time.time()
        subprocess.run(cmd, check=False, timeout=max(240.0, args.duration_seconds * 4.0))

        candidates = [
            p for p in (csv_dir.glob("*.csv") if csv_dir.is_dir() else [])
            if p not in before_csvs and p.stat().st_mtime >= t_start - 1.0
        ]
        if not candidates:
            print(f"ERROR: Standalone run finished but no new .csv was written under {csv_dir}", file=sys.stderr)
            return 2
        newest_csv = max(candidates, key=lambda p: p.stat().st_mtime)
        report = parse_ue_csv_profile(
            newest_csv,
            build_configuration=args.build_config,
            warmup_frames=args.warmup_frames,
            target_p95_frame_ms=args.target_p95_ms,
            safety_headroom_ms=args.safety_headroom_ms,
            max_allowed_hitches_50ms=args.max_hitches_50ms,
        )
        report["gpu_contention_preflight"] = contention

    if args.out_json:
        out_p = Path(args.out_json).resolve()
        out_p.parent.mkdir(parents=True, exist_ok=True)
        out_p.write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8")

    print(json.dumps(report, indent=2, ensure_ascii=False))
    if args.require_headroom and report["certification"]["verdict_status"] != "PASS_WITH_HEADROOM":
        return 2
    if args.require_pass and not report["certification"]["overall_benchmark_pass"]:
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
