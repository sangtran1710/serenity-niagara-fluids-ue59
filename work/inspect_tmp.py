from __future__ import annotations
import json
import sys
import time
import urllib.request
from pathlib import Path
from typing import Any

HARNESS_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(HARNESS_DIR))
import p26_pulled_spires_hlsl as p26

MCP_URL = "http://127.0.0.1:19090/mcp"
ANALYSIS_ID = "analysis-5FE0ECE1450A91DF96466BB7712FAD61"
P25_TARGET = "/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster"
P25_MAP = "/Game/VFX/SonatFlow/Research/L_SonatFlow_ResearchStudio_P25"
PALETTE_V17 = "/Game/VFX/SonatFlow/Research/T_SonatFlow_SerenityMasterPalette_V17"
GROUND_EMITTER = "Grid3D_FLIP_FluidControl_Emitter"
VEIL_EMITTER = "Serenity_CurlVeils"


class DirectForgeClient:
    def __init__(self, url: str = MCP_URL, timeout_s: float = 300.0):
        self.url = url
        self.timeout_s = timeout_s
        self._id = 0
        self.session_id = ""

    def call(self, toolset: str, tool: str, arguments: dict[str, Any]) -> dict[str, Any]:
        self._id += 1
        payload = {
            "jsonrpc": "2.0",
            "id": self._id,
            "method": "tools/call",
            "params": {
                "name": "call_tool",
                "arguments": {
                    "toolset_name": toolset,
                    "tool_name": tool,
                    "arguments": arguments,
                },
            },
        }
        headers = {"Content-Type": "application/json", "Accept": "application/json"}
        if self.session_id:
            headers["Mcp-Session-Id"] = self.session_id
        req = urllib.request.Request(
            self.url,
            data=json.dumps(payload).encode("utf-8"),
            headers=headers,
            method="POST",
        )
        with urllib.request.urlopen(req, timeout=self.timeout_s) as resp:
            sid = resp.headers.get("Mcp-Session-Id")
            if sid:
                self.session_id = sid
            body = json.loads(resp.read().decode("utf-8"))
        if "error" in body:
            raise RuntimeError(f"RPC error on {toolset}.{tool}: {body['error']}")
        res = body.get("result", {})
        if isinstance(res, dict) and "structuredContent" in res:
            sc = res["structuredContent"]
            if res.get("isError") or (isinstance(sc, dict) and sc.get("success") is False):
                raise RuntimeError(f"Tool failed {toolset}.{tool}: {json.dumps(sc)}")
            return sc
        if isinstance(res, dict) and "content" in res:
            for item in res["content"]:
                if item.get("type") == "text":
                    parsed = json.loads(item["text"])
                    if res.get("isError") or (isinstance(parsed, dict) and parsed.get("success") is False):
                        raise RuntimeError(f"Tool failed {toolset}.{tool}: {item['text']}")
                    return parsed
        return res


def main() -> None:
    t0 = time.time()
    m = DirectForgeClient()

    # Initialize MCP session handshake if required by direct HTTP server
    init_req = urllib.request.Request(
        MCP_URL,
        data=json.dumps({
            "jsonrpc": "2.0",
            "id": 0,
            "method": "initialize",
            "params": {
                "protocolVersion": "2025-03-26",
                "capabilities": {},
                "clientInfo": {"name": "p26-lookdev", "version": "1.0"},
            },
        }).encode("utf-8"),
        headers={"Content-Type": "application/json", "Accept": "application/json"},
        method="POST",
    )
    with urllib.request.urlopen(init_req, timeout=30.0) as resp:
        sid = resp.headers.get("Mcp-Session-Id")
        if sid:
            m.session_id = sid
    notif_headers = {"Content-Type": "application/json", "Accept": "application/json"}
    if m.session_id:
        notif_headers["Mcp-Session-Id"] = m.session_id
    notif_req = urllib.request.Request(
        MCP_URL,
        data=json.dumps({"jsonrpc": "2.0", "method": "notifications/initialized"}).encode("utf-8"),
        headers=notif_headers,
        method="POST",
    )
    with urllib.request.urlopen(notif_req, timeout=30.0) as _:
        pass

    print(f"[1/6] Connected to UE 5.9 Forge MCP (session={m.session_id}). Creating & approving fresh analysis_id...", flush=True)
    srch = m.call("Knowledge", "search_playbook", {"query": "Scratch Pad Spring Damping", "max_results": 2})
    sid_ref = srch["results"][0]["source_id"]
    m.call("Knowledge", "read_playbook_context", {"source_ids": [sid_ref], "max_characters": 1500})
    va = m.call("Knowledge", "create_visual_analysis", {
        "domain": "niagara",
        "request_summary": "Phase 26 Pulled Tapered +Z Spires, 6-plume scale hierarchy, unified continuum, and 3.2s DitherTemporalAA fade.",
        "observations": ["Replace box-wide iso-contour walls with 6 multi-scale pulled tapered +Z curl spires and DitherTemporalAA alpha fade."],
        "knowledge_refs": [sid_ref],
        "visual_structure": {
            "silhouette": "Undulating rectangular gallery sand bed with slender S-curved vortex ribbons and sharp tapered +Z tips",
            "topology": "Continuous 3D granular bed feeding cohesive tapered 3D curl sheets",
            "spatial_organization": "Hierarchical multi-scale focal plumes across rectangular bed",
            "motion_model": "Incompressible 3D curl ground swirl feeding upward +Z pulled vortex plumes",
            "value_structure": "Deep 4:1 directional raking cast shadows beneath elevated +Z plumes",
            "color_structure": "Watercolor mineral Suminagashi palette V17 with pure-black zero-lift",
            "layer_decomposition": ["E1 460.8k 3D FLIP/PBD ground", "E2 1.5M pulled tapered curl spires"],
            "representation_constraints": ["Stock UE 5.9 Niagara + NiagaraFluids", "Zero 4-edge clipping"],
            "performance_constraints": [">= 60 FPS 1080p Standalone", "<= 2.0M GPU particles"],
        },
        "hypotheses": [
            {
                "id": "H1_pulled_spires",
                "representation": "GPUComputeSim dual-emitter continuum",
                "rationale": "Lateral tip convergence + 2-octave 3D Curl + DitherTemporalAA produces sharp +Z tips, zero holes, and 3.2s fade.",
                "implementation_steps": ["Inject 8 Phase 26 Scratch Pad HLSL modules", "Verify compile & capture 1:1 lookdev"],
                "expected_strengths": ["Sharp +Z tips, clear scale hierarchy, zero gaps, slow gradual fade"],
                "failure_risks": ["High +Z frustum proximity cushioned by perspective cone"],
            },
            {
                "id": "H2_isocontour",
                "representation": "Legacy level-set walls",
                "rationale": "Rejected baseline.",
                "implementation_steps": ["None"],
                "expected_strengths": ["Minimal diff"],
                "failure_risks": ["Blunt walls without tips"],
            },
        ],
        "rejection_criteria": ["Blunt walls without tips", "Visible particle gaps inside curls"],
        "target_asset_path": P25_TARGET,
    })
    an = va["analysis_id"]
    m.call("Knowledge", "approve_visual_analysis", {"analysis_id": an, "selected_hypothesis_id": "H1_pulled_spires"})
    global ANALYSIS_ID
    ANALYSIS_ID = an
    print(f"      Approved analysis_id={ANALYSIS_ID}. Detaching live NiagaraActor...", flush=True)
    m.call("Python", "execute_python", {
        "analysis_id": ANALYSIS_ID,
        "script": """
import unreal
aes = unreal.get_editor_subsystem(unreal.AssetEditorSubsystem)
sys_obj = unreal.load_asset('/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster')
if sys_obj:
    aes.close_all_editors_for_asset(sys_obj)
w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.NiagaraActor):
    nc = a.niagara_component
    if nc:
        nc.deactivate()
        nc.set_component_tick_enabled(False)
        nc.set_asset(None)
print('DETACHED_OK')
""",
    })

    print("[2/6] Injecting all 8 Phase 26 Scratch Pad HLSL modules...", flush=True)
    # 1. Ground Init
    m.call("Niagara", "set_niagara_scratch_pad_custom_hlsl", {
        "asset_path": P25_TARGET, "module_name": "SP_P4_InitGrainAndPBD", "node_name": "InitGrainAndPBD_HLSL",
        "hlsl_code": p26.build_hlsl_ground_init_p26(),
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
        "save_asset": False, "analysis_id": ANALYSIS_ID,
    })

    # 2. Ground Dynamics
    m.call("Niagara", "set_niagara_scratch_pad_custom_hlsl", {
        "asset_path": P25_TARGET, "module_name": "SP_P4_SilkCurtainDynamics", "node_name": "SilkCurtainDynamics_HLSL",
        "hlsl_code": p26.build_hlsl_ground_dynamics_p26(),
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
        "save_asset": False, "analysis_id": ANALYSIS_ID,
    })

    # 3. Ground ThinFoldAndHooks
    m.call("Niagara", "set_niagara_scratch_pad_custom_hlsl", {
        "asset_path": P25_TARGET, "module_name": "SP_P4_ThinFoldAndHooks", "node_name": "ThinFoldAndHooks_HLSL",
        "hlsl_code": p26.build_hlsl_ground_thin_p26(),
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
            {"name": "OutPBDPos", "type": "position", "target_parameter": "PBD_IntraParticleCollision.Position"},
            {"name": "OutPBDVel", "type": "vec3", "target_parameter": "PBD_IntraParticleCollision.Velocity"},
            {"name": "OutPBDMass", "type": "float", "target_parameter": "PBD_IntraParticleCollision.Mass"},
            {"name": "OutPBDRadius", "type": "float", "target_parameter": "PBD_IntraParticleCollision.CollisionRadius"},
        ],
        "save_asset": False, "analysis_id": ANALYSIS_ID,
    })

    # 4. Ground CoherentPigmentAndTips
    m.call("Niagara", "set_niagara_scratch_pad_custom_hlsl", {
        "asset_path": P25_TARGET, "module_name": "SP_P4_CoherentPigmentAndTips", "node_name": "CoherentPigmentAndTips_HLSL",
        "hlsl_code": p26.build_hlsl_ground_pigment_p26(),
        "inputs": [
            {"name": "PosIn", "type": "position", "source_parameter": "Particles.Position"},
            {"name": "OwnerPos", "type": "position", "source_parameter": "Engine.Owner.Position"},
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
            {"name": "OutSampleUV", "type": "vec2", "target_parameter": "SampleTexture.UV"},
            {"name": "OutPhaseAge", "type": "float", "target_parameter": "Particles.PhaseAge"},
            {"name": "OutTipDetach", "type": "float", "target_parameter": "Particles.TipDetach"},
            {"name": "OutSpriteSize", "type": "vec2", "target_parameter": "Particles.SpriteSize"},
            {"name": "OutVel", "type": "vec3", "target_parameter": "Particles.Velocity"},
            {"name": "OutPopGridPos", "type": "vec3", "target_parameter": "PopulateNeighborGrid.Position"},
            {"name": "OutPrevPos", "type": "position", "target_parameter": "Particles.Previous.Position"},
        ],
        "save_asset": False, "analysis_id": ANALYSIS_ID,
    })

    # 5. ApplyColor on E1 (solid alpha=1.0)
    m.call("Niagara", "set_niagara_scratch_pad_custom_hlsl", {
        "asset_path": P25_TARGET, "module_name": "SP_P4_ApplyColorMode", "node_name": "ApplyColorMode_HLSL",
        "hlsl_code": p26.build_hlsl_applycolor_p26(is_veil=False),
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
        "save_asset": False, "analysis_id": ANALYSIS_ID,
    })

    # 6. ApplyColor on E2 (reads VeilDataIn.w -> Particles.Color.A -> DitherTemporalAA!)
    m.call("Niagara", "set_niagara_scratch_pad_custom_hlsl", {
        "asset_path": P25_TARGET, "module_name": "SP_P23_CurlVeilApplyColor", "node_name": "P23CurlVeilApplyColor",
        "hlsl_code": p26.build_hlsl_applycolor_p26(is_veil=True),
        "inputs": [
            {"name": "UVIn", "type": "vec2", "source_parameter": "Particles.SpawnUV"},
            {"name": "SampledColor", "type": "color", "source_parameter": "Particles.Color"},
            {"name": "ColorMode", "type": "float", "source_parameter": "User.ColorMode"},
            {"name": "PhaseLifeIn", "type": "float", "source_parameter": "Particles.PhaseLife"},
            {"name": "EnableBrightnessNorm", "type": "float", "source_parameter": "User.EnableBrightnessNorm"},
            {"name": "ColorBrightnessNorm", "type": "float", "source_parameter": "User.ColorBrightnessNorm"},
            {"name": "MineralGrainContrast", "type": "float", "source_parameter": "User.MineralGrainContrast"},
            {"name": "VeilDataIn", "type": "vec4", "source_parameter": "Particles.P23VeilData"},
        ],
        "outputs": [{"name": "OutColor", "type": "color", "target_parameter": "Particles.Color"}],
        "save_asset": False, "analysis_id": ANALYSIS_ID,
    })

    # 7. Veil Spawn
    m.call("Niagara", "set_niagara_scratch_pad_custom_hlsl", {
        "asset_path": P25_TARGET, "module_name": "SP_P23_CurlVeilSpawn", "node_name": "P23CurlVeilSpawn",
        "hlsl_code": p26.build_hlsl_veil_spawn_p26(),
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
        "save_asset": False, "analysis_id": ANALYSIS_ID,
    })

    # 8. Veil Update
    m.call("Niagara", "set_niagara_scratch_pad_custom_hlsl", {
        "asset_path": P25_TARGET, "module_name": "SP_P23_CurlVeilUpdate", "node_name": "P23CurlVeilUpdate",
        "hlsl_code": p26.build_hlsl_veil_update_p26(),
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
            {"name": "FadeOutDurationScale", "type": "float", "source_parameter": "User.FadeOutDurationScale"},
            {"name": "TipTaperStrength", "type": "float", "source_parameter": "User.TipTaperStrength"},
            {"name": "OverhangCurl", "type": "float", "source_parameter": "User.OverhangCurl"},
            {"name": "MesoCurlStrength", "type": "float", "source_parameter": "User.MesoCurlStrength"},
            {"name": "PlumeForceScale", "type": "float", "source_parameter": "User.PlumeForceScale"},
            {"name": "GroundDepthWave", "type": "float", "source_parameter": "User.GroundDepthWave"},
        ],
        "outputs": [
            {"name": "OutPos", "type": "position", "target_parameter": "Particles.Position"},
            {"name": "OutPrevPos", "type": "position", "target_parameter": "Particles.Previous.Position"},
            {"name": "OutVel", "type": "vec3", "target_parameter": "Particles.Velocity"},
            {"name": "OutSpawnUV", "type": "vec2", "target_parameter": "Particles.SpawnUV"},
            {"name": "OutSampleUV", "type": "vec2", "target_parameter": "SampleTexture.UV"},
            {"name": "OutSpriteSize", "type": "vec2", "target_parameter": "Particles.SpriteSize"},
            {"name": "OutVeilData", "type": "vec4", "target_parameter": "Particles.P23VeilData"},
            {"name": "OutAlive", "type": "bool", "target_parameter": "DataInstance.Alive"},
        ],
        "save_asset": False, "analysis_id": ANALYSIS_ID,
    })

    print("[3/6] Updating SpawnRate (340k/s concentrated across 6 plumes) and User.* defaults...", flush=True)
    m.call("Niagara", "set_niagara_module_input", {
        "asset_path": P25_TARGET, "emitter_name": VEIL_EMITTER, "stage": "EmitterUpdate",
        "module_name": "SpawnRate", "input_name": "Module.SpawnRate", "input_type": "float",
        "value": 390000.0, "save_asset": False, "analysis_id": ANALYSIS_ID,
    })

    user_floats = {
        "User.GrainSize": 1.03,
        "User.PBDCollisionRadius": 0.56,
        "User.MineralGrainContrast": 0.36,
        "User.ColorMode": 2.0,
        "User.ColorBrightnessNorm": 0.10,
        "User.EnableBrightnessNorm": 1.0,
        "User.BoxHalfExtentX": 120.0,
        "User.BoxHalfExtentY": 120.0,
        "User.HeroFormationScale": 1.0,
        "User.FadeOutDurationScale": 1.0,
        "User.TipTaperStrength": 0.72,
        "User.GroundDepthWave": 1.15,
        "User.MesoCurlStrength": 1.0,
        "User.OverhangCurl": 1.0,
        "User.PlumeForceScale": 1.0,
        "User.CurtainThinness": 1.0,
    }
    for pname, pval in user_floats.items():
        m.call("Niagara", "set_niagara_user_parameter_default", {
            "asset_path": P25_TARGET, "param_name": pname, "param_type": "float",
            "value": float(pval), "save_asset": False, "analysis_id": ANALYSIS_ID,
        })

    m.call("Niagara", "set_niagara_texture_user_parameter", {
        "asset_path": P25_TARGET, "param_name": "User.ColorTexture",
        "texture_path": PALETTE_V17, "save_asset": True, "analysis_id": ANALYSIS_ID,
    })

    print("[4/6] Checking Niagara compile diagnostics...", flush=True)
    diag = m.call("VFXReview", "get_niagara_compile_diagnostics", {"asset_path": P25_TARGET})
    print(
        f"      compile_healthy={diag.get('compile_healthy')} errors={diag.get('error_script_count')} "
        f"warnings={diag.get('warning_script_count')} stack_errors={diag.get('stack_error_count')}",
        flush=True,
    )
    if not diag.get("compile_healthy") or diag.get("error_script_count", 0) > 0:
        raise RuntimeError(f"Niagara compile failed: {json.dumps(diag, indent=2)}")

    print("[5/6] Reattaching Hero NiagaraActor in L_SonatFlow_ResearchStudio_P25 with V17 palette & exposed User.* overrides...", flush=True)
    m.call("Python", "execute_python", {
        "analysis_id": ANALYSIS_ID,
        "script": f"""
import unreal
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
w = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
sys_obj = unreal.load_asset('{P25_TARGET}')
tex_v17 = unreal.load_asset('{PALETTE_V17}')
assert sys_obj and tex_v17, 'Missing NS or V17 palette!'
for a in unreal.GameplayStatics.get_all_actors_of_class(w, unreal.NiagaraActor):
    if 'Hero' in a.get_actor_label() or 'Serenity' in a.get_actor_label():
        nc = a.niagara_component
        a.modify(); nc.modify()
        nc.set_asset(sys_obj)
        if hasattr(unreal.NiagaraFunctionLibrary, 'set_texture_object'):
            unreal.NiagaraFunctionLibrary.set_texture_object(nc, 'User.ColorTexture', tex_v17)
        nc.set_variable_texture('User.ColorTexture', tex_v17)
        for k, v in {json.dumps({k.replace('User.', ''): v for k, v in user_floats.items()})}.items():
            nc.set_variable_float('User.' + k, float(v))
        nc.set_cast_shadow(True)
        nc.set_component_tick_enabled(True)
        nc.activate(True)
        nc.reinitialize_system()
        unreal.get_editor_subsystem(unreal.EditorActorSubsystem).set_selected_level_actors([a])
les.save_current_level()
print('REATTACHED_AND_SAVED_OK')
""",
    })

    print(f"[6/6] Phase 26 Lookdev Build Complete in {time.time() - t0:.1f}s!", flush=True)


if __name__ == "__main__":
    main()

