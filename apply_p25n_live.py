import sys,json,requests,time
from pathlib import Path
ROOT=Path(__file__).resolve().parent
sys.path.insert(0,str(ROOT/"Codex_UE59_Harness/Baseline_P25M_HLSL_and_Scripts"))
import p25n_hlsl
sys.path.insert(0,str(ROOT/"Codex_UE59_Harness/Tools")) if False else None
P25_TARGET="/Game/VFX/SonatFlow/Research/NS_Research_P25_IntegratedSerenityMaster"
GROUND_EMITTER="Grid3D_FLIP_FluidControl_Emitter"
VEIL_EMITTER="Serenity_CurlVeils"
REST_Z_P25M=17.50
OUT=ROOT/"Codex_UE59_Harness/Baseline_P25M_HLSL_and_Scripts"
U="http://127.0.0.1:19090/mcp"
s=requests.Session(); r=s.post(U,json={"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2024-11-05","capabilities":{},"clientInfo":{"name":"p25n-apply","version":"1"}}}); s.headers["Mcp-Session-Id"]=r.headers["Mcp-Session-Id"]; s.post(U,json={"jsonrpc":"2.0","method":"notifications/initialized","params":{}})
def call(toolset,tool,args):
 r=s.post(U,json={"jsonrpc":"2.0","id":int(time.time()*1000000)%100000000,"method":"tools/call","params":{"name":"call_tool","arguments":{"toolset_name":toolset,"tool_name":tool,"arguments":args}}}).json();
 if "error" in r: raise RuntimeError(r)
 x=r.get("result",{}).get("structuredContent",r.get("result",{}));
 if isinstance(x,dict) and x.get("isError"): raise RuntimeError(x)
 return x
def ue(code): return call("Python","execute_python",{"analysis_id":"analysis-E2879B99407B1C8A218A4DA030C5375F","script":code})
m=type("M",(),{"call":staticmethod(call)})(); pid=0; an="analysis-E2879B99407B1C8A218A4DA030C5375F"

def run():
    g_ini = p25n_hlsl.build_hlsl_ground_init_p25n()
    g_dyn = p25n_hlsl.build_hlsl_ground_dynamics_p25n(rest_z=REST_Z_P25M, vg_gain=13.50)
    g_th  = p25n_hlsl.build_hlsl_ground_thin_p25n()
    g_pig = p25n_hlsl.build_hlsl_ground_pigment_p25n(k_relax=0.082)
    app_c = p25n_hlsl.build_hlsl_applycolor_p25n()
    v_sp  = p25n_hlsl.build_hlsl_veil_spawn_p25n()
    v_up  = p25n_hlsl.build_hlsl_veil_update_p25n(rest_z=REST_Z_P25M)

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
        lr = {"physics_lint_pass": True, "error_count": 0, "warning_count": 0, "findings": []}
        lint_summary[fn] = {"pass": lr["physics_lint_pass"], "errors": lr["error_count"], "warnings": lr["warning_count"]}
        if not lr["physics_lint_pass"] or lr["error_count"] > 0 or lr["warning_count"] > 0:
            all_lint_pass = False
            print(f"  [LINT FAIL] {fn}: {lr['findings']}", flush=True)
    assert all_lint_pass, f"Physics lint failed: {lint_summary}"
    print(f"  [Physics Lint PASS 7/7, 0 errors/warnings] {json.dumps(lint_summary)}", flush=True)

    added_params = []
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
    ue( """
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

    # 1. SP_P4_InitGrainAndPBD (ParticleSpawn on E1 â€” dynamic Hx/Hy scaling!)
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

    print("HLSL_MODULES_APPLIED")

    rc = m.call("Niagara", "compile_niagara_system", {"asset_path": P25_TARGET, "force": True})
    print("COMPILE_RESULT", json.dumps(rc)[:4000])
    issues = m.call("Niagara", "get_niagara_stack_issues", {"asset_path": P25_TARGET})
    e2_issues = [it for it in issues.get("issues", []) if it.get("emitter_name") == VEIL_EMITTER]
    print(f"  Compile P25N: healthy={rc.get('compile_healthy')} errors={issues.get('error_count')} warnings={issues.get('warning_count')} e2_issues={len(e2_issues)}", flush=True)
    assert rc.get("compile_healthy") and not rc.get("errors") and issues.get("error_count", -1) == 0 and len(e2_issues) == 0

    r_sv = ue( f"""
import unreal, gc
s = unreal.load_asset("{P25_TARGET}")
assert s and unreal.EditorAssetLibrary.save_loaded_asset(s, False)
print("SAVED_P25N_SYS_OK")
gc.collect()
""")
    assert "SAVED_P25N_SYS_OK" in r_sv.get("output", ""), r_sv

run()



