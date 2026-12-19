#!/usr/bin/env python3
"""Bookmark 2 (v1.1) — Fast (< 3s) Static + NumPy Mathematical & Physics Linter for Niagara Scratch Pad HLSL.

Provides both:
  1. Static AST/regex HLSL physics & doc-consistency linter (`lint_hlsl_source`) catching:
     - `HLSL_PHYS_001`: FPS-dependent velocity damping without analytical `DeltaTime` (`exp(-k * dt)`)
     - `HLSL_PHYS_002`: Discontinuous `if (...)` step cuts on velocity/force fields without C0/C1 `smoothstep`
     - `HLSL_PHYS_002b`: Inline discontinuous `sign(...)` or `step(...)` jumps applied directly to velocity/force
     - `HLSL_PHYS_003`: FP32-unstable `sin(... * 43758.5)` trig hashes
     - `HLSL_PHYS_004`: One-sided wall boundary clamps (`if (x * vx > 0)`) leaving inward suction unclamped
     - `HLSL_PHYS_005`: Unclipped Simplex curl centrifugal acceleration (`p99 |grad n| ~ 2.4x p50 -> ~6x V^2/R`)
     - `HLSL_PHYS_005b`: Full-amplitude curl/swirl/vortex at `SystemAge == 0` lacking `smoothstep(0, t_ramp, SystemAge)`
     - `HLSL_PHYS_006`: Unbalanced vertical top-suction without bottom return flow
     - `HLSL_DOC_001`: Constant drift between header/comment documentation (`param = X`) and HLSL body assignment (`param = Y`)
  2. Vectorized NumPy pre-GPU math verification templates (< 0.5s):
     - `snoise3_grad(pts, kernel="simplex_0p5_c3" | "ashima_0p6_mod289")` (`SNOISE3_GRAD`: dual-kernel 1:1 derivatives)
     - `curl2(...)` & `curl3(..., kernel=...)` (`CURL2` / `CURL3`)
     - `audit_jacobian_folding(...)` (`det(J) <= 0` < 1%)
     - `audit_divergence(...)` (`div(v)` RMS & P99)
     - `audit_vertical_flux_conservation(..., h_min=..., max_zero_crossing_ratio=0.45)`
       (`integral_0^H w(z) dz ~ 0` PLUS `HLSL_PHYS_006b` PBD Depth-Shear Cancellation `z_0 <= 0.45 * H_min`)
     - `audit_subvoxel_sigma(force_sigma, voxel_size)` (`sigma >= 0.5 * voxel_size`)
"""

from __future__ import annotations

import argparse
import json
import re
import time
from pathlib import Path
from typing import Any, Callable, Sequence

import numpy as np

SUPPORTED_SIMPLEX_KERNELS = ("simplex_0p5_c3", "ashima_0p6_mod289")

_GRAD3_TABLE = np.array(
    [
        [1, 1, 0], [-1, 1, 0], [1, -1, 0], [-1, -1, 0],
        [1, 0, 1], [-1, 0, 1], [1, 0, -1], [-1, 0, -1],
        [0, 1, 1], [0, -1, 1], [0, 1, -1], [0, -1, -1],
    ],
    dtype=np.float64,
)


def _pcg_hash3(ix: np.ndarray, iy: np.ndarray, iz: np.ndarray) -> np.ndarray:
    h = (
        (ix.astype(np.int64) & 0xFFFFFFFF) * 374761393
        + (iy.astype(np.int64) & 0xFFFFFFFF) * 668265263
        + (iz.astype(np.int64) & 0xFFFFFFFF) * 2147483647
    ) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return (h ^ (h >> 16)) % 12


def _ashima_mod289(x: np.ndarray) -> np.ndarray:
    return x - np.floor(x * (1.0 / 289.0)) * 289.0


def _ashima_permute(x: np.ndarray) -> np.ndarray:
    return _ashima_mod289(((x * 34.0) + 1.0) * x)


def _ashima_grad3(ix: np.ndarray, iy: np.ndarray, iz: np.ndarray) -> np.ndarray:
    """Exact Ashima Arts `snoise3D` `mod289` 7x7 gradient projection + `taylorInvSqrt` normalization."""
    mx = _ashima_mod289(ix.astype(np.float64))
    my = _ashima_mod289(iy.astype(np.float64))
    mz = _ashima_mod289(iz.astype(np.float64))
    p = _ashima_permute(_ashima_permute(_ashima_permute(mz) + my) + mx)

    ns_z = 0.142857142857  # 1.0 / 7.0
    ns_x = 2.0 * ns_z
    ns_y = 0.5 * ns_z - 1.0  # -13/14

    j = p - 49.0 * np.floor(p * ns_z * ns_z)
    x_ = np.floor(j * ns_z)
    y_ = np.floor(j - 7.0 * x_)

    x = x_ * ns_x + ns_y
    y = y_ * ns_x + ns_y
    h = 1.0 - np.abs(x) - np.abs(y)

    sx = np.floor(x) * 2.0 + 1.0
    sy = np.floor(y) * 2.0 + 1.0
    sh = np.where(h <= 0.0, -1.0, 0.0)

    ax = x + sx * sh
    ay = y + sy * sh
    g = np.stack([ax, ay, h], axis=-1)
    norm = 1.79284291400159 - 0.85373472095314 * np.sum(g * g, axis=-1, keepdims=True)
    return g * norm


def snoise3_grad(
    pts: np.ndarray,
    kernel: str = "simplex_0p5_c3",
) -> tuple[np.ndarray, np.ndarray]:
    """Vectorized 3D Simplex Noise + exact analytical gradient (`SNOISE3_GRAD`).

    Args:
        pts: Array of shape `(..., 3)` in float32/float64.
        kernel:
          - `"simplex_0p5_c3"` (default): `r^2 = 0.5`, scale `52.0` (strict C^3 face continuity, `div(curl) == 0`).
          - `"ashima_0p6_mod289"`: Ashima `mod289` `r^2 = 0.6`, scale `42.0` for exact 1:1 derivative parity with Ashima HLSL shaders.
    """
    if kernel not in SUPPORTED_SIMPLEX_KERNELS:
        raise ValueError(f"Unsupported kernel {kernel!r}; expected one of {SUPPORTED_SIMPLEX_KERNELS}")

    p = np.asarray(pts, dtype=np.float64)
    orig_shape = p.shape[:-1]
    flat = p.reshape(-1, 3)
    n = flat.shape[0]

    f3 = 1.0 / 3.0
    g3 = 1.0 / 6.0

    s = (flat[:, 0] + flat[:, 1] + flat[:, 2]) * f3
    ijk = np.floor(flat + s[:, None]).astype(np.int64)
    t = (ijk[:, 0] + ijk[:, 1] + ijk[:, 2]) * g3
    x0 = flat - (ijk - t[:, None])

    order = np.argsort(-x0, axis=1)
    o1 = np.zeros((n, 3), dtype=np.int64)
    o2 = np.zeros((n, 3), dtype=np.int64)
    rows = np.arange(n)
    o1[rows, order[:, 0]] = 1
    o2[rows, order[:, 0]] = 1
    o2[rows, order[:, 1]] = 1

    c_offsets = [
        np.zeros((n, 3), dtype=np.int64),
        o1,
        o2,
        np.ones((n, 3), dtype=np.int64),
    ]
    x_corners = [
        x0,
        x0 - o1 + g3,
        x0 - o2 + 2.0 * g3,
        x0 - 1.0 + 3.0 * g3,
    ]

    is_ashima = kernel == "ashima_0p6_mod289"
    r2_cutoff = 0.6 if is_ashima else 0.5
    norm_scale = 42.0 if is_ashima else 52.0

    val = np.zeros(n, dtype=np.float64)
    grad = np.zeros((n, 3), dtype=np.float64)

    for c_idx in range(4):
        ci = ijk + c_offsets[c_idx]
        xc = x_corners[c_idx]
        if is_ashima:
            gi = _ashima_grad3(ci[:, 0], ci[:, 1], ci[:, 2])
        else:
            gi = _GRAD3_TABLE[_pcg_hash3(ci[:, 0], ci[:, 1], ci[:, 2])]

        tc = r2_cutoff - np.sum(xc * xc, axis=1)
        mask = tc > 0.0
        if np.any(mask):
            t_m = tc[mask]
            t2 = t_m * t_m
            t4 = t2 * t2
            g_m = gi[mask]
            x_m = xc[mask]
            gdot = np.sum(g_m * x_m, axis=1)
            val[mask] += t4 * gdot
            grad[mask] += (t4[:, None] * g_m) - (8.0 * (t2 * t_m * gdot)[:, None] * x_m)

    return (val * norm_scale).reshape(orig_shape), (grad * norm_scale).reshape(p.shape)


def soft_clip_velocity(vel: np.ndarray, v_max: float) -> np.ndarray:
    """Smooth C-infinity `tanh` velocity limiter preventing p99 vortex core cavitation."""
    v = np.asarray(vel, dtype=np.float64)
    if v_max <= 0.0:
        return v
    spd = np.linalg.norm(v, axis=-1, keepdims=True)
    scale = np.where(spd > 1e-8, (v_max * np.tanh(spd / v_max)) / np.maximum(spd, 1e-8), 1.0)
    return v * scale


def curl2(
    pts2d: np.ndarray,
    freq: float = 1.0,
    gain: float = 1.0,
    z_slice: float = 0.0,
    soft_clip_vmax: float | None = None,
    kernel: str = "simplex_0p5_c3",
) -> np.ndarray:
    """Divergence-free 2D curl noise `(dPsi/dy, -dPsi/dx)` from analytical `SNOISE3_GRAD` (`CURL2`)."""
    p2 = np.asarray(pts2d, dtype=np.float64)
    z_col = np.full(p2.shape[:-1] + (1,), z_slice, dtype=np.float64)
    p3 = np.concatenate([p2 * freq, z_col], axis=-1)
    _, grad = snoise3_grad(p3, kernel=kernel)
    v2 = np.stack([grad[..., 1], -grad[..., 0]], axis=-1) * (freq * gain)
    if soft_clip_vmax is not None and soft_clip_vmax > 0.0:
        v2 = soft_clip_velocity(v2, soft_clip_vmax)
    return v2


def curl3(
    pts3d: np.ndarray,
    freq: float = 1.0,
    gain: float = 1.0,
    soft_clip_vmax: float | None = None,
    kernel: str = "simplex_0p5_c3",
) -> np.ndarray:
    """Divergence-free 3D curl noise `nabla x A` from analytical `SNOISE3_GRAD` (`CURL3`)."""
    p = np.asarray(pts3d, dtype=np.float64) * freq
    _, gx = snoise3_grad(p, kernel=kernel)
    _, gy = snoise3_grad(p + np.array([31.416, -17.32, 9.81]), kernel=kernel)
    _, gz = snoise3_grad(p + np.array([-19.13, 42.77, -23.5]), kernel=kernel)
    c = np.stack(
        [
            gz[..., 1] - gy[..., 2],
            gx[..., 2] - gz[..., 0],
            gy[..., 0] - gx[..., 1],
        ],
        axis=-1,
    ) * (freq * gain)
    if soft_clip_vmax is not None and soft_clip_vmax > 0.0:
        c = soft_clip_velocity(c, soft_clip_vmax)
    return c


def audit_jacobian_folding(
    warp_map_fn: Callable[[np.ndarray], np.ndarray],
    bounds_min: tuple[float, ...] = (-2.0, -2.0, -2.0),
    bounds_max: tuple[float, ...] = (2.0, 2.0, 2.0),
    grid_n: int = 28,
    eps: float = 1e-3,
    max_folding_fraction: float = 0.01,
) -> dict[str, Any]:
    """Verify domain-warped mapping `F(p) = p + warp(p)` is injective (`det(J) > 0`, folding `< 1%`)."""
    dim = len(bounds_min)
    axes = [np.linspace(bounds_min[d], bounds_max[d], grid_n, dtype=np.float64) for d in range(dim)]
    mesh = np.stack(np.meshgrid(*axes, indexing="ij"), axis=-1).reshape(-1, dim)

    jac = np.zeros((mesh.shape[0], dim, dim), dtype=np.float64)
    for d in range(dim):
        delta = np.zeros(dim, dtype=np.float64)
        delta[d] = eps
        fp = np.asarray(warp_map_fn(mesh + delta), dtype=np.float64)
        fm = np.asarray(warp_map_fn(mesh - delta), dtype=np.float64)
        jac[:, :, d] = (fp - fm) / (2.0 * eps)

    dets = np.linalg.det(jac)
    folding_fraction = float(np.mean(dets <= 0.0))
    return {
        "dim": dim,
        "sample_count": int(dets.size),
        "min_det_j": float(np.min(dets)),
        "p01_det_j": float(np.percentile(dets, 1.0)),
        "mean_det_j": float(np.mean(dets)),
        "folding_fraction_det_le_zero": folding_fraction,
        "max_allowed_folding_fraction": float(max_folding_fraction),
        "pass": bool(folding_fraction <= max_folding_fraction),
    }


def audit_divergence(
    vel_fn: Callable[[np.ndarray], np.ndarray],
    bounds_min: tuple[float, ...] = (-1.5, -1.5, -1.5),
    bounds_max: tuple[float, ...] = (1.5, 1.5, 1.5),
    grid_n: int = 20,
    eps: float = 1e-3,
) -> dict[str, Any]:
    """Measure numerical divergence `nabla . v` and speed `p99 / p50` centrifugal cavitation ratio."""
    dim = len(bounds_min)
    axes = [np.linspace(bounds_min[d], bounds_max[d], grid_n, dtype=np.float64) for d in range(dim)]
    mesh = np.stack(np.meshgrid(*axes, indexing="ij"), axis=-1).reshape(-1, dim)

    v0 = np.asarray(vel_fn(mesh), dtype=np.float64)
    speeds = np.linalg.norm(v0, axis=-1)
    div = np.zeros(mesh.shape[0], dtype=np.float64)
    for d in range(dim):
        delta = np.zeros(dim, dtype=np.float64)
        delta[d] = eps
        vp = np.asarray(vel_fn(mesh + delta), dtype=np.float64)[:, d]
        vm = np.asarray(vel_fn(mesh - delta), dtype=np.float64)[:, d]
        div += (vp - vm) / (2.0 * eps)

    p50 = float(np.percentile(speeds, 50.0))
    p99 = float(np.percentile(speeds, 99.0))
    ratio = (p99 / p50) if p50 > 1e-9 else 1.0
    return {
        "speed_p50": p50,
        "speed_p99": p99,
        "speed_p99_to_p50_ratio": float(ratio),
        "centrifugal_v2_over_r_ratio": float(ratio * ratio),
        "divergence_rms": float(np.sqrt(np.mean(div * div))),
        "divergence_p99_abs": float(np.percentile(np.abs(div), 99.0)),
    }


def _find_return_layer_zero_crossing_above_floor(z: np.ndarray, w: np.ndarray) -> float | None:
    """Find sign-reversal height `z_0 - z_min` of the bottom return-flow layer."""
    z_min = float(z[0])
    crossings: list[float] = []
    for i in range(len(w) - 1):
        w0, w1 = float(w[i]), float(w[i + 1])
        if w0 == 0.0 and w1 == 0.0:
            continue
        if w0 == 0.0:
            if i > 0 and float(w[i - 1]) * w1 < 0.0:
                crossings.append(float(z[i]) - z_min)
        elif w0 * w1 < 0.0:
            frac = abs(w0) / max(abs(w1 - w0), 1e-12)
            z_cross = float(z[i]) + frac * float(z[i + 1] - z[i])
            crossings.append(z_cross - z_min)
    if not crossings:
        return None
    # Primary sign-reversal boundary separating bottom return layer from upper feed layer
    return float(crossings[0])


def audit_vertical_flux_conservation(
    vz_profile_fn: Callable[[np.ndarray], np.ndarray] | Sequence[float],
    z_min: float = 0.0,
    z_max: float = 1.0,
    samples: int = 512,
    max_normalized_imbalance: float = 0.08,
    *,
    h_min: float | None = None,
    max_zero_crossing_ratio: float = 0.45,
    enforce_pbd_depth_shear: bool = True,
) -> dict[str, Any]:
    """Verify `integral_{z_min}^{z_max} w(z) dz ~ 0` AND `HLSL_PHYS_006b` PBD Depth-Shear (`z_0 <= 0.45 * H_min`).

    If the bottom return-flow sign-reversal height `z_0` rises above `0.45 * H_min` into shallow troughs,
    PBD inter-particle friction locks the opposing shear layers and cancels >75% of surface suction velocity.
    Example compliant analytical profile: `w(u) = 1.0 - 4.0 * (1.0 - u)**3` (`integral == 0`, `z_0 ~ 0.370 * H <= 0.45 * H`).
    """
    if callable(vz_profile_fn):
        z = np.linspace(z_min, z_max, samples, dtype=np.float64)
        w = np.asarray(vz_profile_fn(z), dtype=np.float64)
    else:
        w = np.asarray(list(vz_profile_fn), dtype=np.float64)
        if w.size < 2:
            raise ValueError("vz_profile_fn sequence must contain at least 2 samples.")
        z = np.linspace(z_min, z_max, w.size, dtype=np.float64)

    integral = float(np.trapezoid(w, z) if hasattr(np, "trapezoid") else np.trapz(w, z))
    span = max(abs(z_max - z_min), 1e-9)
    h_min_eff = float(h_min) if (h_min is not None and h_min > 0.0) else span
    mean_abs = float(np.mean(np.abs(w)))
    norm_imbalance = (abs(integral) / (mean_abs * span)) if mean_abs > 1e-9 else 0.0
    flux_ok = bool(norm_imbalance <= max_normalized_imbalance)

    z0_above_floor = _find_return_layer_zero_crossing_above_floor(z, w)
    max_allowed_z0 = float(max_zero_crossing_ratio) * h_min_eff
    if mean_abs <= 1e-9:
        shear_ok = True
        z0_ratio = 0.0
    elif z0_above_floor is None:
        shear_ok = False
        z0_ratio = 1.0
    else:
        z0_ratio = z0_above_floor / max(h_min_eff, 1e-9)
        shear_ok = bool(z0_above_floor <= max_allowed_z0 + 1e-6)

    overall_pass = bool(flux_ok and (shear_ok if enforce_pbd_depth_shear else True))
    return {
        "z_min": float(z_min),
        "z_max": float(z_max),
        "h_min": h_min_eff,
        "flux_integral": integral,
        "mean_abs_vz": mean_abs,
        "normalized_flux_imbalance": float(norm_imbalance),
        "flux_balance_pass": flux_ok,
        "zero_crossing_above_floor": z0_above_floor,
        "max_allowed_z0_above_floor": max_allowed_z0,
        "zero_crossing_to_h_min_ratio": round(float(z0_ratio), 5),
        "max_zero_crossing_ratio": float(max_zero_crossing_ratio),
        "pbd_depth_shear_pass": shear_ok,
        "pass": overall_pass,
    }


def audit_subvoxel_sigma(force_sigma: float, voxel_size: float) -> dict[str, Any]:
    """Reject force/impulse kernels narrower than `0.5 * voxel_size`."""
    if voxel_size <= 0.0:
        raise ValueError("voxel_size must be > 0")
    ratio = float(force_sigma) / float(voxel_size)
    return {
        "force_sigma": float(force_sigma),
        "voxel_size": float(voxel_size),
        "sigma_to_voxel_ratio": ratio,
        "min_required_sigma": 0.5 * float(voxel_size),
        "pass": bool(ratio >= 0.5),
    }


def _strip_hlsl_comments(code: str) -> str:
    code = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), code, flags=re.DOTALL)
    code = re.sub(r"//[^\n]*", "", code)
    return code


def _audit_comment_constant_drift(raw_code: str, clean_code: str, source_name: str) -> list[dict[str, Any]]:
    """`HLSL_DOC_001`: Catch numeric constant mismatches between header/comments (`param = X`) and HLSL body (`param = Y`)."""
    doc_specs: dict[str, tuple[float, int, str]] = {}
    doc_pat = re.compile(r"(?<![=!<>])\b([A-Za-z_][A-Za-z0-9_]{2,})\s*=\s*([-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?)f?\b(?![=])")

    # Extract comment text with 1-based line numbers
    raw_lines = raw_code.splitlines()
    in_block = False
    for idx, line in enumerate(raw_lines):
        lineno = idx + 1
        comment_chunks: list[str] = []
        cur = line
        if in_block:
            end_pos = cur.find("*/")
            if end_pos >= 0:
                comment_chunks.append(cur[:end_pos])
                cur = cur[end_pos + 2 :]
                in_block = False
            else:
                comment_chunks.append(cur)
                cur = ""
        while "/*" in cur:
            s_pos = cur.find("/*")
            e_pos = cur.find("*/", s_pos + 2)
            if e_pos >= 0:
                comment_chunks.append(cur[s_pos + 2 : e_pos])
                cur = cur[:s_pos] + " " + cur[e_pos + 2 :]
            else:
                comment_chunks.append(cur[s_pos + 2 :])
                cur = cur[:s_pos]
                in_block = True
                break
        if "//" in cur:
            comment_chunks.append(cur[cur.find("//") + 2 :])

        for chunk in comment_chunks:
            for m in doc_pat.finditer(chunk):
                ident = m.group(1)
                if ident.lower() in {"true", "false", "float", "int", "uint", "det", "fps", "res"}:
                    continue
                try:
                    val = float(m.group(2))
                except ValueError:
                    continue
                if ident not in doc_specs:
                    doc_specs[ident] = (val, lineno, m.group(0).strip())

    if not doc_specs:
        return []

    drift_findings: list[dict[str, Any]] = []
    clean_lines = clean_code.splitlines()
    assign_pat = re.compile(
        r"(?<![=!<>])\b([A-Za-z_][A-Za-z0-9_]{2,})\s*=\s*([-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?)f?\s*;"
    )
    define_pat = re.compile(
        r"^\s*#define\s+([A-Za-z_][A-Za-z0-9_]{2,})\s+\(?([-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?)f?\)?\s*$"
    )

    for idx, raw_clean in enumerate(clean_lines):
        lineno = idx + 1
        for pat in (assign_pat, define_pat):
            for m in pat.finditer(raw_clean):
                ident = m.group(1)
                if ident not in doc_specs:
                    continue
                try:
                    body_val = float(m.group(2))
                except ValueError:
                    continue
                doc_val, doc_line, _ = doc_specs[ident]
                tol = max(1e-5, 1e-3 * max(abs(doc_val), abs(body_val)))
                if abs(doc_val - body_val) > tol:
                    drift_findings.append(
                        {
                            "rule_id": "HLSL_DOC_001_COMMENT_CONSTANT_DRIFT",
                            "severity": "WARNING",
                            "source": source_name,
                            "line": lineno,
                            "snippet": raw_clean.strip()[:140],
                            "message": (
                                f"Comment/header at line {doc_line} documents `{ident} = {doc_val}`, "
                                f"but HLSL body assigns `{ident} = {body_val}`."
                            ),
                            "proven_fix": f"Synchronize comment header and code assignment for `{ident}` so lookdev audits never read stale parameter specs.",
                        }
                    )
    return drift_findings


def lint_hlsl_source(
    hlsl_code: str,
    source_name: str = "ScratchPadHLSL",
    voxel_size: float | None = None,
    force_sigma: float | None = None,
    domain_warp_amplitude: float | None = None,
    domain_warp_frequency: float = 1.0,
    *,
    simplex_kernel: str = "simplex_0p5_c3",
    vertical_flux_samples: Sequence[float] | None = None,
    vertical_h_min: float | None = None,
) -> dict[str, Any]:
    """Run static AST/regex + optional NumPy numeric physics checks in < 3 seconds."""
    t0 = time.perf_counter()
    raw_text = hlsl_code or ""
    clean = _strip_hlsl_comments(raw_text)
    lines = clean.splitlines()
    findings: list[dict[str, Any]] = []

    findings.extend(_audit_comment_constant_drift(raw_text, clean, source_name))

    has_soft_clip = bool(
        re.search(r"\b(tanh|atan|SoftClip|soft_clip)\b", clean)
        or re.search(r"/\s*\(\s*1(?:\.0f?)?\s*\+", clean)
    )
    has_startup_age_ramp = bool(
        re.search(r"\b(SystemAge|EmitterAge|NormalizedAge|SimAge|WarmupRamp|StartupRamp|age_ramp|startup_ramp)\b", clean)
        and re.search(r"\b(smoothstep|saturate|clamp|min|lerp)\b", clean)
    ) or bool(re.search(r"smoothstep\s*\([^;]*\bAge\b", clean))

    has_upward_bias = False
    has_return_flow = bool(re.search(r"\b(return_flow|ReturnFlow|recirc|Recirc|zero_mean|flux)\b", clean))
    vortex_lines: list[tuple[int, str]] = []

    vel_or_force_pat = re.compile(
        r"\b(vel|Vel|velocity|Velocity|OutVelocity|ParticlesVelocity|force|Force|accel|Accel|flow|Flow|suction|Suction)\b"
    )
    inline_sign_or_step_pat = re.compile(r"\b(sign|step)\s*\(")

    for idx, raw_line in enumerate(lines):
        line = raw_line.strip()
        if not line:
            continue
        lineno = idx + 1

        if re.search(r"\b(vel|Vel|velocity|Velocity|OutVelocity|ParticlesVelocity)\s*(\*=|-=|=)", line):
            has_dt = bool(re.search(r"\b(DeltaTime|dt|DT|DeltaSeconds|SimDt|StepDt|exp|exp2|pow)\b", line))
            per_tick = bool(
                re.search(r"\*=\s*\(?\s*(?:0\.\d+|1(?:\.0f?)?\s*-)", line)
                or re.search(r"=\s*(?:vel|Vel|velocity|Velocity)\s*\*\s*\(?\s*(?:0\.\d+|1(?:\.0f?)?\s*-)", line)
                or (re.search(r"\blerp\s*\(\s*(?:vel|Vel|velocity|Velocity)\b", line) and not has_dt)
            )
            if per_tick and not has_dt:
                findings.append(
                    {
                        "rule_id": "HLSL_PHYS_001_FPS_DEPENDENT_DAMPING",
                        "severity": "ERROR",
                        "source": source_name,
                        "line": lineno,
                        "snippet": line[:140],
                        "message": "Per-tick velocity damping lacks analytical DeltaTime scaling (60 FPS render diverges from 100-120 FPS gameplay).",
                        "proven_fix": "Use `vel = lerp(vel, target, 1.0 - exp(-k * mask * DeltaTime))` or `pow(max(1.0 - k, 1e-4), DeltaTime * 60.0)`.",
                    }
                )

        # HLSL_PHYS_002b: Inline `sign(...)` or `step(...)` (word-bounded so `smoothstep` never matches) on velocity/force
        if inline_sign_or_step_pat.search(line) and vel_or_force_pat.search(line):
            findings.append(
                {
                    "rule_id": "HLSL_PHYS_002b_INLINE_SIGN_OR_STEP_VELOCITY_JUMP",
                    "severity": "ERROR",
                    "source": source_name,
                    "line": lineno,
                    "snippet": line[:140],
                    "message": "Inline `sign(...)` or `step(...)` directly inside velocity/force expression injects an infinite-derivative velocity jump across 1 voxel.",
                    "proven_fix": "Replace `sign(x)` with C1 `x * rsqrt(x * x + L * L)` or `tanh(x / L)`, and replace `step(e, x)` with `smoothstep(e - w, e + w, x)`.",
                }
            )

        if re.search(r"frac\s*\(\s*sin\s*\(", line) or re.search(r"sin\s*\([^;]*\)\s*\*\s*[1-9]\d{3,}", line):
            findings.append(
                {
                    "rule_id": "HLSL_PHYS_003_FP32_SIN_HASH_INSTABILITY",
                    "severity": "ERROR",
                    "source": source_name,
                    "line": lineno,
                    "snippet": line[:140],
                    "message": "High-multiplier `sin(...) * 43758.5` hash breaks down under FP32 precision.",
                    "proven_fix": "Replace with integer PCG / uint bit-mix hash.",
                }
            )

        if re.search(r"if\s*\([^\)]*(?:[xXyYzZ]|pos|Pos)[^\)]*\*[^\)]*(?:vel|Vel|v[xyzXYZ])[^\)]*>\s*0", line) or re.search(
            r"if\s*\([^\)]*(?:>|>=|<|<=)[^\)]*&&[^\)]*(?:vel|Vel|v[xyzXYZ])[^\)]*(?:>|<)\s*0", line
        ):
            findings.append(
                {
                    "rule_id": "HLSL_PHYS_004_ONE_SIDED_WALL_BOUNDARY",
                    "severity": "ERROR",
                    "source": source_name,
                    "line": lineno,
                    "snippet": line[:140],
                    "message": "One-sided wall guard blocks outward motion while leaving inward suction unclamped near hard walls.",
                    "proven_fix": "Attenuate normal velocity smoothly with `smoothstep(0.0, cushion, wall_dist)` and add symmetric wall cushion repulsion.",
                }
            )

        if re.match(r"^if\s*\(", line):
            window = " ".join(s.strip() for s in lines[idx : min(len(lines), idx + 4)])
            if re.search(r"\b(vel|Vel|velocity|Velocity|force|Force)\b[^;]*(?:=|\+=|-=|\*=)", window) and not re.search(
                r"\b(smoothstep|lerp|exp|tanh)\b", window
            ):
                findings.append(
                    {
                        "rule_id": "HLSL_PHYS_002_DISCONTINUOUS_VELOCITY_STEP",
                        "severity": "WARNING",
                        "source": source_name,
                        "line": lineno,
                        "snippet": line[:140],
                        "message": "Hard `if (...)` velocity/force step breaks C0/C1 continuity.",
                        "proven_fix": "Blend continuously via `smoothstep(edge0, edge1, s)`.",
                    }
                )

        if re.search(r"\b(curl|Curl|swirl|Swirl|vortex|Vortex)\w*\b", line):
            vortex_lines.append((lineno, line))
            if not has_soft_clip:
                findings.append(
                    {
                        "rule_id": "HLSL_PHYS_005_UNCLIPPED_VORTEX_CENTRIFUGAL",
                        "severity": "WARNING",
                        "source": source_name,
                        "line": lineno,
                        "snippet": line[:140],
                        "message": "Curl/vortex velocity lacks soft speed clipping (~6x p99 centrifugal V^2/R cavitation risk).",
                        "proven_fix": "Apply `soft_clip_velocity` (`v_max * tanh(spd / v_max) / spd`).",
                    }
                )

        if re.search(r"\b(vel|Vel|velocity|Velocity|force|Force)\.z\s*\+=\s*[^-;]+;", line):
            has_upward_bias = True
            if "-" in line:
                has_return_flow = True

    if vortex_lines and not has_startup_age_ramp:
        v_lineno, v_line = vortex_lines[0]
        findings.append(
            {
                "rule_id": "HLSL_PHYS_005b_MISSING_VORTEX_STARTUP_RAMP",
                "severity": "WARNING",
                "source": source_name,
                "line": v_lineno,
                "snippet": v_line[:140],
                "message": "Curl/swirl/vortex field runs at full amplitude at `SystemAge == 0` without a startup ramp, risking immediate vortex core cavitation at warmup start.",
                "proven_fix": "Gate rotational force/velocity by `float startup_ramp = smoothstep(0.0, t_ramp, SystemAge);` (e.g. `t_ramp = 0.5..1.5s`).",
            }
        )

    if has_upward_bias and not has_return_flow:
        findings.append(
            {
                "rule_id": "HLSL_PHYS_006_UNBALANCED_VERTICAL_FLUX",
                "severity": "WARNING",
                "source": source_name,
                "line": 1,
                "snippet": "vel.z += ...",
                "message": "One-way vertical updraft detected without bottom return-flow / zero-net-flux balance.",
                "proven_fix": "Subtract depth-integrated mean flux or add a compact lower-layer recirculation profile (`z_0 <= 0.45 * H_min`).",
            }
        )

    numeric: dict[str, Any] = {"simplex_kernel": simplex_kernel}
    if voxel_size is not None and force_sigma is not None:
        sv = audit_subvoxel_sigma(force_sigma, voxel_size)
        numeric["subvoxel_audit"] = sv
        if not sv["pass"]:
            findings.append(
                {
                    "rule_id": "HLSL_PHYS_007_SUB_VOXEL_FORCE_SPIKE",
                    "severity": "ERROR",
                    "source": "NumericPhysicsSpec",
                    "line": 0,
                    "snippet": f"force_sigma={force_sigma} < 0.5 * voxel_size={0.5 * voxel_size}",
                    "message": "Sub-voxel force width causes intra-voxel velocity variance spikes.",
                    "proven_fix": f"Increase force_sigma to >= {0.5 * voxel_size:.4f}.",
                }
            )

    if domain_warp_amplitude is not None:
        amp = float(domain_warp_amplitude)
        freq = float(domain_warp_frequency)

        def _warp_map(pts: np.ndarray) -> np.ndarray:
            w0, _ = snoise3_grad(pts * freq, kernel=simplex_kernel)
            w1, _ = snoise3_grad(pts * freq + np.array([31.416, -17.32, 9.81]), kernel=simplex_kernel)
            w2, _ = snoise3_grad(pts * freq + np.array([-19.13, 42.77, -23.5]), kernel=simplex_kernel)
            return pts + amp * np.stack([w0, w1, w2], axis=-1)

        jac_res = audit_jacobian_folding(_warp_map, grid_n=24)
        numeric["jacobian_audit"] = jac_res
        if not jac_res["pass"]:
            findings.append(
                {
                    "rule_id": "HLSL_PHYS_009_DOMAIN_WARP_JACOBIAN_FOLDING",
                    "severity": "ERROR",
                    "source": "NumericJacobian3D",
                    "line": 0,
                    "snippet": f"amp={amp}, freq={freq} ({simplex_kernel}) -> folding={jac_res['folding_fraction_det_le_zero']*100:.2f}%",
                    "message": "Domain warp folds non-injectively (`det(J) <= 0` >= 1%), tearing SDF surfaces.",
                    "proven_fix": f"Keep geometric `amp * freq <= 0.16` (amp <= {0.16 / max(freq, 1e-4):.4f}).",
                }
            )

    if vertical_flux_samples is not None and len(vertical_flux_samples) >= 2:
        vf_res = audit_vertical_flux_conservation(
            vertical_flux_samples,
            z_min=0.0,
            z_max=1.0,
            h_min=vertical_h_min,
            max_zero_crossing_ratio=0.45,
            enforce_pbd_depth_shear=True,
        )
        numeric["vertical_flux_audit"] = vf_res
        if not vf_res["flux_balance_pass"]:
            findings.append(
                {
                    "rule_id": "HLSL_PHYS_010_VERTICAL_FLUX_IMBALANCE",
                    "severity": "ERROR",
                    "source": "VerticalFluxIntegral",
                    "line": 0,
                    "snippet": f"normalized_flux_imbalance={vf_res['normalized_flux_imbalance']:.3f} > 0.08",
                    "message": "Vertical feed velocity profile does not conserve depth-integrated mass flux.",
                    "proven_fix": "Use a zero-mean return-flow profile such as `w(u) = 1.0 - 4.0 * pow(1.0 - u, 3)`.",
                }
            )
        if not vf_res["pbd_depth_shear_pass"]:
            findings.append(
                {
                    "rule_id": "HLSL_PHYS_006b_PBD_DEPTH_SHEAR_CANCELLATION",
                    "severity": "ERROR",
                    "source": "VerticalFluxIntegral",
                    "line": 0,
                    "snippet": (
                        f"z0={vf_res['zero_crossing_above_floor']} > 0.45 * H_min={vf_res['max_allowed_z0_above_floor']:.4f}"
                    ),
                    "message": "Return-flow reversal height `z_0` exceeds `0.45 * H_min`, intruding into shallow troughs where PBD inter-particle shear locks opposing layers and cancels >75% of surface suction speed.",
                    "proven_fix": "Confine bottom return flow to `z_0 <= 0.45 * H_min` (e.g. `w(u) = 1.0 - 4.0 * pow(1.0 - u, 3)` where `z_0 = 0.37 * H`).",
                }
            )

    errors = sum(1 for f in findings if f["severity"] == "ERROR")
    warnings = sum(1 for f in findings if f["severity"] != "ERROR")
    return {
        "schema": "vfxforge.hlsl_physics_lint/v1.1",
        "physics_lint_pass": errors == 0,
        "elapsed_seconds": time.perf_counter() - t0,
        "error_count": errors,
        "warning_count": warnings,
        "findings": findings,
        "numeric_physics_audit": numeric,
    }


def main() -> int:
    ap = argparse.ArgumentParser(description="Fast (<3s) Niagara Scratch Pad HLSL Mathematical & Physics Linter.")
    ap.add_argument("--hlsl-file", help="Path to .hlsl file to audit")
    ap.add_argument("--voxel-size", type=float, default=None)
    ap.add_argument("--force-sigma", type=float, default=None)
    ap.add_argument("--warp-amp", type=float, default=None)
    ap.add_argument("--warp-freq", type=float, default=1.0)
    ap.add_argument("--simplex-kernel", choices=list(SUPPORTED_SIMPLEX_KERNELS), default="simplex_0p5_c3")
    ap.add_argument("--vertical-h-min", type=float, default=None, help="Normalized trough minimum thickness H_min/H in (0, 1]")
    ap.add_argument("--out-json", help="Optional path to write JSON report")
    ap.add_argument("--require-pass", action="store_true")
    args = ap.parse_args()

    code = Path(args.hlsl_file).read_text(encoding="utf-8") if args.hlsl_file else ""
    report = lint_hlsl_source(
        code,
        source_name=(Path(args.hlsl_file).name if args.hlsl_file else "CLI"),
        voxel_size=args.voxel_size,
        force_sigma=args.force_sigma,
        domain_warp_amplitude=args.warp_amp,
        domain_warp_frequency=args.warp_freq,
        simplex_kernel=args.simplex_kernel,
        vertical_h_min=args.vertical_h_min,
    )
    if args.out_json:
        out_p = Path(args.out_json).resolve()
        out_p.parent.mkdir(parents=True, exist_ok=True)
        out_p.write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8")
    print(json.dumps(report, indent=2, ensure_ascii=False))
    if args.require_pass and not report["physics_lint_pass"]:
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
