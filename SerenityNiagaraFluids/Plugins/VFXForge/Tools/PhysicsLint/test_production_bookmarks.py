#!/usr/bin/env python3
"""Unit tests for VFXForge-Suite v1.1 Bookmarks 2, 4.2, 4.3, and 5 (Pure Python + NumPy + OpenCV)."""

from __future__ import annotations

import csv
import os
import sys
import tempfile
import time
import unittest
from pathlib import Path

import cv2
import numpy as np

_THIS_DIR = Path(__file__).resolve().parent
_SUITE_ROOT = _THIS_DIR.parents[3]
_SCRIPTS_DIR = _SUITE_ROOT / "scripts"
_QC_SCRIPTS_DIR = _SUITE_ROOT / "skills" / "vfx-reference-art-qc" / "scripts"

for _p in (_THIS_DIR, _SCRIPTS_DIR, _QC_SCRIPTS_DIR):
    if str(_p) not in sys.path:
        sys.path.insert(0, str(_p))

import audit_1080p_framing_and_build_clean_compare as framing_mod  # noqa: E402
import niagara_hlsl_physics_lint as hlsl_lint  # noqa: E402
import run_standalone_csv_benchmark as csv_bench  # noqa: E402
from stage1_gate_fuse import Stage1GateFuseError, assert_stage1_gate_passed, compute_hlsl_sha256  # noqa: E402


class TestBookmark2HlslPhysicsLinterV11(unittest.TestCase):
    def test_both_simplex_0p5_and_ashima_0p6_analytical_gradients_match_finite_difference(self) -> None:
        rng = np.random.default_rng(123)
        # Avoid exact simplex cell boundary measure-zero kinks for 0.6 Ashima by sampling interior points
        pts = rng.uniform(-1.4, 1.4, size=(28, 3))
        eps = 1e-5
        for kernel in ("simplex_0p5_c3", "ashima_0p6_mod289"):
            _, ana_grad = hlsl_lint.snoise3_grad(pts, kernel=kernel)
            num_grad = np.zeros_like(ana_grad)
            for d in range(3):
                dp = np.zeros(3)
                dp[d] = eps
                vp, _ = hlsl_lint.snoise3_grad(pts + dp, kernel=kernel)
                vm, _ = hlsl_lint.snoise3_grad(pts - dp, kernel=kernel)
                num_grad[:, d] = (vp - vm) / (2.0 * eps)
            np.testing.assert_allclose(ana_grad, num_grad, rtol=3e-3, atol=3e-3, err_msg=f"Kernel {kernel} grad mismatch")

    def test_curl3_is_divergence_free_and_soft_clip_tames_p99_cavitation(self) -> None:
        raw_div = hlsl_lint.audit_divergence(lambda p: hlsl_lint.curl3(p, freq=1.0, gain=2.0), grid_n=14)
        self.assertLess(raw_div["divergence_rms"], 0.05)

        clipped_div = hlsl_lint.audit_divergence(
            lambda p: hlsl_lint.curl3(p, freq=1.0, gain=2.0, soft_clip_vmax=1.2), grid_n=14
        )
        self.assertLess(clipped_div["centrifugal_v2_over_r_ratio"], raw_div["centrifugal_v2_over_r_ratio"])

    def test_jacobian_folding_detects_overwarped_sdf_on_both_kernels(self) -> None:
        for kernel in ("simplex_0p5_c3", "ashima_0p6_mod289"):
            bad_res = hlsl_lint.lint_hlsl_source("", domain_warp_amplitude=0.9, domain_warp_frequency=1.5, simplex_kernel=kernel)
            self.assertFalse(bad_res["physics_lint_pass"])
            self.assertGreater(bad_res["numeric_physics_audit"]["jacobian_audit"]["folding_fraction_det_le_zero"], 0.05)

            good_res = hlsl_lint.lint_hlsl_source("", domain_warp_amplitude=0.04, domain_warp_frequency=1.0, simplex_kernel=kernel)
            self.assertTrue(good_res["physics_lint_pass"])
            self.assertLess(good_res["numeric_physics_audit"]["jacobian_audit"]["folding_fraction_det_le_zero"], 0.01)

    def test_static_hlsl_v11_catches_sign_step_startup_ramp_and_comment_drift(self) -> None:
        buggy = """
        // Header spec: swirl_gain = 120.0
        float swirl_gain = 195.0;
        float n = frac(sin(dot(pos.xy, float2(12.9898, 78.233))) * 43758.5453);
        vel *= (1.0 - 0.1 * mask);
        vel.x += sign(pos.x) * 35.0 * DeltaTime;
        force += step(0.25, mask) * float3(1, 0, 0);
        if (pos.x * vel.x > 0.0) { vel.x = 0.0; }
        float3 v_curl = curl_vel * swirl_gain;
        vel += v_curl * tanh(length(v_curl) / 100.0) * DeltaTime;
        """
        res = hlsl_lint.lint_hlsl_source(buggy, voxel_size=4.0, force_sigma=1.0)
        self.assertFalse(res["physics_lint_pass"])
        self.assertLess(res["elapsed_seconds"], 3.0)
        rules = {f["rule_id"] for f in res["findings"]}
        self.assertIn("HLSL_PHYS_001_FPS_DEPENDENT_DAMPING", rules)
        self.assertIn("HLSL_PHYS_002b_INLINE_SIGN_OR_STEP_VELOCITY_JUMP", rules)
        self.assertIn("HLSL_PHYS_003_FP32_SIN_HASH_INSTABILITY", rules)
        self.assertIn("HLSL_PHYS_004_ONE_SIDED_WALL_BOUNDARY", rules)
        self.assertIn("HLSL_PHYS_005b_MISSING_VORTEX_STARTUP_RAMP", rules)
        self.assertIn("HLSL_PHYS_007_SUB_VOXEL_FORCE_SPIKE", rules)
        self.assertIn("HLSL_DOC_001_COMMENT_CONSTANT_DRIFT", rules)

        # Clean compliant HLSL with smoothstep(0, t_ramp, SystemAge) + smooth rsqrt sign replacement + matching doc -> 0 errors, 0 warnings
        clean = """
        // Header spec: swirl_gain = 120.0
        float swirl_gain = 120.0;
        float startup_ramp = smoothstep(0.0, 0.8, SystemAge);
        float3 v_curl = curl_vel * (swirl_gain * startup_ramp);
        float spd = length(v_curl);
        float3 clipped = (spd > 1e-5) ? (v_curl * (120.0 * tanh(spd / 120.0) / spd)) : float3(0, 0, 0);
        float smooth_dir = pos.x * rsqrt(pos.x * pos.x + 16.0);
        vel = lerp(vel, clipped + float3(smooth_dir * 10.0, 0.0, 0.0), 1.0 - exp(-4.0 * smoothstep(0.0, 1.0, mask) * DeltaTime));
        """
        clean_res = hlsl_lint.lint_hlsl_source(clean, voxel_size=4.0, force_sigma=2.5)
        self.assertTrue(clean_res["physics_lint_pass"])
        self.assertEqual(clean_res["error_count"], 0)
        self.assertEqual(clean_res["warning_count"], 0)

    def test_vertical_flux_and_pbd_depth_shear_cancellation_006b(self) -> None:
        # 1. Unbalanced one-way upward flux -> FAIL
        unbalanced = hlsl_lint.audit_vertical_flux_conservation(lambda z: 0.5 + z, 0.0, 1.0)
        self.assertFalse(unbalanced["flux_balance_pass"])
        self.assertFalse(unbalanced["pass"])

        # 2. Symmetric cos(pi * z) balances flux == 0, BUT zero-crossing is z_0 = 0.50 > 0.45 * H_min -> FAIL PBD Depth-Shear!
        high_shear = hlsl_lint.audit_vertical_flux_conservation(lambda z: -np.cos(np.pi * z), 0.0, 1.0)
        self.assertTrue(high_shear["flux_balance_pass"])
        self.assertFalse(high_shear["pbd_depth_shear_pass"])
        self.assertFalse(high_shear["pass"])

        # 3. Compact bottom boundary return profile w(u) = 1 - 4*(1-u)^3 -> integral == 0 AND z_0 ~ 0.370 <= 0.45 -> PASS!
        compact_return = hlsl_lint.audit_vertical_flux_conservation(lambda u: 1.0 - 4.0 * ((1.0 - u) ** 3), 0.0, 1.0)
        self.assertTrue(compact_return["flux_balance_pass"])
        self.assertTrue(compact_return["pbd_depth_shear_pass"])
        self.assertLessEqual(compact_return["zero_crossing_above_floor"], 0.45)
        self.assertTrue(compact_return["pass"])

        # 4. If shallow trough dips to H_min = 0.60 * H, allowed z_0 drops to 0.45 * 0.60 = 0.27 -> z_0 = 0.37 now caught!
        shallow_trough_fail = hlsl_lint.audit_vertical_flux_conservation(
            lambda u: 1.0 - 4.0 * ((1.0 - u) ** 3), 0.0, 1.0, h_min=0.60
        )
        self.assertFalse(shallow_trough_fail["pbd_depth_shear_pass"])


class TestBookmark4CsvAndFramingV11(unittest.TestCase):
    def test_csv_wall_clock_command_gpu_contention_and_headroom_verdicts(self) -> None:
        # 1. Command builder must NEVER use -BenchmarkSeconds; must include -NoVSync -csvGpuStats & CsvProfile Stop before Quit
        cmd = csv_bench.build_standalone_command(
            "UnrealEditor.exe",
            "TestProj.uproject",
            "/Game/Maps/PerfMap",
            duration_seconds=60.0,
            cameras=["CamA", "CamB"],
            capture_frames=3600,
        )
        joined = " ".join(cmd)
        self.assertNotIn("-BenchmarkSeconds", joined)
        self.assertNotIn("-Benchmark", joined)
        self.assertIn("-NoVSync", cmd)
        self.assertIn("-csvGpuStats", cmd)
        self.assertIn("-ExitAfterCsvProfiling", cmd)
        csv_exec_arg = next(a for a in cmd if a.startswith("-csvExecCmds="))
        self.assertLess(csv_exec_arg.index("3600:CsvProfile Stop"), csv_exec_arg.index("3606:Quit"))

        # 2. GPU contention detector flags concurrent UnrealEditor.exe
        cont = csv_bench.detect_gpu_process_contention(
            process_rows=[{"name": "UnrealEditor.exe", "pid": 999991}, {"name": "explorer.exe", "pid": 1200}]
        )
        self.assertTrue(cont["contention_detected"])
        self.assertTrue(cont["concurrent_unreal_editor_detected"])

        clean_cont = csv_bench.detect_gpu_process_contention(
            process_rows=[{"name": "explorer.exe", "pid": 1200}]
        )
        self.assertFalse(clean_cont["contention_detected"])

        # 3. Headroom verdicts: PASS_WITH_HEADROOM vs MARGINAL_AT_RISK vs FAIL + footer flush detection
        with tempfile.TemporaryDirectory() as tmp:
            for steady_ms, expected_verdict in (
                (10.50, "PASS_WITH_HEADROOM"),
                (16.35, "MARGINAL_AT_RISK"),  # 16.67 - 16.35 = 0.32ms < 0.50ms safety headroom!
                (17.10, "FAIL"),
            ):
                csv_file = Path(tmp) / f"Profile_{steady_ms}.csv"
                with csv_file.open("w", encoding="utf-8", newline="") as f:
                    w = csv.writer(f)
                    w.writerow(["FrameTime", "GPUTime", "RenderThreadTime", "GameThreadTime"])
                    w.writerow(["82.5", "75.0", "80.1", "40.2"])
                    for _ in range(100):
                        w.writerow([f"{steady_ms:.2f}", f"{steady_ms - 0.5:.2f}", "6.2", "4.1"])
                    w.writerow(["[Startup]", "CaptureDuration", "60.12", "EndTimestamp", "1797600000"])

                rep = csv_bench.parse_ue_csv_profile(
                    csv_file,
                    warmup_frames=1,
                    target_p95_frame_ms=16.67,
                    safety_headroom_ms=0.50,
                )
                self.assertTrue(rep["csv_footer_flushed"])
                self.assertTrue(rep["gpu_time_column_flushed"])
                self.assertEqual(rep["certification"]["verdict_status"], expected_verdict)

    def test_exact_1920x1080_clean_compare_post_scan_and_matched_roi_motion_grain(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_dir = Path(tmp)
            ref_dir = tmp_dir / "ref"
            ren_dir = tmp_dir / "ren"
            ref_dir.mkdir()
            ren_dir.mkdir()

            rng = np.random.default_rng(7)
            base_pattern = rng.integers(30, 235, size=(1080, 1920, 3), dtype=np.uint8)
            # Clear 20px border to pure black so 4-edge framing passes cleanly
            base_pattern[:20, :] = 0
            base_pattern[-20:, :] = 0
            base_pattern[:, :20] = 0
            base_pattern[:, -20:] = 0

            ref_frames = []
            ue_frames = []
            for i in range(12):
                # Shift interior pattern right by 4px/frame so Farneback sees clean real motion
                shifted_sharp = np.zeros_like(base_pattern)
                shifted_sharp[120:960, 160:1760] = np.roll(base_pattern[120:960, 160:1760], shift=i * 4, axis=1)
                # UE version: blur micro-grain slightly so HP / Mid-band DoG difference is measurable
                shifted_soft = cv2.GaussianBlur(shifted_sharp, (0, 0), sigmaX=2.2, sigmaY=2.2)
                shifted_soft[:20, :] = 0
                shifted_soft[-20:, :] = 0
                shifted_soft[:, :20] = 0
                shifted_soft[:, -20:] = 0

                ref_frames.append(shifted_sharp)
                ue_frames.append(shifted_soft)
                cv2.imwrite(str(ref_dir / f"f_{i:03d}.png"), cv2.cvtColor(shifted_sharp, cv2.COLOR_RGB2BGR))
                cv2.imwrite(str(ren_dir / f"f_{i:03d}.png"), cv2.cvtColor(shifted_soft, cv2.COLOR_RGB2BGR))

            ok_audit = framing_mod.audit_full_sequence_framing(ue_frames)
            self.assertEqual(ok_audit["scanned_frames"], 12)
            self.assertTrue(ok_audit["four_edge_full_frame_pass"])

            # Build horizontal_1920x1080 -> MUST be EXACT 1920x1080 (959 + 2px @ x=959..961 + 959), NEVER 1922x1080!
            out_mp4 = tmp_dir / "ClientCompare_1920.mp4"
            vid_meta = framing_mod.build_clean_side_by_side_video(
                ref_dir,
                ren_dir,
                out_mp4,
                fps=30.0,
                layout="horizontal_1920x1080",
            )
            self.assertEqual(vid_meta["output_resolution"], [1920, 1080])
            self.assertEqual(vid_meta["divider_x_range"], [959, 961])
            self.assertFalse(vid_meta["client_text_or_version_overlay"])
            self.assertTrue(vid_meta["letterbox_post_scan"]["letterbox_zero_banner_pass"])
            self.assertEqual(vid_meta["letterbox_post_scan"]["letterbox_banner_pixel_count"], 0)

            decoded, _ = framing_mod.load_timed_frames(out_mp4, assumed_fps=30.0)
            self.assertEqual(decoded[0].shape[1], 1920)
            self.assertEqual(decoded[0].shape[0], 1080)

            # Matched Inner Active ROI audit (excluding borders & letterbox)
            roi_audit = framing_mod.audit_matched_roi_motion_and_grain(
                (ref_frames, ue_frames),
                inner_active_roi_norm=(0.20, 0.20, 0.80, 0.80),
                dt_seconds=(0.10, 0.25),
                fps=30.0,
                strip_letterbox=False,
            )
            self.assertIn("dt_0.10s", roi_audit["motion_by_dt"])
            self.assertIn("dt_0.25s", roi_audit["motion_by_dt"])
            self.assertGreater(roi_audit["motion_by_dt"]["dt_0.10s"]["ref"]["center_p50_px_per_sec"], 20.0)
            self.assertGreater(
                roi_audit["particle_grain_sharpness"]["ref"]["hp_to_mid_dog_ratio"],
                roi_audit["particle_grain_sharpness"]["ue"]["hp_to_mid_dog_ratio"],
            )


class TestBookmark5Stage1HardFuseV11(unittest.TestCase):
    def test_recursive_pass_flags_and_hlsl_sha256_provenance_fuse(self) -> None:
        # 1. Deeply nested pass_flags with a single False leaf MUST trip the fuse!
        with self.assertRaises(Stage1GateFuseError):
            assert_stage1_gate_passed(
                {
                    "hlsl_physics_lint_pass": True,
                    "simcache_probe_pass": True,
                    "fast_lookdev_or_sweep_pass": True,
                    "runtime_contracts_pass": True,
                    "sub_audits": {
                        "simcache": {
                            "pass_flags": {
                                "occupancy_ok": True,
                                "seam_de2000_ok": False,
                            }
                        }
                    },
                }
            )

        # 2. Pure modular nested pass_flags JSON + live HLSL SHA-256 verification
        with tempfile.TemporaryDirectory() as tmp:
            hlsl_p = Path(tmp) / "FluidScratchPad.hlsl"
            hlsl_p.write_text("vel = lerp(vel, target, 1.0 - exp(-4.0 * DeltaTime));\n", encoding="utf-8")
            sha_v1 = compute_hlsl_sha256(hlsl_p)

            gate_json = Path(tmp) / "stage1_gate.json"
            gate_payload = {
                "hlsl_path": str(hlsl_p),
                "hlsl_sha256": sha_v1,
                "lint_module": {"pass_flags": {"no_folding": True, "pbd_shear_ok": True}},
                "simcache_module": {"pass_flags": {"seam_ok": True, "nested": {"overhang_ok": True}}},
            }
            gate_json.write_text(__import__("json").dumps(gate_payload), encoding="utf-8")

            # Exact SHA-256 + 100% recursive pass_flags True -> PASS
            verified = assert_stage1_gate_passed(gate_json)
            self.assertEqual(verified["hlsl_sha256"], sha_v1)

            # Mutate HLSL on disk by 1 character without regenerating Stage-1 JSON -> MUST TRIP STALE HLSL FUSE!
            hlsl_p.write_text("vel = lerp(vel, target, 1.0 - exp(-5.0 * DeltaTime));\n", encoding="utf-8")
            with self.assertRaises(Stage1GateFuseError):
                assert_stage1_gate_passed(gate_json)

            # Timestamp fallback: source_mtime > gate_timestamp -> MUST TRIP STALE TIMESTAMP FUSE!
            ts_gate = {
                "gate_timestamp": time.time() - 120.0,
                "lint_module": {"pass_flags": {"ok": True}},
            }
            os.utime(hlsl_p, (time.time(), time.time()))
            with self.assertRaises(Stage1GateFuseError):
                assert_stage1_gate_passed(ts_gate, hlsl_source_paths=[hlsl_p])


if __name__ == "__main__":
    unittest.main()
