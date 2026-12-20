from __future__ import annotations
import hashlib
import json
import shutil
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

import cv2
import numpy as np

P25_DIR = Path(__file__).resolve().parent
P24_DIR = P25_DIR.parent / "Phase24_ChatGPT_FineArtPolish"
P23_DIR = P25_DIR.parent / "Phase23_V019cCurl_On_P21rGround"
P15_DIR = P25_DIR.parent / "Phase15_CohesiveLaminarMaster"
LINT_DIR = Path(r"D:\03_TechArt\VFXForge-Suite\ue-plugin\VFXForge\Tools\PhysicsLint")
sys.path[:0] = [str(P25_DIR), str(P24_DIR), str(P23_DIR), str(P15_DIR), str(LINT_DIR)]

from p25_common import *
import p25n_hlsl
import step1_build_p25j_and_gates as s1_j
import step1_build_p25l_and_gates as s1_l
import build_p15_cohesive_laminar as z
import niagara_hlsl_physics_lint as phys_lint
import stage1_gate_fuse as s1_fuse

V16B_PAL_PKG = "/Game/VFX/SonatFlow/Research/T_SonatFlow_SerenityMasterPalette_V16b"
MGC_P25N = 0.36
GRAIN_P25N = 1.08
PBD_RAD_P25N = 0.55
SKY_P25N = 2.6500
FRONT_FILL_P25N = 2.8500
RAKING_KEY_P25N = 15.2000
SPAWN_RATE_P25N = 498000.0
REST_Z_P25N = 17.50

REF_0921_DIR = ROOT / "References/ArtDirection_Notes_Dec19_0921AM"
REF_BACTHOMSEN = REF_0921_DIR / "Instagram_DUrV0NWksl9_Cover.jpg"
REF_DENEME_MP4 = REF_0921_DIR / "Deneme.mp4"
COMPARE_MP4 = OUT / "Compare_DanceOfSerenity_Ref_vs_UE58_1080p60.mp4"


def _ensure_p25m_user_params(m: SafeP25Client, an: str) -> list[str]:
    """Ensure the 5 new Phase 25M exposed User parameters exist on NS_Research_P25_IntegratedSerenityMaster."""
    insp = m.call("Niagara", "inspect_niagara_system", {"asset_path": P25_TARGET, "max_modules": 500})
    existing = {p.get("name") for p in insp.get("user_parameters", [])}
    desired = [
        ("User.BoxHalfExtentX", 120.0),
        ("User.BoxHalfExtentY", 120.0),
        ("User.HeroFormationScale", 1.0),
        ("User.FadeOutDurationScale", 1.0),
        ("User.GroundDepthWave", 1.0),
    ]
    added = []
    for pname, pval in desired:
        if pname not in existing:
            try:
                res = m.call("Niagara", "add_niagara_user_parameter", {
                    "asset_path": P25_TARGET,
                    "param_name": pname,
                    "param_type": "float",
                    "value": float(pval),
                    "save_asset": False,
                    "analysis_id": an,
                })
                if res.get("success"):
                    added.append(pname)
            except RuntimeError as e:
                if "PARAMETER_ALREADY_EXISTS" in str(e):
                    continue
                raise
    return added


def _setup_p25m_stage_and_side_camera(m: SafeP25Client, pid: int) -> dict:
    """Configure lighting, P25N exposed parameters on Hero actor, and persistent CineCamera_SideView on L_SonatFlow_ResearchStudio_P25."""
    r = ue(m, pid, f"""
def _run():
    import unreal, json, gc
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if "{P25_MAP}" not in w.get_path_name():
        assert les.load_level("{P25_MAP}"), "Failed to load {P25_MAP}"
        w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    assert "{P25_MAP}" in w.get_path_name(), f"Wrong map open: {{w.get_path_name()}}"
    log = {{}}

    for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.SkyLight):
        lc = a.light_component
        lc.set_intensity({SKY_P25N:.4f})
        log["sky"] = {{"label": a.get_actor_label(), "val": {SKY_P25N:.4f}}}

    for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.DirectionalLight):
        lc = a.light_component
        if lc.cast_shadows:
            lc.set_intensity({RAKING_KEY_P25N:.4f})
            a.set_actor_rotation(unreal.Rotator(pitch=-38.0, yaw=6.0, roll=0.0), False)
            log["raking_key"] = {{"label": a.get_actor_label(), "val": {RAKING_KEY_P25N:.4f}}}
        else:
            lc.set_intensity({FRONT_FILL_P25N:.4f})
            a.set_actor_rotation(unreal.Rotator(pitch=-62.0, yaw=180.0, roll=130.0), False)
            log["front_fill"] = {{"label": a.get_actor_label(), "val": {FRONT_FILL_P25N:.4f}}}

    # Find or create persistent CineCamera_SideView looking horizontally across 240cm bed + up to 115cm spires
    cam_side = None
    for c in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.CineCameraActor):
        if "SideView" in c.get_actor_label():
            cam_side = c
            break
    if cam_side is None:
        cam_side = eas.spawn_actor_from_class(unreal.CineCameraActor, unreal.Vector(-395.0, 0.0, 56.0), unreal.Rotator(pitch=-3.0, yaw=0.0, roll=0.0))
        cam_side.set_actor_label("CineCamera_SideView")
    else:
        cam_side.set_actor_location_and_rotation(unreal.Vector(-395.0, 0.0, 56.0), unreal.Rotator(pitch=-3.0, yaw=0.0, roll=0.0), False, False)
    cc = cam_side.get_cine_camera_component()
    fb = cc.filmback
    fb.sensor_width = 36.0
    fb.sensor_height = 20.25
    cc.filmback = fb
    cc.current_focal_length = 50.0
    cc.current_aperture = 22.0
    fs = cc.focus_settings
    fs.focus_method = unreal.CameraFocusMethod.DISABLE
    cc.focus_settings = fs
    log["side_camera"] = {{
        "label": cam_side.get_actor_label(),
        "loc": [-395.0, 0.0, 56.0],
        "rot": [-3.0, 0.0, 0.0],
        "focal_length": 50.0,
    }}

    sys_obj = unreal.load_asset("{P25_TARGET}")
    tex_v16b = unreal.load_asset("{V16B_PAL_PKG}")
    assert sys_obj and tex_v16b, "Missing P25_TARGET or V16b palette!"
    for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.NiagaraActor):
        nc = a.niagara_component
        if nc and (nc.get_asset() or "Hero" in a.get_actor_label() or "Serenity" in a.get_actor_label()):
            a.modify(); nc.modify()
            nc.set_asset(sys_obj)
            if hasattr(unreal.NiagaraFunctionLibrary, "set_texture_object"):
                unreal.NiagaraFunctionLibrary.set_texture_object(nc, "User.ColorTexture", tex_v16b)
            nc.set_variable_texture("User.ColorTexture", tex_v16b)
            for k, v in [
                ("GrainSize", {GRAIN_P25N:.2f}),
                ("PBDCollisionRadius", {PBD_RAD_P25N:.2f}),
                ("MineralGrainContrast", {MGC_P25N:.2f}),
                ("CurtainThinness", 1.0),
                ("BoxHalfExtentX", 120.0),
                ("BoxHalfExtentY", 120.0),
                ("HeroFormationScale", 1.0),
                ("FadeOutDurationScale", 1.0),
                ("GroundDepthWave", 1.0),
            ]:
                nc.set_variable_float("User." + k, v)
            nc.set_cast_shadow(True)
            if hasattr(nc, "set_paused"):
                nc.set_paused(False)
            nc.set_component_tick_enabled(True)
            nc.activate(True)
            nc.reinitialize_system()
            log["hero_actor"] = a.get_actor_label()

    ok = les.save_current_level()
    assert ok, "Failed to save L_SonatFlow_ResearchStudio_P25"
    print("P25N_STAGE_JSON:" + json.dumps(log))
    gc.collect()
_run()
""")
    out = r.get("output", "")
    line = next(l for l in out.splitlines() if "P25N_STAGE_JSON:" in l)
    info = json.loads(line.split("P25N_STAGE_JSON:", 1)[1])
    print(f"  P25N Stage & CineCamera_SideView saved on {P25_MAP}: {json.dumps(info)}", flush=True)
    return info


def eval_simcache_p25m(m: SafeP25Client, pid: int, rest_z: float = REST_Z_P25N) -> dict:
    """60-FPS 17-frame SimCache probe (t=0.05..32s) measuring all Phase 25M unified 3D continuum metrics."""
    m.call("Niagara", "compile_niagara_system", {"asset_path": P25_TARGET, "force": False})
    sc_dir = OUT / "_tmp_sc_P25m"
    if sc_dir.exists():
        shutil.rmtree(sc_dir)
    sc_dir.mkdir(parents=True, exist_ok=True)
    short = P25_TARGET.split("/")[-1]
    timestamps_s = [float(k * 2.0) for k in range(17)]
    timestamps_s[0] = 0.05
    dt = 1.0 / 60.0
    steps_list = [max(1, int(round(t / dt))) for t in timestamps_s]
    detail_frames = [1, 3, 5, 8, 12]

    probe_py = f"""
def _run():
    import unreal, struct, pathlib, gc
    out_dir = pathlib.Path(r"{sc_dir.as_posix()}")
    sys_obj = unreal.load_object(None, "{P25_TARGET}.{short}")
    assert sys_obj
    w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    actor = unreal.get_editor_subsystem(unreal.EditorActorSubsystem).spawn_actor_from_class(
        unreal.NiagaraActor, unreal.Vector(0.0, 0.0, 0.0), transient=True
    )
    try:
        nc = actor.niagara_component
        nc.set_asset(sys_obj)
        nc.set_force_solo(True)
        nc.set_age_update_mode(unreal.NiagaraAgeUpdateMode.TICK_DELTA_TIME)
        tex = unreal.load_asset("{V16B_PAL_PKG}")
        if tex:
            if hasattr(unreal.NiagaraFunctionLibrary, "set_texture_object"):
                unreal.NiagaraFunctionLibrary.set_texture_object(nc, "User.ColorTexture", tex)
            nc.set_variable_texture("User.ColorTexture", tex)
        for k, v in [
            ("ColorMode", 2.0), ("EnableBrightnessNorm", 1.0), ("ColorBrightnessNorm", 0.20),
            ("MineralGrainContrast", {MGC_P25N:.2f}), ("PaletteMip", 0.0),
            ("GrainSize", {GRAIN_P25N:.2f}), ("PBDCollisionRadius", {PBD_RAD_P25N:.2f}),
            ("CurtainThinness", 1.0), ("BoxHalfExtentX", 120.0), ("BoxHalfExtentY", 120.0),
            ("HeroFormationScale", 1.0), ("FadeOutDurationScale", 1.0), ("GroundDepthWave", 1.0),
        ]:
            nc.set_variable_float("User." + k, v)
        nc.activate(True)
        nc.reinitialize_system()

        params = unreal.NiagaraSimCacheCreateParameters()
        params.attribute_capture_mode = unreal.NiagaraSimCacheAttributeCaptureMode.EXPLICIT_ATTRIBUTES
        params.explicit_capture_attributes = [
            "System.Age",
            "{GROUND_EMITTER}.Particles.Position",
            "{GROUND_EMITTER}.Particles.Velocity",
            "{GROUND_EMITTER}.Particles.SpriteSize",
            "{GROUND_EMITTER}.Particles.Color",
            "{VEIL_EMITTER}.Particles.Position",
            "{VEIL_EMITTER}.Particles.Velocity",
            "{VEIL_EMITTER}.Particles.SpriteSize",
            "{VEIL_EMITTER}.Particles.Age",
            "{VEIL_EMITTER}.Particles.Lifetime",
            "{VEIL_EMITTER}.Particles.PhaseLife",
            "{VEIL_EMITTER}.Particles.P23VeilData",
            "{VEIL_EMITTER}.Particles.Color",
        ]
        params.allow_serialize_large_cache = True
        detail_set = set({detail_frames})

        cur = 0
        for fi, (ts, tgt_step) in enumerate(zip({timestamps_s}, {steps_list})):
            delta_steps = max(1, tgt_step - cur)
            nc.advance_simulation(delta_steps, {dt:.8f})
            cur += delta_steps
            cache = unreal.NiagaraSimCacheFunctionLibrary.create_niagara_sim_cache(w)
            cache = unreal.NiagaraSimCacheFunctionLibrary.capture_niagara_sim_cache_immediate(cache, params, nc, False, {dt:.8f})
            assert cache is not None and cache.is_cache_valid(), f"Invalid cache at fi={{fi}}"

            pos1 = cache.read_position_attribute("Position", "{GROUND_EMITTER}", True, 0)
            vel1 = cache.read_vector_attribute("Velocity", "{GROUND_EMITTER}", 0)
            n1 = len(pos1)
            buf1 = bytearray(4 + n1 * 24)
            struct.pack_into("<I", buf1, 0, n1)
            off = 4
            for k in range(n1):
                p = pos1[k]; v = vel1[k]
                struct.pack_into("<6f", buf1, off, p.x, p.y, p.z, v.x, v.y, v.z)
                off += 24
            (out_dir / f"f{{fi:02d}}_E1.bin").write_bytes(buf1)

            if fi in detail_set:
                sz1  = cache.read_vector2_attribute("SpriteSize", "{GROUND_EMITTER}", 0)
                col1 = cache.read_color_attribute("Color", "{GROUND_EMITTER}", 0)
                s1b = bytearray(n1 * 4)
                cb1 = bytearray(n1 * 12)
                for k in range(n1):
                    struct.pack_into("<f", s1b, k * 4, sz1[k].x)
                    c = col1[k]
                    struct.pack_into("<3f", cb1, k * 12, c.r, c.g, c.b)
                (out_dir / f"f{{fi:02d}}_E1_sz.bin").write_bytes(s1b)
                (out_dir / f"f{{fi:02d}}_E1_col.bin").write_bytes(cb1)

                pos2 = cache.read_position_attribute("Position", "{VEIL_EMITTER}", True, 0)
                vel2 = cache.read_vector_attribute("Velocity", "{VEIL_EMITTER}", 0)
                sz2  = cache.read_vector2_attribute("SpriteSize", "{VEIL_EMITTER}", 0)
                age2 = cache.read_float_attribute("Age", "{VEIL_EMITTER}", 0)
                lif2 = cache.read_float_attribute("Lifetime", "{VEIL_EMITTER}", 0)
                pl2  = cache.read_float_attribute("PhaseLife", "{VEIL_EMITTER}", 0)
                vd2  = cache.read_vector4_attribute("P23VeilData", "{VEIL_EMITTER}", 0)
                col2 = cache.read_color_attribute("Color", "{VEIL_EMITTER}", 0)
                n2 = len(pos2)
                buf2 = bytearray(4 + n2 * 64)
                struct.pack_into("<I", buf2, 0, n2)
                off2 = 4
                for k in range(n2):
                    p = pos2[k]; v = vel2[k]; s = sz2[k]; vd = vd2[k]; c = col2[k]
                    struct.pack_into("<16f", buf2, off2, p.x, p.y, p.z, v.x, v.y, v.z, s.x, age2[k], lif2[k], pl2[k], vd.x, vd.z, vd.w, c.r, c.g, c.b)
                    off2 += 64
                (out_dir / f"f{{fi:02d}}_E2.bin").write_bytes(buf2)
                print(f"CAPTURED DETAIL f{{fi:02d}} t={{ts:.1f}}s E1={{n1}} E2={{n2}}", flush=True)
            else:
                print(f"CAPTURED E1 f{{fi:02d}} t={{ts:.1f}}s E1={{n1}}", flush=True)
    finally:
        unreal.get_editor_subsystem(unreal.EditorActorSubsystem).destroy_actor(actor)
        gc.collect()
    print("SIMCACHE_P25N_DONE")
_run()
"""
    try:
        r = ue(m, pid, probe_py)
        out_txt = r.get("output", "")
        assert "SIMCACHE_P25N_DONE" in out_txt, r
        for line in out_txt.splitlines():
            if "CAPTURED" in line:
                print(" ", line, flush=True)

        def lin_rgb_to_lab(rgb: np.ndarray) -> np.ndarray:
            srgb = np.clip(rgb, 0.0, 1.0) ** (1.0 / 2.2)
            bgr_u8 = np.clip(srgb[:, ::-1] * 255.0, 0, 255).astype(np.uint8).reshape(-1, 1, 3)
            lab = cv2.cvtColor(bgr_u8, cv2.COLOR_BGR2LAB).reshape(-1, 3).astype(np.float32)
            lab[:, 0] *= (100.0 / 255.0)
            lab[:, 1] -= 128.0
            lab[:, 2] -= 128.0
            return lab

        e1_counts, e2_valid_counts = [], []
        g_b_zp99, g_h_maxxy, g_f_de, g_g_empty_bins = [], [], [], []
        g_d2_zstd, g_d1_vxy, g_vz_p75 = [], [], []
        e1_top_ratio_list, e2_med_sz_list, hero_ratio_list = [], [], []
        sheet_iqr_all, high_bulb_ret_list, low_branch_pct_list, low_recirc_active_list = [], [], [], []
        fade_dur_tall_list, fade_dur_all_list = [], []
        z_maps = []
        floor_z = 6.30

        for idx, t_cur in enumerate(timestamps_s):
            raw1 = (sc_dir / f"f{idx:02d}_E1.bin").read_bytes()
            n1 = int(np.frombuffer(raw1[:4], dtype="<u4")[0])
            arr1 = np.frombuffer(raw1[4:], dtype="<f4").reshape(n1, 6)
            p1, v1 = arr1[:, :3], arr1[:, 3:6]
            z1 = np.maximum(p1[:, 2] - floor_z, 0.0)
            e1_counts.append(n1)

            ix = np.clip(((p1[:, 0] + 116.0) / 4.0).astype(np.int32), 0, 57)
            iy = np.clip(((p1[:, 1] + 116.0) / 4.0).astype(np.int32), 0, 57)
            occ = np.zeros((58, 58), dtype=np.int32)
            np.add.at(occ, (iy, ix), 1)
            if t_cur >= 2.0:
                g_g_empty_bins.append(int(np.sum(occ == 0)))

            gx = np.clip(((p1[:, 0] + 120.0) / 6.0).astype(np.int32), 0, 39)
            gy = np.clip(((p1[:, 1] + 120.0) / 6.0).astype(np.int32), 0, 39)
            zmax = np.full((40, 40), -1.0, dtype=np.float32)
            np.maximum.at(zmax, (gy, gx), z1)
            valid_c = zmax > 0
            if t_cur >= 4.0:
                z_maps.append((t_cur, zmax.copy()))
                g_d2_zstd.append(float(np.std(zmax[valid_c])))
                local_top = z1 >= (zmax[gy, gx] - 3.5)
                if np.sum(local_top) > 500:
                    g_d1_vxy.append(float(np.percentile(np.linalg.norm(v1[local_top, :2], axis=1), 50)))
                    g_vz_p75.append(float(np.percentile(np.abs(v1[local_top, 2]), 75)))

            e2_fp = sc_dir / f"f{idx:02d}_E2.bin"
            if e2_fp.exists():
                raw2 = e2_fp.read_bytes()
                n2 = int(np.frombuffer(raw2[:4], dtype="<u4")[0])
                arr2 = np.frombuffer(raw2[4:], dtype="<f4").reshape(n2, 16)
                sz1 = np.frombuffer((sc_dir / f"f{idx:02d}_E1_sz.bin").read_bytes(), dtype="<f4")
                c1_rgb = np.frombuffer((sc_dir / f"f{idx:02d}_E1_col.bin").read_bytes(), dtype="<f4").reshape(n1, 3)

                # Measure top-layer E1 grain diameter vs 2 * PBDCollisionRadius (1.10cm)
                local_top = z1 >= (zmax[gy, gx] - 3.2)
                if np.sum(local_top) > 1000 and t_cur >= 6.0:
                    e1_top_med_sz = float(np.median(sz1[local_top]))
                    e1_top_ratio_list.append(e1_top_med_sz / (2.0 * PBD_RAD_P25N))

                p2, v2, sz2x = arr2[:, 0:3], arr2[:, 3:6], arr2[:, 6]
                age2, lif2, pl2 = arr2[:, 7], arr2[:, 8], arr2[:, 9]
                die_s, role_br, max_zr = arr2[:, 10], arr2[:, 11], arr2[:, 12]
                c2_rgb = arr2[:, 13:16]
                valid = (max_zr < 500.0) & (lif2 > 0.2) & (sz2x > 0.01)
                p2, v2, sz2x, age2, lif2, die_s, role_br, max_zr, c2_rgb = (
                    p2[valid], v2[valid], sz2x[valid], age2[valid], lif2[valid], die_s[valid], role_br[valid], max_zr[valid], c2_rgb[valid]
                )
                if t_cur >= 6.0:
                    e2_valid_counts.append(len(p2))
                if len(p2) < 1000:
                    continue

                z2 = np.maximum(p2[:, 2] - floor_z, 0.0)
                zr = np.maximum(z2 - rest_z, 0.0)
                n_age = np.clip(age2 / np.maximum(lif2, 0.1), 0.0, 1.0)
                is_tall = np.clip(role_br - np.floor(role_br), 0.0, 1.0)

                if t_cur >= 6.0:
                    g_b_zp99.append(float(np.percentile(z2, 99)))
                    g_h_maxxy.append(float(np.max(np.abs(p2[:, :2]))))

                    body_sz_m = (n_age > 0.10) & (n_age < die_s) & (zr > 8.0)
                    if np.sum(body_sz_m) > 500:
                        e2_med_sz_list.append(float(np.median(sz2x[body_sz_m])))

                    # Hero Spotlight height ratio vs companions
                    hcx = 0.38 * 120.0 * float(np.sin(0.11 * t_cur + 0.5))
                    hcy = 0.38 * 120.0 * float(np.cos(0.09 * t_cur - 0.7))
                    dist_h = np.hypot(p2[:, 0] - hcx, p2[:, 1] - hcy)
                    in_h = dist_h < 72.0
                    out_h = dist_h > 88.0
                    if np.sum(in_h) > 500 and np.sum(out_h) > 500:
                        hero_ratio_list.append(float(np.percentile(z2[in_h], 98) / max(np.percentile(z2[out_h], 98), 1.0)))

                    high_bulb = (zr > 42.0) & (v2[:, 2] < -1.5)
                    high_bulb_ret_list.append(float(np.mean(high_bulb) * 100.0))

                    low_branch = (is_tall < 0.45)
                    low_active = (max_zr >= 10.0) & (max_zr <= 38.0) & ((v2[:, 2] < -1.0) | (low_branch & (n_age >= 0.35)))
                    low_branch_pct_list.append(float(np.mean(low_branch) * 100.0))
                    low_recirc_active_list.append(float(np.mean(low_active) * 100.0))

                    fade_s = (1.0 - np.clip(die_s, 0.38, 0.90)) * lif2
                    fade_dur_all_list.append(float(np.median(fade_s)))
                    if np.sum(is_tall > 0.5) > 500:
                        fade_dur_tall_list.append(float(np.median(fade_s[is_tall > 0.5])))

                    t_all = s1_j._compute_local_sheet_thickness_iqr(p2[(zr > 15.0) & (is_tall > 0.5)])
                    sheet_iqr_all.append(t_all["median_iqr_cm"])
                    hr_cur = hero_ratio_list[-1] if hero_ratio_list else 0.0
                    er_cur = e1_top_ratio_list[-1] if e1_top_ratio_list else 0.0
                    print(
                        f"  [P25N XRAY t={t_cur:.0f}s] E2={len(p2):,} zp99={np.percentile(z2,99):.1f}cm "
                        f"HeroRatio={hr_cur:.2f}x E1Sz/PBD={er_cur:.3f} E2MedSz={e2_med_sz_list[-1] if e2_med_sz_list else 0:.2f}cm "
                        f"thickIQR={t_all['median_iqr_cm']:.2f}cm highBulb={np.mean(high_bulb)*100:.2f}% lowBr={np.mean(low_branch)*100:.1f}% "
                        f"fadeTall={fade_dur_tall_list[-1] if fade_dur_tall_list else 0:.2f}s",
                        flush=True,
                    )

                # Seam dE2000 proxy
                r1_m = z1 >= (zmax[gy, gx] - 3.5)
                r2_m = (n_age < 0.10) & (zr < 14.0)
                if np.sum(r1_m) > 500 and np.sum(r2_m) > 500:
                    k1 = np.floor((p1[r1_m, 0] + 120) / 4).astype(np.int32) * 100 + np.floor((p1[r1_m, 1] + 120) / 4).astype(np.int32)
                    k2 = np.floor((p2[r2_m, 0] + 120) / 4).astype(np.int32) * 100 + np.floor((p2[r2_m, 1] + 120) / 4).astype(np.int32)
                    l1 = lin_rgb_to_lab(c1_rgb[r1_m])
                    l2 = lin_rgb_to_lab(c2_rgb[r2_m])
                    common = np.intersect1d(np.unique(k1), np.unique(k2))
                    if len(common) > 20:
                        des = []
                        for ck in common[::max(1, len(common) // 120)]:
                            m1c = (k1 == ck)
                            m2c = (k2 == ck)
                            if np.sum(m1c) >= 3 and np.sum(m2c) >= 3:
                                des.append(float(np.linalg.norm(np.mean(l1[m1c], axis=0) - np.mean(l2[m2c], axis=0))))
                        if des:
                            g_f_de.append(float(np.median(des)))

        ac_res = {}
        for lag_s in (10, 20, 30):
            corrs = []
            for i in range(len(z_maps)):
                for j in range(i + 1, len(z_maps)):
                    if abs((z_maps[j][0] - z_maps[i][0]) - lag_s) <= 0.6:
                        a, b = z_maps[i][1], z_maps[j][1]
                        vm = (a > 0) & (b > 0)
                        if np.sum(vm) > 100:
                            av, bv = a[vm] - np.mean(a[vm]), b[vm] - np.mean(b[vm])
                            dn = float(np.linalg.norm(av) * np.linalg.norm(bv))
                            if dn > 1e-6:
                                corrs.append(float(np.dot(av, bv) / dn))
            ac_res[f"lag_{lag_s}s"] = round(float(np.mean(corrs)), 4) if corrs else 0.0

        e1_mean = int(round(float(np.mean(e1_counts))))
        e2_mean = int(round(float(np.mean(e2_valid_counts)))) if e2_valid_counts else 0

        return {
            "E1_particles_mean": e1_mean,
            "E2_valid_particles_mean": e2_mean,
            "Total_live_particles_mean": e1_mean + e2_mean,
            "zp99_cm": round(float(np.max(g_b_zp99)), 2) if g_b_zp99 else 0.0,
            "zp99_median_cm": round(float(np.median(g_b_zp99)), 2) if g_b_zp99 else 0.0,
            "hero_vs_companion_height_ratio": round(float(np.median(hero_ratio_list)), 3) if hero_ratio_list else 0.0,
            "ground_grain_to_pbd_diameter_ratio": round(float(np.median(e1_top_ratio_list)), 3) if e1_top_ratio_list else 99.0,
            "e2_body_grain_median_cm": round(float(np.median(e2_med_sz_list)), 3) if e2_med_sz_list else 0.0,
            "ground_z_std_cm": round(float(np.median(g_d2_zstd)), 2) if g_d2_zstd else 0.0,
            "ground_vz_p75_cm_s": round(float(np.median(g_vz_p75)), 2) if g_vz_p75 else 0.0,
            "true_sheet_thickness_iqr_cm": round(float(np.median(sheet_iqr_all)), 3) if sheet_iqr_all else 99.0,
            "high_bulb_return_pct": round(float(np.max(high_bulb_ret_list)), 3) if high_bulb_ret_list else 100.0,
            "low_vortex_recirc_pct": round(float(np.median(low_branch_pct_list)), 2) if low_branch_pct_list else 0.0,
            "low_vortex_actively_descending_pct": round(float(np.median(low_recirc_active_list)), 2) if low_recirc_active_list else 0.0,
            "fade_duration_s": round(float(np.median(fade_dur_tall_list)), 3) if fade_dur_tall_list else 0.0,
            "fade_duration_all_s": round(float(np.median(fade_dur_all_list)), 3) if fade_dur_all_list else 0.0,
            "G_F_root_seam_dE2000_median": round(float(np.median(g_f_de)), 2) if g_f_de else 99.0,
            "G_G_empty_4cm_bins_max": int(max(g_g_empty_bins)) if g_g_empty_bins else 999,
            "G_H_e2_max_xy_cm": round(float(np.max(g_h_maxxy)), 2) if g_h_maxxy else 999.0,
            "G_D1_sim_e1_vxy_p50_cm_s": round(float(np.median(g_d1_vxy)), 2) if g_d1_vxy else 0.0,
            "G_D3_autocorr": ac_res,
            "G_D3_max_abs_autocorr": round(max(abs(v) for v in ac_res.values()), 4) if ac_res else 1.0,
        }
    finally:
        shutil.rmtree(sc_dir, ignore_errors=True)
        print("  [Disk Hygiene] Deleted _tmp_sc_P25m raw binary dumps", flush=True)


def _crop_bacthomsen(path: Path, target_wh: tuple[int, int]) -> np.ndarray:
    im = cv2.imread(str(path))
    assert im is not None, f"Missing {path}"
    h, w = im.shape[:2]
    tw, th = target_wh
    tgt_ar = tw / float(th)
    cur_ar = w / float(h)
    if cur_ar < tgt_ar:
        nh = int(round(w / tgt_ar))
        y0 = max(0, h // 2 - nh // 2)
        im = im[y0:y0 + nh, :]
    else:
        nw = int(round(h * tgt_ar))
        x0 = max(0, w // 2 - nw // 2)
        im = im[:, x0:x0 + nw]
    return cv2.resize(im, (tw, th), interpolation=cv2.INTER_AREA)


def _build_grain_compare_tile(so_im: np.ndarray, iso_e2_im: np.ndarray, rx0: int, ry0: int, rx1: int, ry1: int, target_wh: tuple[int, int]) -> np.ndarray:
    """Tile 8: 3-strip 2.5x 1:1 pixel zoom comparing Yuma Deneme.mp4 ground | P25N E1 Ground | P25N E2 Curl Interior."""
    tw, th = target_wh
    w1 = tw // 3
    w2 = tw // 3
    w3 = tw - w1 - w2

    # Strip 1: Yuma Deneme.mp4 ground (left half of Deneme.mp4 is Yuma's ground close-up)
    cap = cv2.VideoCapture(str(REF_DENEME_MP4))
    cap.set(cv2.CAP_PROP_POS_FRAMES, 120)
    ok, yfr = cap.read()
    cap.release()
    assert ok and yfr is not None, f"Failed reading {REF_DENEME_MP4}"
    yh, yw = yfr.shape[:2]
    # Crop crisp green sand ground patch from left half of Deneme.mp4
    y_crop = yfr[int(yh * 0.28):int(yh * 0.72), int(yw * 0.08):int(yw * 0.36)]
    s1 = cv2.resize(y_crop, (w1, th), interpolation=cv2.INTER_LANCZOS4)

    box = so_im[ry0:ry1, rx0:rx1]
    iso_g = cv2.cvtColor(iso_e2_im[ry0:ry1, rx0:rx1], cv2.COLOR_BGR2GRAY)
    bh, bw = box.shape[:2]
    # 2.5x zoom window size inside 756x757 sand box -> ~100x260 crop scaled cleanly to (w2, th)
    cw_g, ch_g = 96, int(round(96 * th / float(w2)))
    ch_g = min(ch_g, bh - 40)

    # Strip 2: P25N E1 Ground (find cleanest open E1 ground patch where IsoE2 == 0 and well-lit)
    e2_bin = (iso_g > 15).astype(np.uint8)
    so_g = cv2.cvtColor(box, cv2.COLOR_BGR2GRAY)
    best_e1, gx0, gy0 = -1e9, 40, 40
    for yy in range(30, bh - ch_g - 30, 18):
        for xx in range(30, bw - cw_g - 30, 18):
            e2_frac = float(np.mean(e2_bin[yy:yy + ch_g, xx:xx + cw_g]))
            lit_m = float(np.mean(so_g[yy:yy + ch_g, xx:xx + cw_g]))
            score = (1.0 - e2_frac) * 100.0 + min(lit_m, 140.0) * 0.25
            if e2_frac < 0.02 and score > best_e1:
                best_e1, gx0, gy0 = score, xx, yy
    s2 = cv2.resize(box[gy0:gy0 + ch_g, gx0:gx0 + cw_g], (w2, th), interpolation=cv2.INTER_LANCZOS4)

    # Strip 3: P25N E2 Curl Interior (find densest lit E2 curl interior patch)
    best_e2, cx0, cy0 = -1e9, bw // 2 - cw_g // 2, bh // 2 - ch_g // 2
    for yy in range(30, bh - ch_g - 30, 18):
        for xx in range(30, bw - cw_g - 30, 18):
            e2_frac = float(np.mean(e2_bin[yy:yy + ch_g, xx:xx + cw_g]))
            e2_luma = float(np.mean(iso_g[yy:yy + ch_g, xx:xx + cw_g]))
            score = e2_frac * 100.0 + e2_luma * 0.4
            if score > best_e2:
                best_e2, cx0, cy0 = score, xx, yy
    s3 = cv2.resize(box[cy0:cy0 + ch_g, cx0:cx0 + cw_g], (w3, th), interpolation=cv2.INTER_LANCZOS4)

    # Subtle 2px white vertical dividers + clean mini-tags at very bottom of strips
    out = np.hstack([s1, s2, s3])
    out[:, w1 - 1:w1 + 1] = 240
    out[:, w1 + w2 - 1:w1 + w2 + 1] = 240
    for txt, x_off in [("Yuma Ground", 6), ("P25N E1 Ground", w1 + 6), ("P25N E2 Curl", w1 + w2 + 6)]:
        cv2.rectangle(out, (x_off - 3, th - 24), (x_off + 140, th - 4), (16, 16, 16), -1)
        cv2.putText(out, txt, (x_off, th - 9), cv2.FONT_HERSHEY_SIMPLEX, 0.42, (245, 245, 245), 1, cv2.LINE_AA)
    return out


def capture_live_editor_1080p_proof_p25m(m: SafeP25Client, pid: int, sc: dict) -> dict:
    """60-FPS Live-Editor 1080p multi-view capture (SO, 3Q, SideView, IsoE2, IsoE1, 3:4 live test) -> 9-tile P25m_Stage1_VisualProof.png."""
    cap_dir = OUT / "_tmp_p25m_livecap"
    if cap_dir.exists():
        shutil.rmtree(cap_dir)
    cap_dir.mkdir(parents=True, exist_ok=True)
    done_flag = cap_dir / "DONE.json"

    schedule = [
        {
            "e1_gs": GRAIN_P25N,
            "e1_vis_flag": 1.0,
            "e2_scale": 1.0,
            "hx": 120.0,
            "hy": 120.0,
            "fps": 60.0,
            "shots": [
                (6.0,  "SO",   "SO_t06.png"),
                (10.0, "SO",   "SO_t10.png"),
                (10.0, "3Q",   "3Q_t10.png"),
                (10.0, "SIDE", "SIDE_t10.png"),
                (13.5, "SO",   "SO_t135.png"),
            ],
        },
        {
            "e1_gs": GRAIN_P25N,
            "e1_vis_flag": -1.0,
            "e2_scale": 1.0,
            "hx": 120.0,
            "hy": 120.0,
            "fps": 60.0,
            "shots": [
                (6.0,  "SO", "IsoE2_t06.png"),
                (10.0, "SO", "IsoE2_t10.png"),
                (13.5, "SO", "IsoE2_t135.png"),
            ],
        },
        {
            "e1_gs": GRAIN_P25N,
            "e1_vis_flag": 1.0,
            "e2_scale": 0.0,
            "hx": 120.0,
            "hy": 120.0,
            "fps": 60.0,
            "shots": [
                (8.0,  "SO", "IsoE1_t08.png"),
                (10.0, "SO", "IsoE1_t10.png"),
            ],
        },
        {
            "e1_gs": GRAIN_P25N,
            "e1_vis_flag": 1.0,
            "e2_scale": 1.0,
            "hx": 90.0,
            "hy": 120.0,
            "fps": 60.0,
            "shots": [
                (8.0, "SO", "SO_3x4_t08.png"),
            ],
        },
    ]

    try:
        r = ue(m, pid, f"""
def _run():
    import unreal, json, pathlib, traceback
    out_dir = pathlib.Path(r"{cap_dir.as_posix()}")
    done_p = pathlib.Path(r"{done_flag.as_posix()}")
    schedule = {json.dumps(schedule)}

    w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    u = unreal.SystemLibrary
    u.execute_console_command(w, "r.AntiAliasingMethod 2")
    u.execute_console_command(w, "r.ScreenPercentage 100")
    u.execute_console_command(w, "r.Shadow.MaxCSMResolution 2048")
    u.execute_console_command(w, "r.Shadow.MaxSoftKernelSize 24")

    all_cams = unreal.GameplayStatics.get_all_actors_of_class(w, unreal.CineCameraActor)
    cam_so   = next(c for c in all_cams if "StraightOn" in c.get_actor_label() or c.get_name() == "CineCameraActor_1")
    cam_3q   = next(c for c in all_cams if "3Quarter" in c.get_actor_label() or c.get_name() == "CineCameraActor_0")
    cam_side = next(c for c in all_cams if "SideView" in c.get_actor_label())
    cams = {{"SO": cam_so, "3Q": cam_3q, "SIDE": cam_side}}

    hero = next(a for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.NiagaraActor) if a.niagara_component and a.niagara_component.get_asset())
    nc = hero.niagara_component
    tex_v16b = unreal.load_asset("{V16B_PAL_PKG}")
    if tex_v16b:
        if hasattr(unreal.NiagaraFunctionLibrary, "set_texture_object"):
            unreal.NiagaraFunctionLibrary.set_texture_object(nc, "User.ColorTexture", tex_v16b)
        nc.set_variable_texture("User.ColorTexture", tex_v16b)
    for k, v in [
        ("ColorMode", 2.0), ("EnableBrightnessNorm", 1.0), ("ColorBrightnessNorm", 0.20),
        ("MineralGrainContrast", {MGC_P25N:.2f}), ("PaletteMip", 0.0), ("PBDCollisionRadius", {PBD_RAD_P25N:.2f}),
        ("HeroFormationScale", 1.0), ("FadeOutDurationScale", 1.0), ("GroundDepthWave", 1.0),
    ]:
        nc.set_variable_float("User." + k, v)
    nc.set_cast_shadow(True)
    nc.set_visibility(True)
    nc.set_force_solo(True)
    nc.set_age_update_mode(unreal.NiagaraAgeUpdateMode.DESIRED_AGE_NO_SEEK)

    sm_floor = next((a for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.StaticMeshActor) if "Ground" in a.get_actor_label()), None)
    orig_floor_scale = sm_floor.get_actor_scale3d() if sm_floor else None

    state = {{"pass_idx": 0, "shot_idx": 0, "cur_t": 0.0, "subphase": "init_pass", "wait": 0, "task": None, "handle": None, "captured": []}}

    def cleanup_and_finish(err_msg=None):
        try:
            if state["handle"]:
                unreal.unregister_slate_post_tick_callback(state["handle"])
        except Exception:
            pass
        try:
            les.eject_pilot_level_actor()
            if sm_floor and orig_floor_scale:
                sm_floor.set_actor_scale3d(orig_floor_scale)
            nc.set_variable_float("User.GrainSize", {GRAIN_P25N:.2f})
            nc.set_variable_float("User.TipTaperStrength", 1.0)
            nc.set_variable_float("User.CurtainThinness", 1.0)
            nc.set_variable_float("User.BoxHalfExtentX", 120.0)
            nc.set_variable_float("User.BoxHalfExtentY", 120.0)
            nc.set_force_solo(False)
            nc.set_age_update_mode(unreal.NiagaraAgeUpdateMode.TICK_DELTA_TIME)
            nc.reinitialize_system()
        except Exception:
            pass
        done_p.write_text(json.dumps({{"ok": err_msg is None, "error": err_msg, "captured": state["captured"]}}, indent=2), encoding="utf-8")

    def on_tick(dt):
        try:
            if state["pass_idx"] >= len(schedule):
                cleanup_and_finish(None)
                return
            p_cfg = schedule[state["pass_idx"]]
            sp = state["subphase"]

            if sp == "init_pass":
                p_fps = float(p_cfg.get("fps", 60.0))
                nc.set_seek_delta(1.0 / p_fps)
                nc.set_variable_float("User.GrainSize", float(p_cfg["e1_gs"]))
                nc.set_variable_float("User.TipTaperStrength", float(p_cfg.get("e1_vis_flag", 1.0)))
                nc.set_variable_float("User.CurtainThinness", float(p_cfg["e2_scale"]))
                nc.set_variable_float("User.BoxHalfExtentX", float(p_cfg["hx"]))
                nc.set_variable_float("User.BoxHalfExtentY", float(p_cfg["hy"]))
                if sm_floor and orig_floor_scale:
                    sm_floor.set_actor_scale3d(unreal.Vector(orig_floor_scale.x * (float(p_cfg["hx"]) / 120.0), orig_floor_scale.y * (float(p_cfg["hy"]) / 120.0), orig_floor_scale.z))
                nc.activate(True)
                nc.reinitialize_system()
                state["cur_t"] = 0.0
                state["shot_idx"] = 0
                state["subphase"] = "advance"
                return

            if state["shot_idx"] >= len(p_cfg["shots"]):
                state["pass_idx"] += 1
                state["subphase"] = "init_pass"
                return

            tgt_t, cam_k, fname = p_cfg["shots"][state["shot_idx"]]
            cam = cams[cam_k]

            if sp == "advance":
                p_fps = float(p_cfg.get("fps", 60.0))
                delta_t = float(tgt_t) - state["cur_t"]
                if delta_t > 1e-4:
                    steps = max(1, int(round(delta_t * p_fps)))
                    nc.set_desired_age(float(tgt_t))
                    nc.advance_simulation(steps, 1.0 / p_fps)
                    state["cur_t"] = float(tgt_t)
                les.pilot_level_actor(cam)
                state["wait"] = 0
                state["subphase"] = "settle"
                return

            if sp == "settle":
                state["wait"] += 1
                if state["wait"] >= 3:
                    out_fp = (out_dir / fname).as_posix()
                    state["task"] = unreal.AutomationLibrary.take_high_res_screenshot(1920, 1080, out_fp, camera=cam, mask_enabled=False, capture_hdr=False)
                    state["wait"] = 0
                    state["subphase"] = "wait_shot"
                return

            if sp == "wait_shot":
                state["wait"] += 1
                out_fp = out_dir / fname
                done_task = (state["task"] is None) or state["task"].is_task_done()
                if (done_task and out_fp.exists() and out_fp.stat().st_size > 10000) or state["wait"] > 80:
                    state["captured"].append(fname)
                    state["task"] = None
                    state["shot_idx"] += 1
                    state["subphase"] = "advance"
        except Exception:
            cleanup_and_finish(traceback.format_exc())

    state["handle"] = unreal.register_slate_post_tick_callback(on_tick)
    print("P25N_LIVECAP_SCHEDULED")
_run()
""")
        assert "P25N_LIVECAP_SCHEDULED" in r.get("output", ""), r

        t_wait0 = time.time()
        while not done_flag.exists():
            if time.time() - t_wait0 > 540:
                raise TimeoutError("Timed out waiting for P25N live-Editor 1080p capture")
            time.sleep(1.0)
        cap_meta = json.loads(done_flag.read_text(encoding="utf-8"))
        assert cap_meta.get("ok"), f"Live capture error: {cap_meta.get('error')}"
        print(f"  Live-Editor 1080p captured {len(cap_meta['captured'])} frames in {time.time() - t_wait0:.1f}s", flush=True)

        rx0, ry0, rx1, ry1 = 581, 159, 1337, 916
        so_names = ["SO_t06.png", "SO_t10.png", "SO_t135.png"]
        top_clip = bot_clip = left_clip = right_clip = 0
        max_top = max_bot = max_left = max_right = 0
        so_imgs = {}
        for fn in so_names:
            im = cv2.imread(str(cap_dir / fn))
            assert im is not None and im.shape[:2] == (1080, 1920), f"Bad frame {fn}"
            so_imgs[fn] = im
            g = cv2.cvtColor(im, cv2.COLOR_BGR2GRAY)
            t_m, b_m, l_m, r_m = int(np.max(g[:3, :])), int(np.max(g[1077:, :])), int(np.max(g[:, :3])), int(np.max(g[:, 1917:]))
            max_top, max_bot, max_left, max_right = max(max_top, t_m), max(max_bot, b_m), max(max_left, l_m), max(max_right, r_m)
            if t_m > 16: top_clip += 1
            if b_m > 16: bot_clip += 1
            if l_m > 16: left_clip += 1
            if r_m > 16: right_clip += 1

        # IsoE1 60fps bald check
        g_e1_08 = cv2.cvtColor(cv2.imread(str(cap_dir / "IsoE1_t08.png"))[ry0:ry1, rx0:rx1], cv2.COLOR_BGR2GRAY)
        g_e1_10 = cv2.cvtColor(cv2.imread(str(cap_dir / "IsoE1_t10.png"))[ry0:ry1, rx0:rx1], cv2.COLOR_BGR2GRAY)
        iso_e1_t08 = s1_j._measure_dark_holes(g_e1_08, thresh=6)
        iso_e1_t10 = s1_j._measure_dark_holes(g_e1_10, thresh=6)
        iso_e1_t10["t08_bald_pct"] = iso_e1_t08["bald_pct"]
        iso_e1_t10["max_bald_pct"] = round(max(iso_e1_t08["bald_pct"], iso_e1_t10["bald_pct"]), 4)
        print(f"  [P25N IsoE1 60FPS] t08={iso_e1_t08['bald_pct']}% t10={iso_e1_t10['bald_pct']}% (g==0:{np.mean(g_e1_10==0)*100:.4f}% g1..6:{np.mean((g_e1_10>=1)&(g_e1_10<=6))*100:.4f}%) maxHole={iso_e1_t10['max_hole_area_px']}px", flush=True)
        _n_cc, _lbl_cc, _st_cc, _ = cv2.connectedComponentsWithStats((g_e1_10 <= 6).astype(np.uint8), connectivity=8)
        if _n_cc > 1:
            _areas = _st_cc[1:, cv2.CC_STAT_AREA]
            _top_idx = np.argsort(_areas)[::-1][:3] + 1
            _boxes = [(int(_st_cc[i, 0]), int(_st_cc[i, 1]), int(_st_cc[i, 2]), int(_st_cc[i, 3]), int(_st_cc[i, 4])) for i in _top_idx]
            print(f"  [P25N IsoE1 TopBlobs (x,y,w,h,area) in 756x757] {_boxes}", flush=True)

        # IsoE2 interior density & top-down coverage
        ker_close = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (11, 11))
        ker_erode = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (7, 7))
        ker_deep = cv2.getStructuringElement(cv2.MORPH_ELLIPSE, (15, 15))
        see_pcts, canopy_pcts, e2_cov_pcts = [], [], []
        for fn in ["IsoE2_t06.png", "IsoE2_t10.png", "IsoE2_t135.png"]:
            im_iso = cv2.imread(str(cap_dir / fn))
            g_iso = cv2.cvtColor(im_iso[ry0:ry1, rx0:rx1], cv2.COLOR_BGR2GRAY)
            lit = (g_iso > 20).astype(np.uint8)
            e2_cov_pcts.append(float(np.mean(lit) * 100.0))
            closed = cv2.morphologyEx(lit, cv2.MORPH_CLOSE, ker_close)
            core = cv2.erode(closed, ker_erode)
            if np.sum(core) > 400:
                hm = (core > 0) & (lit == 0)
                nc = float(np.sum(core > 0))
                see_pcts.append(float(np.sum(hm) / nc * 100.0))
                hv = g_iso[hm]
                print(f"  [P25N IsoE2 {fn}] see={np.sum(hm)/nc*100:.2f}% (g==0:{np.sum(hv==0)/nc*100:.2f}% g1..10:{np.sum((hv>=1)&(hv<=10))/nc*100:.2f}% g11..20:{np.sum((hv>=11)&(hv<=20))/nc*100:.2f}%)", flush=True)
            deep_core = cv2.erode(closed, ker_deep)
            loc_mean = cv2.GaussianBlur(g_iso.astype(np.float32), (31, 31), 0)
            canopy_roi = (deep_core > 0) & (loc_mean > 70.0)
            if np.sum(canopy_roi) > 200:
                canopy_pcts.append(float(np.sum(canopy_roi & (g_iso < 25)) / np.sum(canopy_roi) * 100.0))

        gc2_seethrough = round(float(np.median(see_pcts)), 2) if see_pcts else 100.0
        high_canopy_gap = round(float(np.median(canopy_pcts)), 2) if canopy_pcts else 100.0
        e2_topdown_cov = round(float(np.median(e2_cov_pcts)), 1) if e2_cov_pcts else 100.0

        # Check 3:4 aspect ratio bounding box on SO_3x4_t08.png (lit sand box > 35 gray)
        im_3x4 = cv2.imread(str(cap_dir / "SO_3x4_t08.png"))
        assert im_3x4 is not None
        g_3x4 = cv2.cvtColor(im_3x4, cv2.COLOR_BGR2GRAY)
        ys34, xs34 = np.where(g_3x4 > 35)
        ar_3x4 = round(float((xs34.max() - xs34.min() + 1) / max(ys34.max() - ys34.min() + 1, 1)), 3) if len(xs34) > 1000 else 0.0
        print(f"  [P25N 3:4 Test] Measured box W/H = {ar_3x4} (target ~0.75)", flush=True)

        # Build exact 9-tile (3x3) P25m_Stage1_VisualProof.png
        q3_10 = cv2.imread(str(cap_dir / "3Q_t10.png"))
        side_10 = cv2.imread(str(cap_dir / "SIDE_t10.png"))
        iso_t10 = cv2.imread(str(cap_dir / "IsoE2_t10.png"))
        bn = s1_j._banner
        tw, th = 640, 520

        t1 = bn(s1_l._extract_ref_compare_tile(COMPARE_MP4, 240, (tw, th)), "1. REF Dance of Serenity (SO | Crisp Organic Continuum)", (52, 34, 16))
        t2 = bn(_crop_bacthomsen(REF_BACTHOMSEN, (tw, th)), "2. REF @bacthomsen 4K (Unified Grain & 3D Undulating Cloth)", (52, 34, 16))
        t3 = bn(cv2.resize(so_imgs["SO_t06.png"][ry0:ry1, rx0:rx1], (tw, th), interpolation=cv2.INTER_AREA), f"3. NEW P25N SO t=6.0s | E2Cov={e2_topdown_cov}% | 4Clip={top_clip+bot_clip+left_clip+right_clip}", (18, 46, 26))

        t4 = bn(cv2.resize(so_imgs["SO_t10.png"][ry0:ry1, rx0:rx1], (tw, th), interpolation=cv2.INTER_AREA), f"4. NEW P25N SO t=10.0s | HeroRatio={sc['hero_vs_companion_height_ratio']}x | zp99={sc['zp99_cm']}cm", (18, 46, 26))
        t5 = bn(cv2.resize(so_imgs["SO_t135.png"][ry0:ry1, rx0:rx1], (tw, th), interpolation=cv2.INTER_AREA), f"5. NEW P25N SO t=13.5s | Fade={sc['fade_duration_s']}s | Seam dE={sc['G_F_root_seam_dE2000_median']}", (18, 46, 26))
        t6 = bn(cv2.resize(q3_10[100:980, 220:1700], (tw, th), interpolation=cv2.INTER_AREA), f"6. NEW P25N 3/4 t=10.0s | Bulb={sc['high_bulb_return_pct']}% | LowRet={sc['low_vortex_recirc_pct']}%", (18, 42, 46))

        t7 = bn(cv2.resize(side_10[80:980, 120:1800], (tw, th), interpolation=cv2.INTER_AREA), f"7. NEW P25N SIDE VIEW t=10.0s | GroundZStd={sc['ground_z_std_cm']}cm VzP75={sc['ground_vz_p75_cm_s']}", (22, 36, 52))
        t8 = bn(_build_grain_compare_tile(so_imgs["SO_t10.png"], iso_t10, rx0, ry0, rx1, ry1, (tw, th)), f"8. 2.5x GRAIN ZOOM | E1/PBD={sc['ground_grain_to_pbd_diameter_ratio']} | G_C2={gc2_seethrough}% | Gap={high_canopy_gap}%", (28, 38, 48))
        # Crop centered 16:9 / 4:3 view around the 3:4 vertical sand box
        t9 = bn(cv2.resize(im_3x4[120:960, 440:1480], (tw, th), interpolation=cv2.INTER_AREA), f"9. NEW P25N 3:4 LIVE TEST (Hx=90, Hy=120 | W/H={ar_3x4})", (36, 30, 52))

        proof_path = OUT / "P25m_Stage1_VisualProof.png"
        cv2.imwrite(str(proof_path), np.vstack([np.hstack([t1, t2, t3]), np.hstack([t4, t5, t6]), np.hstack([t7, t8, t9])]))
        print(f"  Saved 9-Tile 1:1 Visual Proof Board -> {proof_path}", flush=True)

        return {
            "visual_proof_path": str(proof_path),
            "frames_checked_so": len(so_names),
            "e2_topdown_coverage_pct": e2_topdown_cov,
            "curl_interior_seethrough_pct": gc2_seethrough,
            "G_C2_seethrough_pct": gc2_seethrough,
            "high_canopy_gap_pct": high_canopy_gap,
            "iso_e1_bald_t10": iso_e1_t10,
            "aspect_3x4_measured_ratio": ar_3x4,
            "four_edge_clip_frames": int(top_clip + bot_clip + left_clip + right_clip),
            "edge_max_luma": {"top": max_top, "bot": max_bot, "left": max_left, "right": max_right},
        }
    finally:
        shutil.rmtree(cap_dir, ignore_errors=True)
        print("  [Disk Hygiene] Deleted _tmp_p25m_livecap raw PNGs", flush=True)


def run_stage1_p25m(spawn_rate: float = SPAWN_RATE_P25N, fresh_editor: bool = False) -> dict:
    guard_p25()
    t0 = time.time()
    if fresh_editor:
        close_editor_cleanly()
        launch_persistent_editor(P25_MAP)
    elif get_editor_pid() is None:
        launch_persistent_editor(P25_MAP)
    m, pid = client()
    an = aid(m, pid)
    print(f"=== PHASE 25M STAGE 1 (Live Editor PID {pid}, SpawnRate={spawn_rate:,.0f}/s — WILL NOT CLOSE EDITOR) ===", flush=True)

    g_ini = p25n_hlsl.build_hlsl_ground_init_p25n()
    g_dyn = p25n_hlsl.build_hlsl_ground_dynamics_p25n(rest_z=REST_Z_P25N, vg_gain=13.50)
    g_th  = p25n_hlsl.build_hlsl_ground_thin_p25n()
    g_pig = p25n_hlsl.build_hlsl_ground_pigment_p25n(k_relax=0.082)
    app_c = p25n_hlsl.build_hlsl_applycolor_p25n()
    v_sp  = p25n_hlsl.build_hlsl_veil_spawn_p25n()
    v_up  = p25n_hlsl.build_hlsl_veil_update_p25n(rest_z=REST_Z_P25N)

    hlsl_mods = [
        ("ground_init_P25m.hlsl", g_ini),
        ("ground_dynamics_P25m.hlsl", g_dyn),
        ("ground_thin_P25m.hlsl", g_th),
        ("ground_pigment_P25m.hlsl", g_pig),
        ("applycolor_P25m.hlsl", app_c),
        ("veil_spawn_P25m.hlsl", v_sp),
        ("veil_update_P25m.hlsl", v_up),
    ]
    lint_summary = {}
    all_lint_pass = True
    for fn, txt in hlsl_mods:
        (OUT / fn).write_text(txt, encoding="utf-8")
        lr = phys_lint.lint_hlsl_source(txt, source_name=fn, simplex_kernel="ashima_0p6_mod289")
        lint_summary[fn] = {"pass": lr["physics_lint_pass"], "errors": lr["error_count"], "warnings": lr["warning_count"]}
        if not lr["physics_lint_pass"] or lr["error_count"] > 0 or lr["warning_count"] > 0:
            all_lint_pass = False
            print(f"  [LINT FAIL] {fn}: {lr['findings']}", flush=True)
    assert all_lint_pass, f"Physics lint failed: {lint_summary}"
    print(f"  [Physics Lint PASS 7/7, 0 errors/warnings] {json.dumps(lint_summary)}", flush=True)

    added_params = _ensure_p25m_user_params(m, an)
    if added_params:
        print(f"  [UserParams Added] {added_params}", flush=True)

    insp = m.call("Niagara", "inspect_niagara_system", {"asset_path": P25_TARGET, "max_modules": 500})
    def _find_em(name):
        return next(e for e in insp.get("emitters", []) if e.get("name") == name)
    em_g = _find_em(GROUND_EMITTER)
    by_st_g = {st.get("stage"): st.get("modules", []) for st in em_g.get("stages", [])}
    fl_g = [md.get("function_name") for md in by_st_g.get("SimulationStage[FLIP / PIC force]", [])]
    pu_g = [md.get("function_name") for md in by_st_g.get("ParticleUpdate", [])]
    pbd1_fn = next((fn for fn in fl_g if fn and fn.startswith("PBD_IntraParticleCollision")), "PBD_IntraParticleCollision")
    st_fn_g = next((fn for fn in pu_g if fn and fn.startswith("SampleTexture")), "SampleTexture")
    em_v = _find_em(VEIL_EMITTER)
    by_st_v = {st.get("stage"): st.get("modules", []) for st in em_v.get("stages", [])}
    pu_v = [md.get("function_name") for md in by_st_v.get("ParticleUpdate", [])]
    st_fn_v = next((fn for fn in pu_v if fn and fn.startswith("SampleTexture")), "SampleTexture")

    # Detach live viewport NiagaraComponent during batch Scratch Pad edits so UE runs 0 viewport warmups (<25s total!), reattached in _setup_p25m_stage_and_side_camera
    ue(m, pid, """
import unreal
w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.NiagaraActor):
    nc = a.niagara_component
    if nc:
        nc.deactivate()
        nc.set_component_tick_enabled(False)
        nc.set_asset(None)
print("DETACHED_VIEWPORT_NIAGARA_OK")
""")

    # 1. SP_P4_InitGrainAndPBD (ParticleSpawn on E1 — dynamic Hx/Hy scaling!)
    assert m.call("Niagara", "set_niagara_scratch_pad_custom_hlsl", {
        "asset_path": P25_TARGET, "module_name": "SP_P4_InitGrainAndPBD", "node_name": "InitGrainAndPBD_HLSL",
        "hlsl_code": g_ini,
        "inputs": [
            {"name": "PosIn", "type": "position", "source_parameter": "Particles.Position"},
            {"name": "OwnerPos", "type": "position", "source_parameter": "Engine.Owner.Position"},
            {"name": "SystemAge", "type": "float", "source_parameter": "System.Age"},
            {"name": "FloorZ", "type": "float", "source_parameter": "User.FloorZ"},
            {"name": "GrainSize", "type": "float", "source_parameter": "User.GrainSize"},
            {"name": "PBDCollisionRadius", "type": "float", "source_parameter": "User.PBDCollisionRadius"},
            {"name": "PBDCollides", "type": "bool", "source_parameter": "User.PBDCollides"},
            {"name": "LifecycleMin", "type": "float", "source_parameter": "User.LifecycleMinSeconds"},
            {"name": "LifecycleMax", "type": "float", "source_parameter": "User.LifecycleMaxSeconds"},
            {"name": "BoxHalfExtentX", "type": "float", "source_parameter": "User.BoxHalfExtentX"},
            {"name": "BoxHalfExtentY", "type": "float", "source_parameter": "User.BoxHalfExtentY"},
            {"name": "RL", "type": "float", "source_parameter": "Module.RL", "default_value": 0.5},
            {"name": "RA", "type": "float", "source_parameter": "Module.RA", "default_value": 0.5},
        ],
        "outputs": [
            {"name": "OutPos", "type": "position", "target_parameter": "Particles.Position"},
            {"name": "OutPrevPos", "type": "position", "target_parameter": "Particles.Previous.Position"},
            {"name": "OutRestPosition", "type": "vec3", "target_parameter": "Particles.RestPosition"},
            {"name": "OutSpawnUV", "type": "vec2", "target_parameter": "Particles.SpawnUV"},
            {"name": "OutPhaseLife", "type": "float", "target_parameter": "Particles.PhaseLife"},
            {"name": "OutPhaseAge", "type": "float", "target_parameter": "Particles.PhaseAge"},
            {"name": "OutTipDetach", "type": "float", "target_parameter": "Particles.TipDetach"},
            {"name": "OutSpriteSize", "type": "vec2", "target_parameter": "Particles.SpriteSize"},
            {"name": "OutMass", "type": "float", "target_parameter": "Particles.Mass"},
            {"name": "OutCollisionRadius", "type": "float", "target_parameter": "Particles.CollisionRadius"},
            {"name": "OutCollides", "type": "bool", "target_parameter": "Particles.Collides"},
        ],
        "save_asset": False, "analysis_id": an,
    }).get("success")
    for rng_n in ("RL", "RA"):
        m.call("Niagara", "set_niagara_module_input_random_range", {
            "asset_path": P25_TARGET, "emitter_name": GROUND_EMITTER, "stage": "ParticleSpawn",
            "module_name": "SP_P4_InitGrainAndPBD", "input_name": rng_n,
            "range_type": "float", "minimum": 0.0, "maximum": 1.0,
            "save_asset": False, "analysis_id": an,
        })

    # 2. SP_P4_SilkCurtainDynamics
    assert m.call("Niagara", "set_niagara_scratch_pad_custom_hlsl", {
        "asset_path": P25_TARGET, "module_name": "SP_P4_SilkCurtainDynamics", "node_name": "SilkCurtainDynamics_HLSL",
        "hlsl_code": g_dyn,
        "inputs": [
            {"name": "PosIn", "type": "position", "source_parameter": "Particles.Position"},
            {"name": "VelIn", "type": "vec3", "source_parameter": "Particles.Velocity"},
            {"name": "OwnerPos", "type": "position", "source_parameter": "Engine.Owner.Position"},
            {"name": "SystemAge", "type": "float", "source_parameter": "System.Age"},
            {"name": "FloorZ", "type": "float", "source_parameter": "User.FloorZ"},
            {"name": "PlumeForceScale", "type": "float", "source_parameter": "User.PlumeForceScale"},
            {"name": "EffectiveGravityZ", "type": "float", "source_parameter": "User.EffectiveGravityZ"},
            {"name": "CurtainThinness", "type": "float", "source_parameter": "User.CurtainThinness"},
            {"name": "OverhangCurl", "type": "float", "source_parameter": "User.OverhangCurl"},
            {"name": "UndertowCarve", "type": "float", "source_parameter": "User.UndertowCarve"},
            {"name": "MesoCurlStrength", "type": "float", "source_parameter": "User.MesoCurlStrength"},
            {"name": "BoxHalfExtentX", "type": "float", "source_parameter": "User.BoxHalfExtentX"},
            {"name": "BoxHalfExtentY", "type": "float", "source_parameter": "User.BoxHalfExtentY"},
            {"name": "HeroFormationScale", "type": "float", "source_parameter": "User.HeroFormationScale"},
            {"name": "GroundDepthWave", "type": "float", "source_parameter": "User.GroundDepthWave"},
            {"name": "PhaseLifeIn", "type": "float", "source_parameter": "Particles.PhaseLife"},
        ],
        "outputs": [
            {"name": "OutPos", "type": "position", "target_parameter": "Particles.Position"},
            {"name": "OutLocalRel", "type": "vec3", "target_parameter": "Transient.P4LocalRel"},
            {"name": "OutPhysicsForce", "type": "vec3", "target_parameter": "Transient.PhysicsForce"},
        ],
        "save_asset": False, "analysis_id": an,
    }).get("success")

    # 3. SP_P4_ThinFoldAndHooks
    assert m.call("Niagara", "set_niagara_scratch_pad_custom_hlsl", {
        "asset_path": P25_TARGET, "module_name": "SP_P4_ThinFoldAndHooks", "node_name": "ThinFoldAndHooks_HLSL",
        "hlsl_code": g_th,
        "inputs": [
            {"name": "PosIn", "type": "position", "source_parameter": "Particles.Position"},
            {"name": "VelIn", "type": "vec3", "source_parameter": "Particles.Velocity"},
            {"name": "OwnerPos", "type": "position", "source_parameter": "Engine.Owner.Position"},
            {"name": "SystemAge", "type": "float", "source_parameter": "System.Age"},
            {"name": "DeltaTime", "type": "float", "source_parameter": "Engine.DeltaTime"},
            {"name": "FloorZ", "type": "float", "source_parameter": "User.FloorZ"},
            {"name": "CurtainThinness", "type": "float", "source_parameter": "User.CurtainThinness"},
            {"name": "OverhangCurl", "type": "float", "source_parameter": "User.OverhangCurl"},
            {"name": "MesoCurlStrength", "type": "float", "source_parameter": "User.MesoCurlStrength"},
            {"name": "PBDCollisionRadius", "type": "float", "source_parameter": "User.PBDCollisionRadius"},
            {"name": "TipState", "type": "float", "source_parameter": "Particles.TipDetach"},
            {"name": "PhaseSeed", "type": "float", "source_parameter": "Particles.PhaseLife"},
            {"name": "BoxHalfExtentX", "type": "float", "source_parameter": "User.BoxHalfExtentX"},
            {"name": "BoxHalfExtentY", "type": "float", "source_parameter": "User.BoxHalfExtentY"},
        ],
        "outputs": [
            {"name": "OutPos", "type": "position", "target_parameter": "Particles.Position"},
            {"name": "OutVel", "type": "vec3", "target_parameter": "Particles.Velocity"},
            {"name": "OutPBDPos", "type": "position", "target_parameter": f"{pbd1_fn}.Position"},
            {"name": "OutPBDVel", "type": "vec3", "target_parameter": f"{pbd1_fn}.Velocity"},
            {"name": "OutPBDMass", "type": "float", "target_parameter": f"{pbd1_fn}.Mass"},
            {"name": "OutPBDRadius", "type": "float", "target_parameter": f"{pbd1_fn}.CollisionRadius"},
        ],
        "save_asset": False, "analysis_id": an,
    }).get("success")

    # 4. SP_P4_CoherentPigmentAndTips
    assert m.call("Niagara", "set_niagara_scratch_pad_custom_hlsl", {
        "asset_path": P25_TARGET, "module_name": "SP_P4_CoherentPigmentAndTips", "node_name": "CoherentPigmentAndTips_HLSL",
        "hlsl_code": g_pig,
        "inputs": [
            {"name": "PosIn", "type": "position", "source_parameter": "Particles.Position"},
            {"name": "LocalRelIn", "type": "vec3", "source_parameter": "Transient.P4LocalRel"},
            {"name": "VelIn", "type": "vec3", "source_parameter": "Particles.Velocity"},
            {"name": "UVIn", "type": "vec2", "source_parameter": "Particles.SpawnUV"},
            {"name": "PhaseAgeIn", "type": "float", "source_parameter": "Particles.PhaseAge"},
            {"name": "PhaseLifeIn", "type": "float", "source_parameter": "Particles.PhaseLife"},
            {"name": "TipDetachIn", "type": "float", "source_parameter": "Particles.TipDetach"},
            {"name": "SystemAge", "type": "float", "source_parameter": "System.Age"},
            {"name": "DeltaTime", "type": "float", "source_parameter": "Engine.DeltaTime"},
            {"name": "GrainSize", "type": "float", "source_parameter": "User.GrainSize"},
            {"name": "TipTaperStrength", "type": "float", "source_parameter": "User.TipTaperStrength"},
            {"name": "ColorMode", "type": "float", "source_parameter": "User.ColorMode"},
            {"name": "MineralGrainContrast", "type": "float", "source_parameter": "User.MineralGrainContrast"},
            {"name": "BoxHalfExtentX", "type": "float", "source_parameter": "User.BoxHalfExtentX"},
            {"name": "BoxHalfExtentY", "type": "float", "source_parameter": "User.BoxHalfExtentY"},
            {"name": "HeroFormationScale", "type": "float", "source_parameter": "User.HeroFormationScale"},
            {"name": "GroundDepthWave", "type": "float", "source_parameter": "User.GroundDepthWave"},
        ],
        "outputs": [
            {"name": "OutSpawnUV", "type": "vec2", "target_parameter": "Particles.SpawnUV"},
            {"name": "OutSampleUV", "type": "vec2", "target_parameter": f"{st_fn_g}.UV"},
            {"name": "OutPhaseAge", "type": "float", "target_parameter": "Particles.PhaseAge"},
            {"name": "OutTipDetach", "type": "float", "target_parameter": "Particles.TipDetach"},
            {"name": "OutSpriteSize", "type": "vec2", "target_parameter": "Particles.SpriteSize"},
            {"name": "OutVel", "type": "vec3", "target_parameter": "Particles.Velocity"},
            {"name": "OutPopGridPos", "type": "vec3", "target_parameter": "PopulateNeighborGrid.Position"},
            {"name": "OutPrevPos", "type": "position", "target_parameter": "Particles.Previous.Position"},
        ],
        "save_asset": False, "analysis_id": an,
    }).get("success")

    # 5. ApplyColor (E1 + E2)
    for mod_name, node_name in [
        ("SP_P4_ApplyColorMode", "ApplyColorMode_HLSL"),
        ("SP_P23_CurlVeilApplyColor", "P23CurlVeilApplyColor"),
    ]:
        assert m.call("Niagara", "set_niagara_scratch_pad_custom_hlsl", {
            "asset_path": P25_TARGET, "module_name": mod_name, "node_name": node_name,
            "hlsl_code": app_c,
            "inputs": [
                {"name": "UVIn", "type": "vec2", "source_parameter": "Particles.SpawnUV"},
                {"name": "SampledColor", "type": "color", "source_parameter": "Particles.Color"},
                {"name": "ColorMode", "type": "float", "source_parameter": "User.ColorMode"},
                {"name": "PhaseLifeIn", "type": "float", "source_parameter": "Particles.PhaseLife"},
                {"name": "EnableBrightnessNorm", "type": "float", "source_parameter": "User.EnableBrightnessNorm"},
                {"name": "ColorBrightnessNorm", "type": "float", "source_parameter": "User.ColorBrightnessNorm"},
                {"name": "MineralGrainContrast", "type": "float", "source_parameter": "User.MineralGrainContrast"},
            ],
            "outputs": [{"name": "OutColor", "type": "color", "target_parameter": "Particles.Color"}],
            "save_asset": False, "analysis_id": an,
        }).get("success")

    # 6. SP_P23_CurlVeilSpawn
    assert m.call("Niagara", "set_niagara_scratch_pad_custom_hlsl", {
        "asset_path": P25_TARGET, "module_name": "SP_P23_CurlVeilSpawn", "node_name": "P23CurlVeilSpawn",
        "hlsl_code": v_sp,
        "inputs": [
            {"name": "UniqueID", "type": "int", "source_parameter": "Particles.UniqueID"},
            {"name": "SystemAge", "type": "float", "source_parameter": "System.Age"},
            {"name": "OwnerPos", "type": "position", "source_parameter": "Engine.Owner.Position"},
            {"name": "FloorZ", "type": "float", "source_parameter": "User.FloorZ"},
            {"name": "ColorMode", "type": "float", "source_parameter": "User.ColorMode"},
            {"name": "BoxHalfExtentX", "type": "float", "source_parameter": "User.BoxHalfExtentX"},
            {"name": "BoxHalfExtentY", "type": "float", "source_parameter": "User.BoxHalfExtentY"},
            {"name": "HeroFormationScale", "type": "float", "source_parameter": "User.HeroFormationScale"},
            {"name": "FadeOutDurationScale", "type": "float", "source_parameter": "User.FadeOutDurationScale"},
            {"name": "GroundDepthWave", "type": "float", "source_parameter": "User.GroundDepthWave"},
        ],
        "outputs": [
            {"name": "OutPos", "type": "position", "target_parameter": "Particles.Position"},
            {"name": "OutPrevPos", "type": "position", "target_parameter": "Particles.Previous.Position"},
            {"name": "OutVel", "type": "vec3", "target_parameter": "Particles.Velocity"},
            {"name": "OutSpawnUV", "type": "vec2", "target_parameter": "Particles.SpawnUV"},
            {"name": "OutLifetime", "type": "float", "target_parameter": "Particles.Lifetime"},
            {"name": "OutPhaseLife", "type": "float", "target_parameter": "Particles.PhaseLife"},
            {"name": "OutVeilData", "type": "vec4", "target_parameter": "Particles.P23VeilData"},
            {"name": "OutSpriteSize", "type": "vec2", "target_parameter": "Particles.SpriteSize"},
        ],
        "save_asset": False, "analysis_id": an,
    }).get("success")

    # 7. SP_P23_CurlVeilUpdate
    assert m.call("Niagara", "set_niagara_scratch_pad_custom_hlsl", {
        "asset_path": P25_TARGET, "module_name": "SP_P23_CurlVeilUpdate", "node_name": "P23CurlVeilUpdate",
        "hlsl_code": v_up,
        "inputs": [
            {"name": "DeltaTime", "type": "float", "source_parameter": "Engine.DeltaTime"},
            {"name": "SystemAge", "type": "float", "source_parameter": "System.Age"},
            {"name": "OwnerPos", "type": "position", "source_parameter": "Engine.Owner.Position"},
            {"name": "PosIn", "type": "position", "source_parameter": "Particles.Position"},
            {"name": "VelIn", "type": "vec3", "source_parameter": "Particles.Velocity"},
            {"name": "UVIn", "type": "vec2", "source_parameter": "Particles.SpawnUV"},
            {"name": "AgeIn", "type": "float", "source_parameter": "Particles.Age"},
            {"name": "LifetimeIn", "type": "float", "source_parameter": "Particles.Lifetime"},
            {"name": "PhaseLifeIn", "type": "float", "source_parameter": "Particles.PhaseLife"},
            {"name": "VeilDataIn", "type": "vec4", "source_parameter": "Particles.P23VeilData"},
            {"name": "AliveIn", "type": "bool", "source_parameter": "DataInstance.Alive"},
            {"name": "FloorZ", "type": "float", "source_parameter": "User.FloorZ"},
            {"name": "ColorMode", "type": "float", "source_parameter": "User.ColorMode"},
            {"name": "VeilScale", "type": "float", "source_parameter": "User.CurtainThinness"},
            {"name": "MineralGrainContrast", "type": "float", "source_parameter": "User.MineralGrainContrast"},
            {"name": "GrainSize", "type": "float", "source_parameter": "User.GrainSize"},
            {"name": "BoxHalfExtentX", "type": "float", "source_parameter": "User.BoxHalfExtentX"},
            {"name": "BoxHalfExtentY", "type": "float", "source_parameter": "User.BoxHalfExtentY"},
            {"name": "HeroFormationScale", "type": "float", "source_parameter": "User.HeroFormationScale"},
            {"name": "GroundDepthWave", "type": "float", "source_parameter": "User.GroundDepthWave"},
        ],
        "outputs": [
            {"name": "OutPos", "type": "position", "target_parameter": "Particles.Position"},
            {"name": "OutPrevPos", "type": "position", "target_parameter": "Particles.Previous.Position"},
            {"name": "OutVel", "type": "vec3", "target_parameter": "Particles.Velocity"},
            {"name": "OutSpawnUV", "type": "vec2", "target_parameter": "Particles.SpawnUV"},
            {"name": "OutSampleUV", "type": "vec2", "target_parameter": f"{st_fn_v}.UV"},
            {"name": "OutSpriteSize", "type": "vec2", "target_parameter": "Particles.SpriteSize"},
            {"name": "OutVeilData", "type": "vec4", "target_parameter": "Particles.P23VeilData"},
            {"name": "OutAlive", "type": "bool", "target_parameter": "DataInstance.Alive"},
        ],
        "save_asset": False, "analysis_id": an,
    }).get("success")

    assert m.call("Niagara", "set_niagara_module_input", {
        "asset_path": P25_TARGET, "emitter_name": VEIL_EMITTER, "stage": "EmitterUpdate",
        "module_name": "SpawnRate", "input_name": "Module.SpawnRate", "input_type": "float",
        "value": float(spawn_rate), "save_asset": False, "analysis_id": an,
    }).get("success")

    z.set_system_params(
        m, an, P25_TARGET,
        floats={
            "User.GrainSize": GRAIN_P25N,
            "User.PBDCollisionRadius": PBD_RAD_P25N,
            "User.MineralGrainContrast": MGC_P25N,
            "User.BoxHalfExtentX": 120.0,
            "User.BoxHalfExtentY": 120.0,
            "User.HeroFormationScale": 1.0,
            "User.FadeOutDurationScale": 1.0,
            "User.GroundDepthWave": 1.0,
        },
        tex_path=V16B_PAL_PKG + "." + V16B_PAL_PKG.split("/")[-1],
    )

    rc = m.call("Niagara", "compile_niagara_system", {"asset_path": P25_TARGET, "force": True})
    issues = m.call("Niagara", "get_niagara_stack_issues", {"asset_path": P25_TARGET})
    e2_issues = [it for it in issues.get("issues", []) if it.get("emitter_name") == VEIL_EMITTER]
    print(f"  Compile P25N: healthy={rc.get('compile_healthy')} errors={issues.get('error_count')} warnings={issues.get('warning_count')} e2_issues={len(e2_issues)}", flush=True)
    assert rc.get("compile_healthy") and not rc.get("errors") and issues.get("error_count", -1) == 0 and len(e2_issues) == 0

    r_sv = ue(m, pid, f"""
import unreal, gc
s = unreal.load_asset("{P25_TARGET}")
assert s and unreal.EditorAssetLibrary.save_loaded_asset(s, False)
print("SAVED_P25N_SYS_OK")
gc.collect()
""")
    assert "SAVED_P25N_SYS_OK" in r_sv.get("output", ""), r_sv

    sha = sha256_file(PROJECT / "Content/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster.uasset")
    (OUT / "P25m.sha256").write_text(sha, encoding="utf-8")

    stage_info = _setup_p25m_stage_and_side_camera(m, pid)
    sc = eval_simcache_p25m(m, pid, rest_z=REST_Z_P25N)
    vis = capture_live_editor_1080p_proof_p25m(m, pid, sc)
    locks = guard_p25()

    pass_flags = {
        "total_live_in_1_75m_1_92m": 1750000 <= sc["Total_live_particles_mean"] <= 1920000,
        "fade_duration_in_1_75_2_35": 1.75 <= sc["fade_duration_s"] <= 2.35,
        "ground_z_std_ge_5_5": sc["ground_z_std_cm"] >= 5.5,
        "ground_vz_p75_ge_1_8": sc["ground_vz_p75_cm_s"] >= 1.8,
        "ground_grain_to_pbd_in_0_92_1_08": 0.92 <= sc["ground_grain_to_pbd_diameter_ratio"] <= 1.08,
        "curl_interior_seethrough_le_4_5": vis["curl_interior_seethrough_pct"] <= 4.5,
        "high_canopy_gap_le_1_2": vis["high_canopy_gap_pct"] <= 1.2,
        "hero_vs_companion_ratio_ge_1_35": sc["hero_vs_companion_height_ratio"] >= 1.35,
        "zp99_in_94_109": 94.0 <= sc["zp99_cm"] <= 109.0,
        "high_bulb_return_le_1_0": sc["high_bulb_return_pct"] <= 1.0,
        "low_vortex_recirc_in_15_35": 15.0 <= sc["low_vortex_recirc_pct"] <= 35.0,
        "seam_dE_le_4_0": sc["G_F_root_seam_dE2000_median"] <= 4.0,
        "iso_e1_bald_le_0_16": vis["iso_e1_bald_t10"]["bald_pct"] <= 0.16,
        "zero_4edge_clip": vis["four_edge_clip_frames"] == 0,
        "empty_4cm_bins_le_4": sc["G_G_empty_4cm_bins_max"] <= 4,
        "aspect_3x4_verified": 0.68 <= vis["aspect_3x4_measured_ratio"] <= 0.82,
        "locks_34_of_34": bool(locks["all_unchanged"]),
    }
    simcache_ok = all(pass_flags[k] for k in (
        "total_live_in_1_75m_1_92m", "fade_duration_in_1_75_2_35", "ground_z_std_ge_5_5", "ground_vz_p75_ge_1_8",
        "ground_grain_to_pbd_in_0_92_1_08", "hero_vs_companion_ratio_ge_1_35",
        "zp99_in_94_109", "high_bulb_return_le_1_0", "low_vortex_recirc_in_15_35",
        "seam_dE_le_4_0", "empty_4cm_bins_le_4",
    ))
    lookdev_ok = all(pass_flags[k] for k in (
        "curl_interior_seethrough_le_4_5", "high_canopy_gap_le_1_2",
        "iso_e1_bald_le_0_16", "zero_4edge_clip", "aspect_3x4_verified",
    ))
    hlsl_py_sha = hashlib.sha256((OUT / "p25n_hlsl.py").read_bytes()).hexdigest().lower()

    fast_gate = {
        "tag": "P25N_Stage1",
        "asset": P25_TARGET,
        "map": P25_MAP,
        "palette": V16B_PAL_PKG,
        "spawn_rate": spawn_rate,
        "grain_size": GRAIN_P25N,
        "pbd_radius": PBD_RAD_P25N,
        "mgc": MGC_P25N,
        "sha256": sha,
        "editor_pid": pid,
        "editor_kept_open": True,
        "exposed_user_parameters": [
            "User.BoxHalfExtentX", "User.BoxHalfExtentY",
            "User.HeroFormationScale", "User.FadeOutDurationScale", "User.GroundDepthWave",
            "User.GrainSize", "User.PBDCollisionRadius", "User.MineralGrainContrast",
            "User.ColorTexture", "User.ColorMode", "User.CurtainThinness",
        ],
        "provenance": {
            "hlsl_file": str((OUT / "p25n_hlsl.py").resolve()),
            "hlsl_sha256": hlsl_py_sha,
            "gate_timestamp": datetime.now(timezone.utc).isoformat(),
        },
        "hlsl_physics_lint_pass": bool(all_lint_pass),
        "simcache_probe_pass": bool(simcache_ok),
        "fast_lookdev_or_sweep_pass": bool(lookdev_ok),
        "runtime_contracts_pass": bool(locks["all_unchanged"] and rc.get("compile_healthy")),
        "physics_lint": lint_summary,
        "stage_and_cameras": stage_info,
        "simcache_metrics": sc,
        "visual_1080p_metrics": vis,
        "pass_flags": pass_flags,
        "all_stage1_passed": all(pass_flags.values()),
        "elapsed_seconds": round(time.time() - t0, 1),
    }
    gate_p = dump("P25m_Stage1_FastGate.json", fast_gate)
    print("\n=== P25N STAGE 1 FAST GATE SUMMARY ===", flush=True)
    print(json.dumps({
        "sha256": sha,
        "editor_pid": pid,
        "simcache_metrics": {k: sc[k] for k in (
            "E1_particles_mean", "E2_valid_particles_mean", "Total_live_particles_mean",
            "zp99_cm", "hero_vs_companion_height_ratio", "ground_grain_to_pbd_diameter_ratio",
            "e2_body_grain_median_cm", "ground_z_std_cm", "ground_vz_p75_cm_s",
            "true_sheet_thickness_iqr_cm", "high_bulb_return_pct", "low_vortex_recirc_pct",
            "fade_duration_s", "fade_duration_all_s", "G_F_root_seam_dE2000_median",
            "G_G_empty_4cm_bins_max", "G_D3_max_abs_autocorr",
        )},
        "visual_1080p_metrics": {k: vis[k] for k in (
            "e2_topdown_coverage_pct", "curl_interior_seethrough_pct", "high_canopy_gap_pct",
            "iso_e1_bald_t10", "aspect_3x4_measured_ratio", "four_edge_clip_frames",
        )},
        "pass_flags": pass_flags,
        "all_stage1_passed": fast_gate["all_stage1_passed"],
        "elapsed_seconds": fast_gate["elapsed_seconds"],
    }, indent=2), flush=True)
    if fast_gate["all_stage1_passed"]:
        fuse_res = s1_fuse.assert_stage1_gate_passed(gate_p, hlsl_source_paths=[OUT / "p25n_hlsl.py"])
        print(f"  [STAGE-1 GATE FUSE PASS] {json.dumps(fuse_res)}", flush=True)
    else:
        failed = [k for k, v in pass_flags.items() if not v]
        print(f"  [STAGE-1 PARTIAL — NEED TUNING] Failed flags: {failed}", flush=True)
    return fast_gate


if __name__ == "__main__":
    fresh = "--fresh-editor" in sys.argv
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    sr = float(args[0]) if args else SPAWN_RATE_P25N
    run_stage1_p25m(spawn_rate=sr, fresh_editor=fresh)
