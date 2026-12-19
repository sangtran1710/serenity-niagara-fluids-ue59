#!/usr/bin/env python3
"""Bookmark 5 (v1.1) — Hard Stage-1 Gate Fuse (`assert_stage1_gate_passed`).

Prevents launching expensive Stage-2 jobs (Standalone 60s `-game` CSV profiling or full 900-frame MP4 renders)
unless:
  1. 100% of required Stage-1 flags AND 100% of recursive boolean leaves inside every nested `pass_flags` dict
     anywhere in the JSON are strictly boolean `True` (`val is True`).
  2. When HLSL source file(s) are provided (or referenced in the Stage-1 JSON), `hlsl_sha256` matches the live
     file bytes on disk (or `source_mtime <= gate_timestamp` when `gate_timestamp` provenance is used),
     blocking stale Stage-1 JSON reuse after editing HLSL.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Sequence

REQUIRED_STAGE1_FLAGS = (
    "hlsl_physics_lint_pass",
    "simcache_probe_pass",
    "fast_lookdev_or_sweep_pass",
    "runtime_contracts_pass",
)


class Stage1GateFuseError(AssertionError):
    """Raised when Stage 2 is invoked while any Stage 1 flag is non-True or HLSL provenance is stale."""


def compute_hlsl_sha256(path: str | Path) -> str:
    p = Path(path).resolve()
    if not p.is_file():
        raise Stage1GateFuseError(f"HLSL source file not found for Stage-1 provenance check: {p}")
    return hashlib.sha256(p.read_bytes()).hexdigest().lower()


def _collect_pass_flags_dicts(node: Any, prefix: str, out_dicts: list[tuple[str, dict[str, Any]]]) -> None:
    if isinstance(node, dict):
        for k, v in node.items():
            child_path = f"{prefix}.{k}" if prefix else str(k)
            if k == "pass_flags":
                if not isinstance(v, dict):
                    raise Stage1GateFuseError(f"'{child_path}' must be a JSON object of boolean flags, got {type(v).__name__}.")
                out_dicts.append((child_path, v))
            else:
                _collect_pass_flags_dicts(v, child_path, out_dicts)
    elif isinstance(node, list):
        for idx, item in enumerate(node):
            _collect_pass_flags_dicts(item, f"{prefix}[{idx}]", out_dicts)


def _collect_recursive_leaves(d: dict[str, Any], prefix: str, out_leaves: list[tuple[str, Any]]) -> None:
    if not d:
        out_leaves.append((prefix, "<EMPTY_DICT>"))
        return
    for k, v in d.items():
        p = f"{prefix}.{k}"
        if isinstance(v, dict):
            _collect_recursive_leaves(v, p, out_leaves)
        elif isinstance(v, list):
            if not v:
                out_leaves.append((p, "<EMPTY_LIST>"))
            for idx, elem in enumerate(v):
                ep = f"{p}[{idx}]"
                if isinstance(elem, dict):
                    _collect_recursive_leaves(elem, ep, out_leaves)
                else:
                    out_leaves.append((ep, elem))
        else:
            out_leaves.append((p, v))


def _parse_gate_timestamp_epoch(raw_ts: Any) -> float:
    if isinstance(raw_ts, (int, float)) and not isinstance(raw_ts, bool):
        return float(raw_ts)
    if isinstance(raw_ts, str) and raw_ts.strip():
        txt = raw_ts.strip()
        try:
            return float(txt)
        except ValueError:
            pass
        iso = txt[:-1] + "+00:00" if txt.endswith("Z") else txt
        try:
            dt = datetime.fromisoformat(iso)
            if dt.tzinfo is None:
                dt = dt.replace(tzinfo=timezone.utc)
            return dt.timestamp()
        except ValueError as exc:
            raise Stage1GateFuseError(f"Unparseable Stage-1 gate_timestamp {raw_ts!r}: {exc}") from exc
    raise Stage1GateFuseError(f"Invalid Stage-1 gate_timestamp value: {raw_ts!r}")


def _extract_embedded_hlsl_paths(payload: dict[str, Any], base_dir: Path | None) -> list[Path]:
    found: list[Path] = []
    prov = payload.get("provenance") if isinstance(payload.get("provenance"), dict) else {}
    for container in (payload, prov):
        for single_key in ("hlsl_path", "hlsl_file", "source_hlsl"):
            val = container.get(single_key)
            if isinstance(val, str) and val.strip():
                cand = Path(val.strip())
                if not cand.is_absolute() and base_dir is not None:
                    cand = (base_dir / cand).resolve()
                found.append(cand.resolve())
        multi = container.get("hlsl_files")
        if isinstance(multi, list):
            for item in multi:
                if isinstance(item, str) and item.strip():
                    cand = Path(item.strip())
                    if not cand.is_absolute() and base_dir is not None:
                        cand = (base_dir / cand).resolve()
                    found.append(cand.resolve())
    # Deduplicate preserving order
    unique: list[Path] = []
    seen: set[str] = set()
    for p in found:
        key = str(p).lower()
        if key not in seen:
            seen.add(key)
            unique.append(p)
    return unique


def _verify_hlsl_provenance(
    payload: dict[str, Any],
    explicit_hlsl_paths: Sequence[str | Path],
    base_dir: Path | None,
) -> None:
    prov = payload.get("provenance") if isinstance(payload.get("provenance"), dict) else {}
    raw_sha = payload.get("hlsl_sha256", prov.get("hlsl_sha256"))
    raw_ts = None
    for ts_key in ("gate_timestamp", "gate_timestamp_epoch", "created_at_epoch", "timestamp"):
        if ts_key in payload and payload[ts_key] is not None:
            raw_ts = payload[ts_key]
            break
        if ts_key in prov and prov[ts_key] is not None:
            raw_ts = prov[ts_key]
            break

    resolved_paths: list[Path] = [Path(p).resolve() for p in explicit_hlsl_paths]
    for emb in _extract_embedded_hlsl_paths(payload, base_dir):
        if all(str(emb).lower() != str(x).lower() for x in resolved_paths):
            resolved_paths.append(emb)

    if raw_sha is not None and not resolved_paths:
        if isinstance(raw_sha, dict):
            for k in raw_sha.keys():
                cand = Path(k)
                if not cand.is_absolute() and base_dir is not None:
                    cand = (base_dir / cand).resolve()
                if cand.exists():
                    resolved_paths.append(cand.resolve())
        if not resolved_paths:
            raise Stage1GateFuseError(
                "STAGE-1 PROVENANCE FUSE TRIPPED — gate JSON declares 'hlsl_sha256' but no HLSL file path was supplied (--hlsl-file or 'hlsl_path') to verify against disk."
            )

    if not resolved_paths:
        return

    if raw_sha is None and raw_ts is None:
        raise Stage1GateFuseError(
            "STAGE-1 PROVENANCE FUSE TRIPPED — HLSL source verification requires 'hlsl_sha256' (preferred) or 'gate_timestamp' in the Stage-1 JSON so stale reports cannot be reused."
        )

    gate_epoch = _parse_gate_timestamp_epoch(raw_ts) if raw_ts is not None else None

    for hp in resolved_paths:
        actual_sha = compute_hlsl_sha256(hp)
        if raw_sha is not None:
            expected_sha: str | None = None
            if isinstance(raw_sha, str):
                if len(resolved_paths) > 1:
                    raise Stage1GateFuseError(
                        "STAGE-1 PROVENANCE FUSE TRIPPED — Multiple HLSL files supplied, so 'hlsl_sha256' must be a dict mapping filename/path -> sha256."
                    )
                expected_sha = raw_sha.strip().lower()
            elif isinstance(raw_sha, dict):
                lower_map = {str(k).replace("\\", "/").lower(): str(v).strip().lower() for k, v in raw_sha.items()}
                name_map = {Path(str(k)).name.lower(): str(v).strip().lower() for k, v in raw_sha.items()}
                norm_hp = str(hp).replace("\\", "/").lower()
                expected_sha = lower_map.get(norm_hp) or name_map.get(hp.name.lower())
                if not expected_sha:
                    raise Stage1GateFuseError(
                        f"STAGE-1 PROVENANCE FUSE TRIPPED — HLSL file '{hp.name}' missing from 'hlsl_sha256' map."
                    )
            else:
                raise Stage1GateFuseError("'hlsl_sha256' must be a hex string or object mapping file -> hex string.")

            if actual_sha != expected_sha:
                raise Stage1GateFuseError(
                    f"STAGE-1 STALE HLSL SHA-256 MISMATCH for '{hp.name}': gate JSON recorded {expected_sha}, live disk HLSL is {actual_sha}. Re-run Stage 1 on the updated HLSL!"
                )
        elif gate_epoch is not None:
            src_mtime = hp.stat().st_mtime
            # Allow 1ms float rounding slack only; any edit newer than gate_timestamp trips the fuse!
            if src_mtime > gate_epoch + 1e-3:
                raise Stage1GateFuseError(
                    f"STAGE-1 STALE GATE TIMESTAMP for '{hp.name}': source_mtime ({src_mtime:.3f}) > gate_timestamp ({gate_epoch:.3f}). Re-run Stage 1!"
                )


def assert_stage1_gate_passed(
    gate_payload_or_path: dict[str, Any] | str | Path,
    required_flags: tuple[str, ...] = REQUIRED_STAGE1_FLAGS,
    hlsl_source_paths: str | Path | Sequence[str | Path] | None = None,
) -> dict[str, Any]:
    base_dir: Path | None = None
    if isinstance(gate_payload_or_path, (str, Path)):
        p = Path(gate_payload_or_path).resolve()
        if not p.is_file():
            raise Stage1GateFuseError(f"Stage-1 gate JSON file does not exist: {p}")
        base_dir = p.parent
        payload = json.loads(p.read_text(encoding="utf-8"))
    elif isinstance(gate_payload_or_path, dict):
        payload = gate_payload_or_path
    else:
        raise Stage1GateFuseError("Stage-1 gate input must be a JSON file path or dict.")

    if not isinstance(payload, dict):
        raise Stage1GateFuseError("Stage-1 gate root JSON must be an object.")

    # 1. Recursively scan ALL nested `pass_flags` dicts anywhere in the JSON
    pass_flags_dicts: list[tuple[str, dict[str, Any]]] = []
    _collect_pass_flags_dicts(payload, "", pass_flags_dicts)

    failed_or_missing: list[str] = []
    for dict_path, pf_dict in pass_flags_dicts:
        leaves: list[tuple[str, Any]] = []
        _collect_recursive_leaves(pf_dict, dict_path, leaves)
        for leaf_path, val in leaves:
            if val is not True:
                failed_or_missing.append(f"{leaf_path}={val!r}")

    # 2. Enforce top-level / `stage1_flags` required flags (unless payload is a pure nested-pass_flags schema with >=1 valid pass_flags dict and no stage1_flags key)
    has_stage1_container = "stage1_flags" in payload
    has_any_top_flag = any(k in payload for k in required_flags)
    if has_stage1_container or has_any_top_flag or not pass_flags_dicts:
        flags_container = payload.get("stage1_flags", payload)
        if not isinstance(flags_container, dict):
            raise Stage1GateFuseError("stage1_flags must be a JSON object.")
        for key in required_flags:
            val = flags_container.get(key, None)
            if val is not True:
                failed_or_missing.append(f"{key}={val!r}")

    if failed_or_missing:
        raise Stage1GateFuseError(
            "STAGE-1 HARD FUSE TRIPPED — Stage 2 (Standalone 60s CSV / Full MP4 Render) is FORBIDDEN while any Stage-1 flag is not strictly True: "
            + ", ".join(failed_or_missing)
        )

    # 3. Verify HLSL SHA-256 / source_mtime <= gate_timestamp provenance
    norm_hlsl_list: list[str | Path] = []
    if isinstance(hlsl_source_paths, (str, Path)):
        norm_hlsl_list = [hlsl_source_paths]
    elif hlsl_source_paths is not None:
        norm_hlsl_list = list(hlsl_source_paths)

    _verify_hlsl_provenance(payload, norm_hlsl_list, base_dir)
    return payload


def main() -> int:
    ap = argparse.ArgumentParser(description="Stage-1 Hard Gate Fuse & HLSL Provenance Verifier.")
    ap.add_argument("--verify", required=True, help="Path to Stage-1 gate JSON file")
    ap.add_argument("--hlsl-file", action="append", default=[], help="HLSL source file(s) to match against hlsl_sha256 / gate_timestamp")
    args = ap.parse_args()
    try:
        assert_stage1_gate_passed(args.verify, hlsl_source_paths=args.hlsl_file or None)
    except Stage1GateFuseError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 3
    print(json.dumps({"stage1_fuse_pass": True, "gate_json": str(Path(args.verify).resolve())}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
