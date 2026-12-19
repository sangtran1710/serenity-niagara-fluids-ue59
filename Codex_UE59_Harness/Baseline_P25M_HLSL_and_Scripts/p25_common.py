from __future__ import annotations
import json
import os
import sys
import time
from pathlib import Path

OUT = Path(__file__).resolve().parent
SB = OUT.parent
ROOT = next((q for q in [SB, *SB.parents] if (q / "SerenityFlowUE59").exists()), SB.parents[2])
PROJECT = ROOT / "SerenityFlowUE59"
A_DIR = SB / "Phase15_CohesiveLaminarMaster"
B_DIR = SB / "Phase17_C5_PorousFoliatedSilk_UE58_576k"
P21_DIR = SB / "Phase21_SerenityCallaMaster_2xPBD"
P22_DIR = SB / "Phase22_DanceOfSerenity_RoadmapA"
P23_DIR = SB / "Phase23_V019cCurl_On_P21rGround"
P24_DIR = SB / "Phase24_ChatGPT_FineArtPolish"
sys.path[:0] = [str(A_DIR), str(B_DIR), str(P21_DIR), str(P22_DIR), str(P23_DIR), str(P24_DIR)]

from p15_common import ForgeMcpClient, ensure_locked_hashes_intact
from p21_common import (
    UE_EXE,
    UPROJECT,
    IMMUTABLE_RESEARCH_15,
    IMMUTABLE_ORIGIN_CONFIGS,
    FLIP_EMITTER,
    PALETTE_CHK,
    PALETTE_DEMO,
    sha256_file,
    get_editor_pid,
    close_editor_cleanly,
    launch_persistent_editor,
)
from p24_common import (
    IMMUTABLE_P24_EXTRA,
    P24_TARGET,
    P24_MAP,
    P24_PAL_PKG,
    P23F_SO_MP4_RO,
    P23F_3Q_MP4_RO,
    P23F_TIP_MP4_RO,
    folder_size_mb,
)

# Strictly Isolated Phase 25 Sandbox Assets (ONLY writable assets!)
RESEARCH = "/Game/VFX/SonatFlow/Research/"
P25_TARGET = RESEARCH + "NS_Research_P25_IntegratedSerenityMaster"
P25_MAP = RESEARCH + "L_SonatFlow_ResearchStudio_P25"
P25_PAL_PKG = P24_PAL_PKG  # Reuse verified V15b Palette (READ-ONLY)

GROUND_EMITTER = FLIP_EMITTER
VEIL_EMITTER = "Serenity_CurlVeils"

# Read-Only Reference & Forensic Board Sources
REF_VIDEO_RO = ROOT / "References/IMG_4662.mov"
FORENSIC_3WAY_RO = P24_DIR / "OpusHigh_Sonat848PM_Forensic3Way.jpg"
FLOW_PY = P23_DIR / "OpusHigh_ColdAudit_Evidence/flow.py"
P19_H_DIR = SB / "Phase19_SonatFinalMaster_FLIP/H"


def dump(name: str, obj) -> Path:
    OUT.mkdir(parents=True, exist_ok=True)
    p = OUT / name
    p.write_text(json.dumps(obj, ensure_ascii=False, indent=2, default=str), encoding="utf-8")
    return p


def guard_p25() -> dict:
    """Verify all 34 locked Milestone1 + Research P15..P20 + Origin Configs + P21..P23f Production + Zip hashes."""
    g = ensure_locked_hashes_intact()
    assert g["all_unchanged"] and len(g["files"]) == 9, f"Milestone 1 lock mismatch: {g}"
    res_dir = PROJECT / "Content/VFX/SonatFlow/Research"
    res_check = {}
    for name, expected in IMMUTABLE_RESEARCH_15.items():
        fp = res_dir / f"{name}.uasset"
        assert fp.exists(), f"Missing immutable research asset: {fp}"
        actual = sha256_file(fp)
        assert actual == expected, f"Immutable research hash mismatch for {name}: {actual} != {expected}"
        res_check[name] = {"sha256": actual, "unchanged": True}
    cfg_check = {}
    for rel, expected in IMMUTABLE_ORIGIN_CONFIGS.items():
        fp = ROOT / rel
        assert fp.exists(), f"Missing original file: {fp}"
        actual = sha256_file(fp)
        assert actual == expected, f"Original file modified ({rel}): {actual} != {expected}"
        cfg_check[rel] = {"sha256": actual, "unchanged": True}
    extra_check = {}
    for rel, expected in IMMUTABLE_P24_EXTRA.items():
        fp = ROOT / rel
        assert fp.exists(), f"Missing locked immutable asset: {fp}"
        actual = sha256_file(fp)
        assert actual == expected, f"Locked immutable asset modified ({rel}): {actual} != {expected}"
        extra_check[rel] = {"sha256": actual, "unchanged": True}
    return {
        "milestone1_9_of_9": g,
        "research_immutable_15_of_15": res_check,
        "origin_configs_2_of_2": cfg_check,
        "research_and_prod_p23f_8_of_8": extra_check,
        "all_unchanged": True,
        "locked_count": 9 + len(res_check) + len(cfg_check) + len(extra_check),
        "checked_at": time.time(),
    }


class SafeP25Client(ForgeMcpClient):
    def call(self, toolset: str, tool: str, arguments: dict):
        guard_p25()
        if toolset == "Niagara" and tool.startswith(("set_", "add_", "remove_", "replace_", "create_", "compile_", "save_", "dismiss_")):
            ap = arguments.get("asset_path", "")
            assert ap.split(".")[0] == P25_TARGET, f"Refusing Niagara write to {ap} (only {P25_TARGET} allowed)"
        try:
            return super().call(toolset, tool, arguments)
        finally:
            guard_p25()


def client() -> tuple[SafeP25Client, int]:
    guard_p25()
    pid = get_editor_pid()
    assert pid is not None, "UnrealEditor MCP (19090) not running"
    m = SafeP25Client("http://127.0.0.1:19090/mcp")
    guard_p25()
    return m, pid


def aid(m: SafeP25Client, pid: int) -> str:
    OUT.mkdir(parents=True, exist_ok=True)
    cache = OUT / f"analysis_p25_pid{pid}.txt"
    if cache.exists():
        return cache.read_text(encoding="utf-8").strip()
    src = m.call("Knowledge", "search_playbook", {
        "query": "Grid3D FLIP Niagara scratch pad GPU particle curl noise finite lifetime warmup",
        "max_results": 4,
    })["results"]
    req_refs = [r["source_id"] for r in src[:2]]
    ctx = m.call("Knowledge", "read_playbook_context", {"source_ids": req_refs, "max_characters": 18000})
    read_refs = [s["source_id"] for s in ctx.get("sources", []) if s.get("source_id")] or [req_refs[0]]
    plan = json.loads((P19_H_DIR / "plan_H.json").read_text(encoding="utf-8"))
    plan.update(knowledge_refs=read_refs, target_asset_path=P25_TARGET)
    r = m.call("Knowledge", "create_visual_analysis", plan)
    i = r.get("analysis_id") or r["id"]
    m.call("Knowledge", "approve_visual_analysis", {"analysis_id": i, "selected_hypothesis_id": "p19h_claude_verified"})
    cache.write_text(i, encoding="utf-8")
    return i


def ue(m: SafeP25Client, pid: int, code: str) -> dict:
    return m.call("Python", "execute_python", {"analysis_id": aid(m, pid), "script": code})

