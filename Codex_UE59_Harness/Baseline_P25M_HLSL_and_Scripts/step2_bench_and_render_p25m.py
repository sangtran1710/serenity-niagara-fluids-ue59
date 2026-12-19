from __future__ import annotations
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

import cv2
import numpy as np

P25_DIR = Path(__file__).resolve().parent
P24_DIR = P25_DIR.parent / "Phase24_ChatGPT_FineArtPolish"
P23_DIR = P25_DIR.parent / "Phase23_V019cCurl_On_P21rGround"
LINT_DIR = Path(r"D:\03_TechArt\VFXForge-Suite\ue-plugin\VFXForge\Tools\PhysicsLint")
sys.path[:0] = [str(P25_DIR), str(P24_DIR), str(P23_DIR), str(LINT_DIR)]

from p25_common import *
import stage1_gate_fuse as s1_fuse
import step1_build_p25l_and_gates as s1_l
import step1_build_p25m_and_gates as s1_m
import step2_p24a_render_bench_and_board as s2
import step2_p25_bench_render_and_board as s2_25
import step2_p25d_bench_render_and_board as s2_25d
import step2_p25e_bench_render_and_board as s2_25e
import step2_p25i_bench_render_and_board as s2_25i

V16B_PAL_PKG = "/Game/VFX/SonatFlow/Research/T_SonatFlow_SerenityMasterPalette_V16b"
REF_REC_MOV = ROOT / "References/ScreenRecording_11-08-2026 19-10-11_1.mov"
REF_BACTHOMSEN = ROOT / "References/ArtDirection_Notes_Dec19_0921AM/Instagram_DUrV0NWksl9_Cover.jpg"
CLEAN_COMPARE_SCRIPT = Path(r"C:\Users\ADMIN\.gemini\antigravity\brain\92b84691-f719-4387-8e67-b3aa3b06ddbd\scratch\build_clean_ref_vs_p25g.py")
COMPARE_MP4 = OUT / "Compare_DanceOfSerenity_Ref_vs_UE58_1080p60.mp4"

MGC_P25M = s1_m.MGC_P25M
GRAIN_P25M = s1_m.GRAIN_P25M
PBD_RAD_P25M = s1_m.PBD_RAD_P25M

P25M_EXTRA_PARAMS = (
    f'("PaletteMip", 0.0), ("PBDCollisionRadius", {PBD_RAD_P25M:.2f}), '
    '("BoxHalfExtentX", 120.0), ("BoxHalfExtentY", 120.0), '
    '("HeroFormationScale", 1.0), ("FadeOutDurationScale", 1.0), ("GroundDepthWave", 1.0)'
)


def _encode_mp4_crf15(frames_fmt: str, out_mp4: Path, fps: int = 60) -> None:
    cmd = [
        s2.FFMPEG, "-y", "-framerate", str(fps),
        "-i", frames_fmt,
        "-c:v", "libx264", "-preset", "medium", "-crf", "15",
        "-pix_fmt", "yuv420p", "-movflags", "+faststart",
        str(out_mp4),
    ]
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
    assert out_mp4.exists() and out_mp4.stat().st_size > 80_000, f"MP4 encoding failed: {out_mp4}"


def run_seq_capture_p25m(
    name: str,
    cam: str,
    total_ticks: int,
    stride: int = 1,
    e1_gs: float = GRAIN_P25M,
    e1_vis_flag: float = 1.0,
    e2_scale: float = 1.0,
) -> Path:
    """Capture Standalone 1920x1080 60fps frames for SO, 3Q, or SIDE (CineCamera_SideView)."""
    cdir = OUT / f"_tmp_{name}"
    if cdir.exists():
        shutil.rmtree(cdir)
    cdir.mkdir(parents=True, exist_ok=True)
    code = (
        s2.SEQ_CAPTURE_P24A
        .replace('("MineralGrainContrast", 0.55)', f'("MineralGrainContrast", {MGC_P25M:.2f})')
        .replace('("PaletteMip", 0.0)', f'{P25M_EXTRA_PARAMS}, ("TipTaperStrength", {e1_vis_flag:.2f})')
        .replace(
            'active_cam = cam_so if view_mode == "SO" else cam_3q',
            'cam_side = next((c for c in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.CineCameraActor) if "SideView" in c.get_actor_label()), cam_3q)\n'
            'active_cam = cam_so if view_mode == "SO" else (cam_side if view_mode == "SIDE" else cam_3q)'
        )
        .replace("WARMUP_TICKS = 6", "WARMUP_TICKS = 24")
        .replace("L_SonatFlow_ResearchStudio_P24", "L_SonatFlow_ResearchStudio_P25")
    )
    init_py = cdir / "init_cap.py"
    init_py.write_text(code, encoding="utf-8")
    env = dict(
        os.environ,
        P24_OUT_DIR=str(cdir),
        P24_VIEW=cam,
        P24_ASSET=P25_TARGET,
        P24_PALETTE=V16B_PAL_PKG,
        P24_TOTAL_TICKS=str(total_ticks),
        P24_STRIDE=str(stride),
        P24_E1_GS=str(e1_gs),
        P24_E2_SCALE=str(e2_scale),
    )
    print(f"  Capturing {name} (cam={cam} ticks={total_ticks} stride={stride} e1_gs={e1_gs} e1_vis={e1_vis_flag} e2_scale={e2_scale})...", flush=True)
    subprocess.run([
        str(UE_EXE), str(UPROJECT), P25_MAP,
        "-game", "-ResX=1920", "-ResY=1080", "-windowed", "-forceres",
        "-NoVSync", "-nosound", "-unattended", "-nop4", "-nosplash", "-d3d12",
        "-UseFixedTimeStep", "-FPS=60",
        f"-AbsLog={cdir / 'cap.log'}", f"-ExecCmds=py {init_py.as_posix()}",
    ], env=env, check=True, timeout=1400)
    err = cdir / "capture_error.txt"
    if err.exists():
        raise RuntimeError(err.read_text(encoding="utf-8"))
    return cdir


def _run_bench_p25m_60s() -> dict:
    prof_dir = PROJECT / "Saved/Profiling/CSV"
    btag = f"P25m_Bench_{int(time.time())}"
    t_start = time.time() - 1.0
    bdir = OUT / "_tmp_bench_P25m"
    if bdir.exists():
        shutil.rmtree(bdir)
    bdir.mkdir(parents=True, exist_ok=True)
    code = (
        s2.BENCH_60S_P24A
        .replace('("MineralGrainContrast", 0.55)', f'("MineralGrainContrast", {MGC_P25M:.2f})')
        .replace('("PaletteMip", 0.0)', f'{P25M_EXTRA_PARAMS}, ("TipTaperStrength", 1.0)')
        .replace('("GrainSize", 1.16)', f'("GrainSize", {GRAIN_P25M:.2f})')
        .replace('state = {"phase": "warmup_3q", "t0": time.monotonic(), "handle": None}', 'state = {"phase": "warmup_3q", "t0": time.monotonic(), "wticks": 0, "handle": None}')
        .replace('if elapsed >= 4.0:', 'state["wticks"] += 1\n            if elapsed >= (20.0 if ph == "warmup_3q" else 6.0) and state["wticks"] >= (600 if ph == "warmup_3q" else 180):')
        .replace('state["phase"] = "warmup_so"\n                state["t0"] = now', 'state["phase"] = "warmup_so"\n                state["t0"] = now\n                state["wticks"] = 0')
        .replace("L_SonatFlow_ResearchStudio_P24", "L_SonatFlow_ResearchStudio_P25")
    )
    init_py = bdir / "init_bench.py"
    init_py.write_text(code, encoding="utf-8")
    meta_p = bdir / "meta.json"
    env = dict(
        os.environ,
        P24_ASSET=P25_TARGET,
        P24_PALETTE=V16B_PAL_PKG,
        P24_TAG=btag,
        P24_SECONDS="60.0",
        P24_WARMUP_JSON=str(meta_p),
    )
    print(f"\n=== STEP 2A: P25M 2x60s Standalone 1920x1080 CSV Benchmark (3Q + SO, Editor closed, Grain={GRAIN_P25M}, PBD={PBD_RAD_P25M}, MGC={MGC_P25M}) ===", flush=True)
    try:
        subprocess.run([
            str(UE_EXE), str(UPROJECT), P25_MAP,
            "-game", "-ResX=1920", "-ResY=1080", "-windowed", "-forceres",
            "-NoVSync", "-nosound", "-unattended", "-nop4", "-nosplash", "-d3d12",
            f"-AbsLog={bdir / 'bench.log'}", f"-ExecCmds=py {init_py.as_posix()}",
        ], env=env, check=True, timeout=480)
        err = meta_p.with_suffix(".error")
        if err.exists():
            raise RuntimeError(err.read_text(encoding="utf-8"))
        meta = json.loads(meta_p.read_text(encoding="utf-8"))
        recent = sorted([p for p in prof_dir.glob("*.csv") if p.stat().st_mtime >= t_start], key=lambda p: p.stat().st_mtime)
        assert len(recent) >= 2, f"Expected 2 new CSVs in {prof_dir}, found {recent}"
        out_3q = OUT / "P25m_Bench_3Quarter_60s.csv"
        out_so = OUT / "P25m_Bench_StraightOn_60s.csv"
        shutil.copy2(recent[-2], out_3q)
        shutil.copy2(recent[-1], out_so)
    finally:
        shutil.rmtree(bdir, ignore_errors=True)
    r_3q = s2_25e._parse_csv_exact_ft_and_gpu(out_3q)
    r_so = s2_25e._parse_csv_exact_ft_and_gpu(out_so)
    res = {
        "meta": meta,
        "3q": r_3q,
        "so": r_so,
        "passed_mean_60fps_both": (r_3q["frame_time_mean_fps"] >= 60.0) and (r_so["frame_time_mean_fps"] >= 60.0),
        "zero_hitches_gt_50ms": (r_3q["hitches_gt_50ms"] == 0) and (r_so["hitches_gt_50ms"] == 0),
    }
    print(f"  P25M 3Q: Mean={r_3q['frame_time_mean_fps']} FPS | FT P95={r_3q['frame_time_p95_fps']} FPS ({r_3q['frame_time_p95_ms']} ms) | GPU P95={r_3q['raw_csv_gputime_p95_ms']} ms | Max={r_3q['frame_time_max_ms']} ms | Hitches>50ms={r_3q['hitches_gt_50ms']}", flush=True)
    print(f"  P25M SO: Mean={r_so['frame_time_mean_fps']} FPS | FT P95={r_so['frame_time_p95_fps']} FPS ({r_so['frame_time_p95_ms']} ms) | GPU P95={r_so['raw_csv_gputime_p95_ms']} ms | Max={r_so['frame_time_max_ms']} ms | Hitches>50ms={r_so['hitches_gt_50ms']}", flush=True)
    return res


def verify_runtime_contracts_live(m: SafeP25Client, pid: int) -> dict:
    """Verify (1) User.ColorTexture LiveSwap with 0 sim reset and (2) Pure Black (0,0,0) zero-lift contract (max_rgb == 0.0)."""
    r = ue(m, pid, f"""
def _run():
    import unreal, json, gc
    w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    hero = next(a for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.NiagaraActor) if a.niagara_component and a.niagara_component.get_asset())
    nc = hero.niagara_component
    tex_v16b = unreal.load_asset("{V16B_PAL_PKG}")
    tex_chk  = unreal.load_asset("{PALETTE_CHK}")
    tex_blk  = unreal.load_asset("/Engine/EngineResources/Black")
    if tex_blk is None:
        tex_blk = unreal.RenderingLibrary.create_render_target2d(w, 16, 16)
        unreal.RenderingLibrary.clear_render_target2d(w, tex_blk, unreal.LinearColor(0.0, 0.0, 0.0, 1.0))
    assert tex_v16b is not None and tex_blk is not None, "Missing V16b or Black texture"

    def _bind_tex(t_obj):
        if hasattr(unreal.NiagaraFunctionLibrary, "set_texture_object"):
            unreal.NiagaraFunctionLibrary.set_texture_object(nc, "User.ColorTexture", t_obj)
        nc.set_variable_texture("User.ColorTexture", t_obj)

    nc.set_force_solo(True)
    nc.set_age_update_mode(unreal.NiagaraAgeUpdateMode.TICK_DELTA_TIME)
    nc.set_variable_float("User.ColorMode", 2.0)
    nc.set_variable_float("User.EnableBrightnessNorm", 1.0)
    nc.set_variable_float("User.ColorBrightnessNorm", 0.20)
    nc.set_variable_float("User.MineralGrainContrast", {MGC_P25M:.2f})
    _bind_tex(tex_v16b)
    nc.activate(True)
    nc.reinitialize_system()
    nc.advance_simulation(60, 1.0 / 60.0)

    params = unreal.NiagaraSimCacheCreateParameters()
    params.attribute_capture_mode = unreal.NiagaraSimCacheAttributeCaptureMode.EXPLICIT_ATTRIBUTES
    params.explicit_capture_attributes = [
        "{GROUND_EMITTER}.Particles.PhaseAge",
        "{GROUND_EMITTER}.Particles.Color",
        "{VEIL_EMITTER}.Particles.Position",
        "{VEIL_EMITTER}.Particles.Color",
    ]

    def probe_state():
        c = unreal.NiagaraSimCacheFunctionLibrary.create_niagara_sim_cache(w)
        c = unreal.NiagaraSimCacheFunctionLibrary.capture_niagara_sim_cache_immediate(c, params, nc, False, 1.0 / 60.0)
        pa_g = c.read_float_attribute("PhaseAge", "{GROUND_EMITTER}", 0)
        cur_age = float(pa_g[0]) if len(pa_g) > 0 else -1.0
        pos_arr = c.read_position_attribute("Position", "{VEIL_EMITTER}", True, 0)
        c1 = c.read_color_attribute("Color", "{GROUND_EMITTER}", 0)
        c2 = c.read_color_attribute("Color", "{VEIL_EMITTER}", 0)
        s1 = max(1, len(c1) // 2000)
        s2 = max(1, len(c2) // 2000)
        m1 = max((max(c1[k].r, c1[k].g, c1[k].b) for k in range(0, len(c1), s1)), default=-1.0)
        m2 = max((max(c2[k].r, c2[k].g, c2[k].b) for k in range(0, len(c2), s2)), default=-1.0)
        return cur_age, int(len(pos_arr)), float(m1), float(m2)

    a0, n0, _, _ = probe_state()

    # 1. LiveSwap to pure black (0,0,0) with ColorMode=2.0 -> MUST stay 0 reset AND exact (0,0,0) zero-lift!
    _bind_tex(tex_blk)
    nc.advance_simulation(15, 1.0 / 60.0)
    a1, n1, blk_m1, blk_m2 = probe_state()

    # 2. LiveSwap to Stripe/Checker -> back to V16b with 0 reset
    nc.set_variable_float("User.ColorMode", 1.0)
    if tex_chk:
        _bind_tex(tex_chk)
    nc.advance_simulation(15, 1.0 / 60.0)
    a2, n2, _, _ = probe_state()

    nc.set_variable_float("User.ColorMode", 2.0)
    _bind_tex(tex_v16b)
    nc.advance_simulation(15, 1.0 / 60.0)
    a3, n3, v16_m1, v16_m2 = probe_state()

    nc.set_force_solo(False)
    nc.reinitialize_system()
    gc.collect()

    no_reset = (a1 > a0 + 0.15) and (a2 > a1 + 0.15) and (a3 > a2 + 0.15) and (n1 > 100000) and (n3 > 100000)
    blk_zero_lift = (blk_m1 <= 1e-5) and (blk_m2 <= 1e-5) and (v16_m1 > 0.3) and (v16_m2 > 0.3)
    print("CONTRACTS_JSON:" + json.dumps({{
        "ages": [round(a0, 3), round(a1, 3), round(a2, 3), round(a3, 3)],
        "e2_counts": [n0, n1, n2, n3],
        "zero_sim_reset": bool(no_reset),
        "solid_black_max_rgb_e1": round(blk_m1, 6),
        "solid_black_max_rgb_e2": round(blk_m2, 6),
        "v16b_max_rgb_e1": round(v16_m1, 4),
        "v16b_max_rgb_e2": round(v16_m2, 4),
        "pure_black_zero_lift_pass": bool(blk_zero_lift),
    }}))
_run()
""")
    out = r.get("output", "")
    line = next(l for l in out.splitlines() if "CONTRACTS_JSON:" in l)
    res = json.loads(line.split("CONTRACTS_JSON:", 1)[1])
    print(f"  Runtime Contracts (LiveSwap + Pure Black 0,0,0): {json.dumps(res)}", flush=True)
    return res


def main():
    guard_p25()
    t0 = time.time()

    gate_path = OUT / "P25m_Stage1_FastGate.json"
    fuse_res = s1_fuse.assert_stage1_gate_passed(gate_path, hlsl_source_paths=[OUT / "p25m_hlsl.py"])
    print(f"=== [STAGE-1 FUSE VERIFIED {len(fuse_res['pass_flags'])}/{len(fuse_res['pass_flags'])}] {json.dumps(fuse_res['pass_flags'])} ===", flush=True)
    stage1_rep = json.loads(gate_path.read_text(encoding="utf-8"))
    expected_sha = stage1_rep["sha256"]
    live_sha = sha256_file(PROJECT / "Content/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster.uasset")
    assert live_sha == expected_sha, f"Asset SHA drift before Stage 2: {live_sha} != {expected_sha}"

    # Verify LiveSwap + Pure Black (0,0,0) contract on open Editor BEFORE closing for Stage 2A benchmarks
    if get_editor_pid() is not None:
        m_pre, pid_pre = client()
        contracts_pre = verify_runtime_contracts_live(m_pre, pid_pre)
        assert contracts_pre["zero_sim_reset"], f"LiveSwap failed: {contracts_pre}"
        assert contracts_pre["pure_black_zero_lift_pass"], f"Pure black (0,0,0) zero-lift contract FAILED: {contracts_pre}"
    else:
        contracts_pre = None

    close_editor_cleanly()
    rx0, ry0, rx1, ry1 = 581, 159, 1337, 916

    # STEP 2A: 2x60s Standalone CSV Benchmark FIRST (0 GPU contention)
    bench = _run_bench_p25m_60s()
    assert bench["passed_mean_60fps_both"], f"Mean FPS < 60.0! 3Q={bench['3q']['frame_time_mean_fps']} SO={bench['so']['frame_time_mean_fps']}"
    assert bench["zero_hitches_gt_50ms"], f"Hitches > 50ms detected! {bench}"

    stills = OUT / "_tmp_stills_P25m"
    if stills.exists():
        shutil.rmtree(stills)
    stills.mkdir(parents=True, exist_ok=True)

    # STEP 2B-1: Render P25m_01_StraightOn_1080p60_15s.mp4 + P25m_03_TipCloseup_2x_1080p60_11s.mp4 (CRF 15, yuv420p, 0 banners)
    so_dir = run_seq_capture_p25m("P25m_SO", "SO", total_ticks=900, stride=1, e1_gs=GRAIN_P25M, e1_vis_flag=1.0, e2_scale=1.0)
    ft_dir = OUT / "_tmp_P25m_Tip2x"
    try:
        so_mp4 = OUT / "P25m_01_StraightOn_1080p60_15s.mp4"
        _encode_mp4_crf15((so_dir / "SO_%04d.png").as_posix(), so_mp4, fps=60)
        print(f"  Encoded {so_mp4.name} ({so_mp4.stat().st_size / 1e6:.2f} MB)", flush=True)

        im_mid = cv2.imread(str(so_dir / "SO_0450.png"))
        ext_so_roi = cv2.cvtColor(im_mid[200:880, 1380:1860], cv2.COLOR_BGR2GRAY)
        ext_so_mean = round(float(np.mean(ext_so_roi)), 3)
        ext_so_std = round(float(np.std(ext_so_roi)), 3)

        for kf in (300, 600, 780):
            shutil.copy2(so_dir / f"SO_{kf:04d}.png", stills / f"P25m_SO_{kf:04d}.png")

        # Smooth cinema-grade 2x tracking TipCloseup (660 frames = 11s @ 60fps, 800x450 -> 1920x1080 Lanczos4, 0 banners)
        if ft_dir.exists():
            shutil.rmtree(ft_dir)
        ft_dir.mkdir(parents=True, exist_ok=True)
        cw, ch = 800, 450
        cx_cur = float((rx0 + rx1) * 0.5)
        cy_cur = float((ry0 + ry1) * 0.5)
        for k in range(660):
            tk = 150 + k
            im = cv2.imread(str(so_dir / f"SO_{tk:04d}.png"))
            box_g = cv2.cvtColor(im[ry0:ry1, rx0:rx1], cv2.COLOR_BGR2GRAY)
            ed = np.abs(cv2.Sobel(box_g, cv2.CV_32F, 1, 1, ksize=3)) * (box_g > 110)
            if np.sum(ed) > 1000.0:
                ys_g, xs_g = np.mgrid[0:box_g.shape[0], 0:box_g.shape[1]]
                s_ed = float(np.sum(ed))
                tgt_x = float(np.sum(xs_g * ed) / s_ed) + rx0
                tgt_y = float(np.sum(ys_g * ed) / s_ed) + ry0
                cx_cur = 0.96 * cx_cur + 0.04 * tgt_x
                cy_cur = 0.96 * cy_cur + 0.04 * tgt_y
            x0 = int(round(np.clip(cx_cur - cw * 0.5, rx0 - 22, rx1 - cw + 22)))
            y0 = int(round(np.clip(cy_cur - ch * 0.5, ry0, ry1 - ch)))
            crop = im[y0:y0 + ch, x0:x0 + cw]
            up = cv2.resize(crop, (1920, 1080), interpolation=cv2.INTER_LANCZOS4)
            cv2.imwrite(str(ft_dir / f"FT_{k:04d}.png"), up)
            if k in (270, 450):
                cv2.imwrite(str(stills / f"P25m_Tip_{k:04d}.png"), up)
        tip_mp4 = OUT / "P25m_03_TipCloseup_2x_1080p60_11s.mp4"
        _encode_mp4_crf15((ft_dir / "FT_%04d.png").as_posix(), tip_mp4, fps=60)
        print(f"  Encoded {tip_mp4.name} ({tip_mp4.stat().st_size / 1e6:.2f} MB)", flush=True)
    finally:
        shutil.rmtree(so_dir, ignore_errors=True)
        shutil.rmtree(ft_dir, ignore_errors=True)
        print("  [Disk Hygiene] Deleted P25m SO & Tip2x raw PNGs", flush=True)

    edge_audit = s2_25i._audit_all_900_4edge_clipping(OUT / "P25m_01_StraightOn_1080p60_15s.mp4")
    print(f"  P25M 900-Frame 4-Edge Audit: {json.dumps(edge_audit)}", flush=True)
    assert edge_audit["total_4edge_clipped_frames"] == 0, f"4-edge clipping detected: {edge_audit}"

    # STEP 2B-2: Render P25m_02_3Quarter_1080p60_15s.mp4 (CRF 15, yuv420p, 0 banners)
    q3_dir = run_seq_capture_p25m("P25m_3Q", "3Q", total_ticks=900, stride=1, e1_gs=GRAIN_P25M, e1_vis_flag=1.0, e2_scale=1.0)
    try:
        q3_mp4 = OUT / "P25m_02_3Quarter_1080p60_15s.mp4"
        _encode_mp4_crf15((q3_dir / "3Q_%04d.png").as_posix(), q3_mp4, fps=60)
        print(f"  Encoded {q3_mp4.name} ({q3_mp4.stat().st_size / 1e6:.2f} MB)", flush=True)

        q3_mid = cv2.imread(str(q3_dir / "3Q_0600.png"))
        ext_3q_l = cv2.cvtColor(q3_mid[20:260, 20:320], cv2.COLOR_BGR2GRAY)
        ext_3q_r = cv2.cvtColor(q3_mid[20:260, 1600:1900], cv2.COLOR_BGR2GRAY)
        ext_3q_mean = round(float(max(np.mean(ext_3q_l), np.mean(ext_3q_r))), 4)
        ext_3q_std = round(float(max(np.std(ext_3q_l), np.std(ext_3q_r))), 4)
        for kf in (450, 600, 780):
            shutil.copy2(q3_dir / f"3Q_{kf:04d}.png", stills / f"P25m_3Q_{kf:04d}.png")
    finally:
        shutil.rmtree(q3_dir, ignore_errors=True)
        print("  [Disk Hygiene] Deleted P25m 3Q raw PNGs", flush=True)

    # STEP 2B-3: Render P25m_04_SideView_1080p60_15s.mp4 (900 frames from CineCamera_SideView, CRF 15, 0 banners)
    side_dir = run_seq_capture_p25m("P25m_SIDE", "SIDE", total_ticks=900, stride=1, e1_gs=GRAIN_P25M, e1_vis_flag=1.0, e2_scale=1.0)
    try:
        side_mp4 = OUT / "P25m_04_SideView_1080p60_15s.mp4"
        _encode_mp4_crf15((side_dir / "SIDE_%04d.png").as_posix(), side_mp4, fps=60)
        print(f"  Encoded {side_mp4.name} ({side_mp4.stat().st_size / 1e6:.2f} MB)", flush=True)
        for kf in (450, 600, 780):
            shutil.copy2(side_dir / f"SIDE_{kf:04d}.png", stills / f"P25m_SIDE_{kf:04d}.png")
    finally:
        shutil.rmtree(side_dir, ignore_errors=True)
        print("  [Disk Hygiene] Deleted P25m SIDE raw PNGs", flush=True)

    # STEP 2C-1: Clean Side-by-Side Compare (ZERO text headers / version labels, 2px neutral divider only!)
    print(f"\n=== STEP 2C: Running clean Ref-vs-UE58 compare builder ({CLEAN_COMPARE_SCRIPT}) ===", flush=True)
    subprocess.run([sys.executable, str(CLEAN_COMPARE_SCRIPT)], check=True, timeout=300)
    assert COMPARE_MP4.exists() and COMPARE_MP4.stat().st_size > 500_000, f"Missing {COMPARE_MP4}"

    # STEP 2C-2: Optical Flow & 0.25s Block-Match vs Reference Video
    cap_r = cv2.VideoCapture(str(REF_REC_MOV))
    rw, rh = int(cap_r.get(cv2.CAP_PROP_FRAME_WIDTH)), int(cap_r.get(cv2.CAP_PROP_FRAME_HEIGHT))
    cap_r.release()
    ref_roi = (114.0 / rw, 530.0 / rh, 1054.0 / rw, 1470.0 / rh)
    p25m_roi = (rx0 / 1920.0, ry0 / 1080.0, rx1 / 1920.0, ry1 / 1080.0)
    bm_ref = s2_25d._measure_block_match_025s(REF_REC_MOV, ref_roi, start_s=2.0, dur_s=10.0)
    bm_p25m = s2_25d._measure_block_match_025s(OUT / "P25m_01_StraightOn_1080p60_15s.mp4", p25m_roi, start_s=2.0, dur_s=10.0)
    bm_ref.pop("heat", None)
    bm_p25m.pop("heat", None)

    # STEP 2C-3: Assemble P25m_vs_Ref_Board.png (High-Res 3x3 from Final 1080p60 MP4s)
    so_300 = cv2.imread(str(stills / "P25m_SO_0300.png"))
    so_600 = cv2.imread(str(stills / "P25m_SO_0600.png"))
    so_780 = cv2.imread(str(stills / "P25m_SO_0780.png"))
    q3_600 = cv2.imread(str(stills / "P25m_3Q_0600.png"))
    side_600 = cv2.imread(str(stills / "P25m_SIDE_0600.png"))
    tip_450 = cv2.imread(str(stills / "P25m_Tip_0450.png"))

    sc_m = stage1_rep["simcache_metrics"]
    vis_m = stage1_rep["visual_1080p_metrics"]
    bn = s2_25._banner
    tw, th = 640, 540

    ref_t1 = s1_l._extract_ref_compare_tile(COMPARE_MP4, 180, (tw, th))
    ref_t2 = s1_l._extract_ref_compare_tile(COMPARE_MP4, 540, (tw, th))
    bac_tile = s1_m._crop_bacthomsen(REF_BACTHOMSEN, (tw, th))

    r1 = np.hstack([
        bn(ref_t1, "1. REF Dance of Serenity (t=3.0s | Organic Continuum)", (52, 34, 16)),
        bn(bac_tile, "2. REF @bacthomsen 4K (Unified Mineral Grain & Cloth)", (52, 34, 16)),
        bn(cv2.resize(so_300[ry0:ry1, rx0:rx1], (tw, th), interpolation=cv2.INTER_AREA), f"3. FINAL P25M SO t=5.0s | 4Clip={edge_audit['total_4edge_clipped_frames']}/900 | E1/PBD={sc_m['ground_grain_to_pbd_diameter_ratio']}", (16, 46, 26)),
    ])
    r2 = np.hstack([
        bn(ref_t2, "4. REF Dance of Serenity (t=9.0s | Sculptural Curls)", (52, 34, 16)),
        bn(cv2.resize(so_600[ry0:ry1, rx0:rx1], (tw, th), interpolation=cv2.INTER_AREA), f"5. FINAL P25M SO t=10.0s | HeroRatio={sc_m['hero_vs_companion_height_ratio']}x | zp99={sc_m['zp99_cm']}cm", (16, 46, 26)),
        bn(cv2.resize(so_780[ry0:ry1, rx0:rx1], (tw, th), interpolation=cv2.INTER_AREA), f"6. FINAL P25M SO t=13.0s | Fade={sc_m['fade_duration_s']}s | G_C2={vis_m['curl_interior_seethrough_pct']}%", (16, 46, 26)),
    ])
    r3 = np.hstack([
        bn(cv2.resize(q3_600[100:980, 220:1700], (tw, th), interpolation=cv2.INTER_AREA), f"7. FINAL P25M 3/4 t=10s | 3Q={bench['3q']['frame_time_mean_fps']} SO={bench['so']['frame_time_mean_fps']} FPS | 0 Hitch", (18, 42, 46)),
        bn(cv2.resize(side_600[80:980, 120:1800], (tw, th), interpolation=cv2.INTER_AREA), f"8. FINAL P25M SIDE VIEW t=10s | GroundZStd={sc_m['ground_z_std_cm']}cm | 0 Caves", (22, 36, 52)),
        bn(cv2.resize(tip_450, (tw, th), interpolation=cv2.INTER_AREA), f"9. FINAL P25M TipCloseup 2x | Gap={vis_m['high_canopy_gap_pct']}% | Seam dE={sc_m['G_F_root_seam_dE2000_median']}", (28, 38, 48)),
    ])
    board_path = OUT / "P25m_vs_Ref_Board.png"
    cv2.imwrite(str(board_path), np.vstack([r1, r2, r3]))
    shutil.rmtree(stills, ignore_errors=True)
    print(f"\n  Saved Final Board -> {board_path}", flush=True)

    # STEP 2C-4: Relaunch 1 clean UnrealEditor on P25 map, verify LiveSwap + Pure Black (0,0,0) & 34/34 locks
    new_pid = launch_persistent_editor(P25_MAP)
    m_live, pid_live = client()
    contracts_post = verify_runtime_contracts_live(m_live, pid_live)
    assert contracts_post["zero_sim_reset"] and contracts_post["pure_black_zero_lift_pass"], f"Post-relaunch contract failed: {contracts_post}"
    locks = guard_p25()
    assert locks["all_unchanged"], f"Locks broken: {locks}"

    # Clean any stray _tmp* directories
    for p in OUT.glob("_tmp*"):
        if p.is_dir():
            shutil.rmtree(p, ignore_errors=True)

    report = {
        "tag": "P25M_Final",
        "asset": P25_TARGET,
        "map": P25_MAP,
        "palette": V16B_PAL_PKG,
        "spawn_rate": stage1_rep["spawn_rate"],
        "grain_size": GRAIN_P25M,
        "pbd_radius": PBD_RAD_P25M,
        "mgc": MGC_P25M,
        "sha256": expected_sha,
        "stage1_fuse_pass_flags": fuse_res["pass_flags"],
        "simcache_metrics": sc_m,
        "stage1_visual_1080p_metrics": vis_m,
        "stage_and_cameras": stage1_rep["stage_and_cameras"],
        "runtime_contracts": {
            "pre_stage2_contracts": contracts_pre,
            "post_relaunch_contracts": contracts_post,
            "pure_black_exterior_so": {"mean": ext_so_mean, "std": ext_so_std, "pass": (ext_so_mean <= 0.15 and ext_so_std <= 0.65)},
            "pure_black_exterior_3q": {"mean": ext_3q_mean, "std": ext_3q_std, "pass": (ext_3q_mean <= 0.15 and ext_3q_std <= 0.65)},
            "locks_34_of_34": bool(locks["all_unchanged"]),
            "live_editor_pid": new_pid,
        },
        "render_gates": {
            "edge_clipping_900f_4edge_audit": edge_audit,
            "motion_025s_block_match_ref_vs_p25m": {
                "ref_video": bm_ref,
                "p25m_straight_on": bm_p25m,
            },
            "standalone_60s_bench": bench,
        },
        "final_summary": {
            "total_live_mean": sc_m["Total_live_particles_mean"],
            "e1_live_mean": sc_m["E1_particles_mean"],
            "e2_live_mean": sc_m["E2_valid_particles_mean"],
            "zp99_cm": sc_m["zp99_cm"],
            "hero_vs_companion_height_ratio": sc_m["hero_vs_companion_height_ratio"],
            "ground_grain_to_pbd_diameter_ratio": sc_m["ground_grain_to_pbd_diameter_ratio"],
            "e2_body_grain_median_cm": sc_m["e2_body_grain_median_cm"],
            "ground_z_std_cm": sc_m["ground_z_std_cm"],
            "ground_vz_p75_cm_s": sc_m["ground_vz_p75_cm_s"],
            "fade_duration_s": sc_m["fade_duration_s"],
            "high_bulb_return_pct": sc_m["high_bulb_return_pct"],
            "low_vortex_recirc_pct": sc_m["low_vortex_recirc_pct"],
            "seam_dE2000": sc_m["G_F_root_seam_dE2000_median"],
            "G_D3_max_abs_autocorr": sc_m["G_D3_max_abs_autocorr"],
            "curl_interior_seethrough_pct": vis_m["curl_interior_seethrough_pct"],
            "high_canopy_gap_pct": vis_m["high_canopy_gap_pct"],
            "iso_e1_bald_pct": vis_m["iso_e1_bald_t10"]["bald_pct"],
            "aspect_3x4_measured_ratio": vis_m["aspect_3x4_measured_ratio"],
            "four_edge_clip_900f": edge_audit["total_4edge_clipped_frames"],
            "fps_3q_mean_p95": [bench["3q"]["frame_time_mean_fps"], bench["3q"]["frame_time_p95_fps"]],
            "fps_so_mean_p95": [bench["so"]["frame_time_mean_fps"], bench["so"]["frame_time_p95_fps"]],
            "zero_hitches_gt_50ms": bench["zero_hitches_gt_50ms"],
            "liveswap_zero_reset": contracts_post["zero_sim_reset"],
            "pure_black_zero_lift_pass": contracts_post["pure_black_zero_lift_pass"],
            "pure_black_exterior_3q": [ext_3q_mean, ext_3q_std],
            "block_match_025s_ref_vs_p25m": [bm_ref["block_match_025s_px_mean"], bm_p25m["block_match_025s_px_mean"]],
        },
        "outputs_mb": {
            f: round((OUT / f).stat().st_size / (1024 * 1024), 2)
            for f in (
                "P25m_01_StraightOn_1080p60_15s.mp4",
                "P25m_02_3Quarter_1080p60_15s.mp4",
                "P25m_04_SideView_1080p60_15s.mp4",
                "P25m_03_TipCloseup_2x_1080p60_11s.mp4",
                "Compare_DanceOfSerenity_Ref_vs_UE58_1080p60.mp4",
                "P25m_vs_Ref_Board.png",
            )
            if (OUT / f).exists()
        },
        "phase25_folder_total_mb": folder_size_mb(OUT),
        "elapsed_seconds": round(time.time() - t0, 1),
    }
    dump("P25m_GateMetrics_Report.json", report)
    print(f"\n=== P25M STAGE 2 COMPLETE! Folder={report['phase25_folder_total_mb']} MB | Editor PID={new_pid} | 34/34 locks={locks['all_unchanged']} ===", flush=True)
    print(json.dumps(report["final_summary"], indent=2), flush=True)


if __name__ == "__main__":
    main()
