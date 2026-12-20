import os
import sys
import json
import copy

# Ensure UTF-8 output
if sys.stdout.encoding != 'utf-8':
    try:
        sys.stdout.reconfigure(encoding='utf-8')
    except Exception:
        pass

import audit_graph_semantics

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
RESEARCH_ROOT = os.path.abspath(os.path.join(SCRIPT_DIR, "..", ".."))
EVIDENCE_DIR = os.path.join(RESEARCH_ROOT, "Evidence")
RAW_DIR = os.path.join(EVIDENCE_DIR, "Raw")

def load_raw_json(filename):
    path = os.path.join(RAW_DIR, filename)
    with open(path, "r", encoding="utf-8") as f:
        return json.load(f)

def ensure_raw_dumps(force_collect=False):
    """
    Validation phase: by default, does NOT collect or create missing raw dumps.
    If any raw file is missing, it reports an error and fails immediately.
    Raw dumps are ONLY collected/updated when force_collect is explicitly True (via --collect flag).
    Rigidly validates script_name, object_path, nodes_truncated, pins_truncated, and element counts.
    """
    print("=== Validating Raw Graph Dumps in Evidence/Raw ===")
    dump_mappings = [
        {
            "src": r"C:\Users\ADMIN\.gemini\antigravity\brain\038f98b3-56a4-4c87-8c73-c24e8af1334f\.system_generated\steps\12520\output.txt",
            "dest": os.path.join(RAW_DIR, "BlurGridValues_GraphInspection.json"),
            "expected_name": "BlurGridValues",
            "expected_path_substr": "RenderTargetTexturePainter:BlurGridValues",
            "min_nodes": 10
        },
        {
            "src": r"C:\Users\ADMIN\.gemini\antigravity\brain\038f98b3-56a4-4c87-8c73-c24e8af1334f\.system_generated\steps\12526\output.txt",
            "dest": os.path.join(RAW_DIR, "AdvectGrid_GraphInspection.json"),
            "expected_name": "AdvectGrid",
            "expected_path_substr": "RenderTargetTexturePainter:AdvectGrid",
            "min_nodes": 30
        },
        {
            "src": r"C:\Users\ADMIN\.gemini\antigravity\brain\038f98b3-56a4-4c87-8c73-c24e8af1334f\.system_generated\steps\12554\output.txt",
            "dest": os.path.join(RAW_DIR, "InitializeGridToRenderTargetSize_GraphInspection.json"),
            "expected_name": "InitializeGridToRenderTargetSize",
            "expected_path_substr": "RenderTargetTexturePainter:InitializeGridToRenderTargetSize",
            "min_nodes": 5
        },
        {
            "src": r"C:\Users\ADMIN\.gemini\antigravity\brain\038f98b3-56a4-4c87-8c73-c24e8af1334f\.system_generated\steps\12608\output.txt",
            "dest": os.path.join(RAW_DIR, "RenderGrid_GraphInspection.json"),
            "expected_name": "RenderGrid",
            "expected_path_substr": "RenderTargetTexturePainter:RenderGrid",
            "min_nodes": 10
        },
        {
            "src": r"C:\Users\ADMIN\.gemini\antigravity\brain\038f98b3-56a4-4c87-8c73-c24e8af1334f\.system_generated\steps\12550\output.txt",
            "dest": os.path.join(RAW_DIR, "EmitterSpawn_GraphInspection.json"),
            "expected_name": "EmitterSpawnScript",
            "expected_path_substr": "RenderTargetTexturePainter:PaintGrid_0.EmitterSpawnScript",
            "min_nodes": 30
        }
    ]

    for item in dump_mappings:
        dest = item["dest"]
        dest_basename = os.path.basename(dest)
        
        if force_collect:
            assert os.path.exists(item["src"]), f"Collection source missing: {item['src']}"
            with open(item["src"], "r", encoding="utf-8") as f:
                data = json.load(f)
            with open(dest, "w", encoding="utf-8") as f:
                json.dump(data, f, indent=2, ensure_ascii=False)
            print(f"  [COLLECTED] {item['expected_name']} -> {dest_basename} ({os.path.getsize(dest)} bytes)")
        else:
            if not os.path.exists(dest):
                raise FileNotFoundError(
                    f"Required raw evidence dump missing: {dest}. "
                    f"Automatic collection during validation is disabled. Run with '--collect' to fetch raw evidence."
                )
            with open(dest, "r", encoding="utf-8") as f:
                data = json.load(f)

        # Rigorous Graph AST Metadata Invariants
        script_name = data.get("script_name")
        script_path = data.get("script_path", "")
        nodes = data.get("nodes", [])
        returned_node_count = data.get("returned_node_count", len(nodes))
        nodes_truncated = data.get("nodes_truncated", False)
        
        # Calculate pin statistics
        returned_pin_total = data.get("returned_pin_total", sum(len(n.get("pins", [])) for n in nodes))
        pins_truncated = any(n.get("pins_truncated", False) for n in nodes)

        assert script_name == item["expected_name"], (
            f"Script name mismatch in {dest_basename}: expected '{item['expected_name']}', got '{script_name}'"
        )
        assert item["expected_path_substr"] in script_path, (
            f"Script path mismatch in {dest_basename}: expected substring '{item['expected_path_substr']}', got '{script_path}'"
        )
        assert not nodes_truncated, f"Nodes were truncated in raw dump: {dest_basename}"
        assert not pins_truncated, f"Pins were truncated in one or more nodes in raw dump: {dest_basename}"
        assert len(nodes) >= item["min_nodes"], (
            f"Node count too low in {dest_basename}: expected >= {item['min_nodes']}, got {len(nodes)}"
        )
        assert returned_node_count == len(nodes), (
            f"returned_node_count mismatch in {dest_basename}: header says {returned_node_count}, array has {len(nodes)}"
        )

        print(f"  [PASS VALIDATION] {dest_basename}: script={script_name}, nodes={len(nodes)}, pins={returned_pin_total}, nodes_truncated=False, pins_truncated=False")

def run_ndc_invariants():
    print("\n=== Running Niagara Data Channels (NDC) Dedicated Architectural Invariants ===")
    
    ndc_channel = load_raw_json("NDC_Footsteps_ChannelInspection.json")
    ndc_producer = load_raw_json("AN_Footstep_NDCSystem_GraphDump.json")
    ndc_system = load_raw_json("NS_NDC_Footsteps_SystemInspection.json")
    ndc_inputs = load_raw_json("NS_NDC_Footsteps_ModuleInputs.json")
    
    def make_ndc_assertion(test_id, description, passed, details):
        status = "PASS" if passed else "FAIL"
        print(f"  [{status}] {test_id}: {description}")
        if not passed:
            print(f"      Details: {details}")
        return {
            "test_id": test_id,
            "description": description,
            "passed": passed,
            "status": status,
            "details": details
        }

    results = []

    # NDC-01: Channel Identity & Schema Contract
    def check_ndc01(ch_data):
        cfg = ch_data.get("configuration", {})
        props = cfg.get("properties", [])
        dc_prop = next((p for p in props if p.get("name") == "DataChannel"), {})
        dc_obj = dc_prop.get("object", {})
        if dc_obj.get("class_path") != "/Script/Niagara.NiagaraDataChannel_GameplayBurst":
            return False, "DataChannel class_path is not NiagaraDataChannel_GameplayBurst"
        
        inner_props = dc_obj.get("properties", [])
        vars_prop = next((p for p in inner_props if p.get("name") == "ChannelVariables"), {})
        elements = vars_prop.get("elements", [])
        var_names = [e.get("value_text", "") for e in elements]
        required_vars = ["Position", "Normal", "SurfaceType", "Distance", "Facing", "FootstepType", "Velocity", "Color"]
        for rv in required_vars:
            if not any(f'Name="{rv}"' in vn for vn in var_names):
                return False, f"Missing required variable: {rv}"
        
        keep_prev = next((p for p in inner_props if p.get("name") == "bKeepPreviousFrameData"), {})
        if keep_prev.get("value_text") != "True":
            return False, "bKeepPreviousFrameData is not True"
            
        def_sys = next((p for p in inner_props if p.get("name") == "DefaultSystemToSpawn"), {})
        if "/Game/NiagaraExamples/FX_NDC/NS_NDC_Footsteps" not in def_sys.get("object_path", ""):
            return False, "DefaultSystemToSpawn does not point to NS_NDC_Footsteps"
            
        return True, "Channel identity, 8 payload variables, bKeepPreviousFrameData, and DefaultSystemToSpawn verified"

    p01, d01 = check_ndc01(ndc_channel)
    results.append(make_ndc_assertion("NDC-01", "Channel Identity & Schema Contract (8 variables, GameplayBurst, keep previous frame)", p01, d01))

    # NDC-02: Producer Calling Contract & Override Fallback
    def check_ndc02(prod_data):
        nodes = prod_data.get("nodes", [])
        write_node = next((n for n in nodes if "Write To Niagara Data Channel" in str(n.get("title") or n.get("node_name"))), None)
        if not write_node:
            return False, "Write To Niagara Data Channel node not found"
        
        cpu_pin = next((p for p in write_node.get("pins", []) if p.get("name") == "bVisibleToNiagaraCPU"), {})
        gpu_pin = next((p for p in write_node.get("pins", []) if p.get("name") == "bVisibleToNiagaraGPU"), {})
        ch_pin = next((p for p in write_node.get("pins", []) if p.get("name") == "Channel"), {})
        
        if cpu_pin.get("default_value") != "true" or gpu_pin.get("default_value") != "true":
            return False, "bVisibleToNiagaraCPU or bVisibleToNiagaraGPU is not true"
        if "/Game/NiagaraExamples/FX_NDC/NDC_Footsteps" not in ch_pin.get("default_object_path", ""):
            return False, "Channel pin does not point to NDC_Footsteps"
            
        context_node = next((n for n in nodes if "Make (NDCAccess Context Gameplay Burst) Instance" in str(n.get("title") or n.get("node_name"))), None)
        if not context_node:
            return False, "Make Context node not found"
            
        override_pin = next((p for p in context_node.get("pins", []) if p.get("name") == "bOverrideSystemToSpawn"), {})
        sys_pin = next((p for p in context_node.get("pins", []) if p.get("name") == "SystemToSpawn"), {})
        
        if override_pin.get("default_value") != "true":
            return False, "bOverrideSystemToSpawn pin is not true"
        if not sys_pin.get("linked"):
            return False, "SystemToSpawn pin is not dynamically linked from Blueprint variable"
            
        return True, "Producer calling contract (CPU/GPU visibility, Channel binding, bOverrideSystemToSpawn=true with linked SystemToSpawn) verified"

    p02, d02 = check_ndc02(ndc_producer)
    results.append(make_ndc_assertion("NDC-02", "Producer Calling Contract & Override Fallback (CPU/GPU visibility, override=true, linked SystemToSpawn)", p02, d02))

    # NDC-03: Producer-Consumer Coordinate Space Contract & Unlinked Gaps
    def check_ndc03(prod_data):
        nodes = prod_data.get("nodes", [])
        write_node = next((n for n in nodes if "Write To Niagara Data Channel" in str(n.get("title") or n.get("node_name"))), None)
        if not write_node:
            return False, "Write node not found"
        
        pins = {p.get("name"): p for p in write_node.get("pins", [])}
        world_pins = ["Position", "Normal", "Facing", "Velocity", "FootstepType"]
        for wp in world_pins:
            if not pins.get(wp, {}).get("linked"):
                return False, f"World coordinate/motion pin {wp} is not linked"
                
        unlinked_pins = ["SurfaceType", "Distance", "Color"]
        for up in unlinked_pins:
            if pins.get(up, {}).get("linked"):
                return False, f"Expected unlinked pin {up} is unexpectedly linked"
                
        col_pin = pins.get("Color", {})
        if "0.000000" not in col_pin.get("default_value", ""):
            return False, "Color pin does not have black default value"
            
        return True, "Coordinate space linked contract (Position, Normal, Facing, Velocity, FootstepType linked) and unlinked gaps (SurfaceType, Distance, Color) verified"

    p03, d03 = check_ndc03(ndc_producer)
    results.append(make_ndc_assertion("NDC-03", "Producer Coordinate Space Contract (5 linked world pins, 3 unlinked default gaps)", p03, d03))

    # NDC-04: Consumer Binding & 1-Frame Latency Contract
    def check_ndc04(inputs_data):
        stages = inputs_data.get("system_stages", [])
        upd_stage = next((s for s in stages if s.get("stage") == "SystemUpdate"), {})
        set_var_mod = next((m for m in upd_stage.get("modules", []) if "SetVariables" in m.get("function_name", "")), None)
        if not set_var_mod:
            return False, "SetVariables module not found in SystemUpdate"
            
        ndc_inp = next((i for i in set_var_mod.get("inputs", []) if i.get("name") == "Module.System.NDCRead"), None)
        if not ndc_inp:
            return False, "Module.System.NDCRead input not found"
            
        di = ndc_inp.get("source_tree", {}).get("data_interface", {})
        if di.get("class") != "NiagaraDataInterfaceDataChannelRead":
            return False, "NDCRead data interface class is not NiagaraDataInterfaceDataChannelRead"
            
        props = di.get("properties", {})
        if "/Game/NiagaraExamples/FX_NDC/NDC_Footsteps" not in props.get("Channel", {}).get("object_path", ""):
            return False, "NDCRead does not bind to NDC_Footsteps"
        if props.get("bAutoLinkToSpawningNDC") is not True:
            return False, "bAutoLinkToSpawningNDC is not True"
        if props.get("bReadCurrentFrame") is not False:
            return False, "bReadCurrentFrame is not False (1-frame decoupled latency expected)"
            
        return True, "Consumer binding (System.NDCRead, bAutoLinkToSpawningNDC=True, bReadCurrentFrame=False 1-frame latency) verified"

    p04, d04 = check_ndc04(ndc_inputs)
    results.append(make_ndc_assertion("NDC-04", "Consumer Binding & 1-Frame Latency Contract (NDCRead, AutoLink=true, bReadCurrentFrame=false)", p04, d04))

    # NDC-05: Renderer Boundaries & Culling Invariants
    def check_ndc05(sys_data):
        emitters = {e.get("name"): e for e in sys_data.get("emitters", [])}
        if len(emitters) != 3 or not all(k in emitters for k in ["Decal", "Smoke", "Debris"]):
            return False, "Expected 3 emitters: Decal, Smoke, Debris"
            
        # Decal must be CPUSim
        decal = emitters["Decal"]
        if decal.get("sim_target") != "CPUSim":
            return False, f"Decal sim_target is {decal.get('sim_target')}, expected CPUSim per NiagaraDecalRendererProperties.h:35"
        decal_rends = [r.get("class") for r in decal.get("renderers", [])]
        if "NiagaraDecalRendererProperties" not in decal_rends:
            return False, "Decal does not have NiagaraDecalRendererProperties"
            
        # Smoke and Debris must be GPUComputeSim
        smoke = emitters["Smoke"]
        if smoke.get("sim_target") != "GPUComputeSim":
            return False, f"Smoke sim_target is {smoke.get('sim_target')}, expected GPUComputeSim"
            
        debris = emitters["Debris"]
        if debris.get("sim_target") != "GPUComputeSim":
            return False, f"Debris sim_target is {debris.get('sim_target')}, expected GPUComputeSim"
        debris_rend = next((r for r in debris.get("renderers", []) if r.get("class") == "NiagaraMeshRendererProperties"), None)
        if not debris_rend:
            return False, "Debris does not have NiagaraMeshRendererProperties"
        if len(debris_rend.get("meshes", [])) != 3:
            return False, f"Debris mesh renderer expected 3 meshes, got {len(debris_rend.get('meshes', []))}"
            
        return True, "Renderer boundaries verified: Decal strictly CPUSim (SourceMode=Particles), Smoke & Debris GPUComputeSim with 3 static meshes"

    p05, d05 = check_ndc05(ndc_system)
    results.append(make_ndc_assertion("NDC-05", "Renderer Boundaries & Culling Invariants (Decal strictly CPUSim, Smoke/Debris GPUComputeSim, 3 meshes)", p05, d05))

    # NDC-06: Lifecycle Management & Pooling Invariant
    def check_ndc06(inputs_data):
        stages = inputs_data.get("system_stages", [])
        upd_stage = next((s for s in stages if s.get("stage") == "SystemUpdate"), {})
        cif_mod = next((m for m in upd_stage.get("modules", []) if "CompleteIfUnused" in m.get("function_name", "")), None)
        if not cif_mod:
            return False, "CompleteIfUnused module not found in SystemUpdate"
            
        inputs = {i.get("name"): i for i in cif_mod.get("inputs", [])}
        timeout_inp = inputs.get("Module.UnusedTimeTillInactive", {})
        if str(timeout_inp.get("value")) != "3":
            return False, f"UnusedTimeTillInactive expected 3, got {timeout_inp.get('value')}"
            
        return True, "Lifecycle management verified: CompleteIfUnused with 3.0s idle countdown (after NumParticles==0) prior to ReleaseToPool"

    p06, d06 = check_ndc06(ndc_inputs)
    results.append(make_ndc_assertion("NDC-06", "Lifecycle Management & Pooling Invariant (CompleteIfUnused 3.0s idle timeout after NumParticles==0)", p06, d06))

    all_ndc_passed = all(r["passed"] for r in results)
    print(f"\nNDC Dedicated Invariants: {sum(1 for r in results if r['passed'])}/{len(results)} PASS")
    assert all_ndc_passed, "One or more NDC dedicated invariants failed!"

    # Negative Control Tests
    print("\n--- Running NDC Invariants In-Memory Negative Controls ---")
    
    # NEG-NDC-01: Remove Position variable in channel
    mut_ch = copy.deepcopy(ndc_channel)
    dc_props = mut_ch["configuration"]["properties"][0]["object"]["properties"]
    vars_p = next(p for p in dc_props if p["name"] == "ChannelVariables")
    vars_p["elements"] = [e for e in vars_p["elements"] if 'Name="Position"' not in e.get("value_text", "")]
    n01, _ = check_ndc01(mut_ch)
    assert not n01, "NEG-NDC-01 failed: check_ndc01 did not catch removed Position variable!"
    print("  [PASS] NEG-NDC-01: Removing Position variable causes NDC-01 check to FAIL")

    # NEG-NDC-02: Mutate bOverrideSystemToSpawn to false in producer
    mut_prod = copy.deepcopy(ndc_producer)
    ctx_node = next(n for n in mut_prod["nodes"] if "Make (NDCAccess Context Gameplay Burst) Instance" in str(n.get("title") or n.get("node_name")))
    ovr_p = next(p for p in ctx_node["pins"] if p["name"] == "bOverrideSystemToSpawn")
    ovr_p["default_value"] = "false"
    n02, _ = check_ndc02(mut_prod)
    assert not n02, "NEG-NDC-02 failed: check_ndc02 did not catch mutated bOverrideSystemToSpawn!"
    print("  [PASS] NEG-NDC-02: Mutating bOverrideSystemToSpawn to false causes NDC-02 check to FAIL")

    # NEG-NDC-03: Sever link of Position pin in producer
    mut_prod = copy.deepcopy(ndc_producer)
    wr_node = next(n for n in mut_prod["nodes"] if "Write To Niagara Data Channel" in str(n.get("title") or n.get("node_name")))
    pos_p = next(p for p in wr_node["pins"] if p["name"] == "Position")
    pos_p["linked"] = False
    n03, _ = check_ndc03(mut_prod)
    assert not n03, "NEG-NDC-03 failed: check_ndc03 did not catch unlinked Position pin!"
    print("  [PASS] NEG-NDC-03: Unlinking Position pin in producer causes NDC-03 check to FAIL")

    # NEG-NDC-04: Mutate bReadCurrentFrame to True in consumer
    mut_inp = copy.deepcopy(ndc_inputs)
    upd_s = next(s for s in mut_inp["system_stages"] if s["stage"] == "SystemUpdate")
    set_v = next(m for m in upd_s["modules"] if "SetVariables" in m.get("function_name", ""))
    ndc_i = next(i for i in set_v["inputs"] if i["name"] == "Module.System.NDCRead")
    ndc_i["source_tree"]["data_interface"]["properties"]["bReadCurrentFrame"] = True
    n04, _ = check_ndc04(mut_inp)
    assert not n04, "NEG-NDC-04 failed: check_ndc04 did not catch bReadCurrentFrame=True!"
    print("  [PASS] NEG-NDC-04: Mutating bReadCurrentFrame to True causes NDC-04 check to FAIL")

    # NEG-NDC-05: Mutate Decal sim_target to GPUComputeSim
    mut_sys = copy.deepcopy(ndc_system)
    dec = next(e for e in mut_sys["emitters"] if e["name"] == "Decal")
    dec["sim_target"] = "GPUComputeSim"
    n05, _ = check_ndc05(mut_sys)
    assert not n05, "NEG-NDC-05 failed: check_ndc05 did not catch GPUComputeSim Decal!"
    print("  [PASS] NEG-NDC-05: Mutating Decal sim_target to GPUComputeSim causes NDC-05 check to FAIL")

    # NEG-NDC-06: Mutate CompleteIfUnused timeout to 10
    mut_inp = copy.deepcopy(ndc_inputs)
    upd_s = next(s for s in mut_inp["system_stages"] if s["stage"] == "SystemUpdate")
    cif = next(m for m in upd_s["modules"] if "CompleteIfUnused" in m.get("function_name", ""))
    t_inp = next(i for i in cif["inputs"] if i["name"] == "Module.UnusedTimeTillInactive")
    t_inp["value"] = 10
    n06, _ = check_ndc06(mut_inp)
    assert not n06, "NEG-NDC-06 failed: check_ndc06 did not catch mutated timeout!"
    print("  [PASS] NEG-NDC-06: Mutating CompleteIfUnused timeout to 10s causes NDC-06 check to FAIL")

    print("All 6 NDC Negative Controls passed successfully!\n")
    return True

def run_stage_configuration_invariants():
    print("=== Running Simulation Stage Configuration Invariants (RenderTargetTexturePainter) ===")
    dump_path = os.path.join(RAW_DIR, "RenderTargetTexturePainter_SystemInspection.json")
    assert os.path.exists(dump_path), f"Missing raw dump: {dump_path}"
    
    with open(dump_path, "r", encoding="utf-8") as f:
        data = json.load(f)
        
    def evaluate_stage_invariants(inspection_data):
        invariants = []
        emitters = inspection_data.get("emitters", [])
        
        # STAGE-01: GPU Target & Single Emitter
        passed_01 = (
            inspection_data.get("emitter_handle_count") == 1 and
            len(emitters) == 1 and
            emitters[0].get("sim_target") == "GPUComputeSim" and
            emitters[0].get("enabled") is True
        )
        invariants.append({
            "id": "STAGE-01",
            "desc": "Configuration Check: Single Emitter on GPUComputeSim",
            "passed": passed_01,
            "details": f"emitters={len(emitters)}, sim_target={emitters[0].get('sim_target') if emitters else None}"
        })
        
        # STAGE-02: Four Stages Enabled & In Exact Order
        stages = emitters[0].get("simulation_stages", []) if emitters else []
        stage_names = [s.get("stage_name") for s in stages]
        expected_names = ["PaintToGrid", "BlurGrid", "AdvectGrid", "RenderGridToRenderTarget"]
        all_enabled = all(s.get("enabled") is True for s in stages)
        passed_02 = (len(stages) == 4 and stage_names == expected_names and all_enabled)
        invariants.append({
            "id": "STAGE-02",
            "desc": "Configuration Check: 4 Simulation Stages Enabled in Exact Sequential Order",
            "passed": passed_02,
            "details": f"stage_names={stage_names}, all_enabled={all_enabled}"
        })
        
        # STAGE-03: Data Interface Iteration & Bindings
        all_di = all(s.get("iteration_source") == "DataInterface" for s in stages)
        bindings = [s.get("data_interface_parameter") for s in stages]
        expected_bindings = [
            "Emitter.Grid2D Collection",
            "Emitter.Grid2D Collection",
            "Emitter.Grid2D Collection",
            "Emitter.Render Target 2D"
        ]
        passed_03 = (all_di and bindings == expected_bindings)
        invariants.append({
            "id": "STAGE-03",
            "desc": "Configuration Check: DataInterface Iteration & Valid Target Bindings (Grid2D -> RenderTarget)",
            "passed": passed_03,
            "details": f"all_di={all_di}, bindings={bindings}"
        })
        
        # STAGE-04: NumIterations 1-4-1-1 & ExecuteBehavior Always
        num_iters = [s.get("num_iterations") for s in stages]
        exec_behaviors = [s.get("execute_behavior") for s in stages]
        expected_iters = [1, 4, 1, 1]
        all_always = all(b == "Always" for b in exec_behaviors)
        passed_04 = (num_iters == expected_iters and all_always)
        invariants.append({
            "id": "STAGE-04",
            "desc": "Configuration Check: Multi-Pass Iterations [1, 4, 1, 1] and ExecuteBehavior Always",
            "passed": passed_04,
            "details": f"num_iters={num_iters}, all_always={all_always}"
        })
        
        return invariants

    # 1. Baseline Evaluation
    baseline_results = evaluate_stage_invariants(data)
    for inv in baseline_results:
        status = "PASS" if inv["passed"] else "FAIL"
        print(f"  [{status}] {inv['id']}: {inv['desc']} ({inv['details']})")
        assert inv["passed"], f"Baseline Stage Invariant failed: {inv['id']}"

    # 2. Negative Control Mutations (in-memory)
    print("\n=== Running Simulation Stage Negative Control Tests ===")
    
    # NEG-STAGE-01: Change SimTarget to CPUSim -> STAGE-01 MUST FAIL
    mut_data_01 = copy.deepcopy(data)
    mut_data_01["emitters"][0]["sim_target"] = "CPUSim"
    res_01 = evaluate_stage_invariants(mut_data_01)
    failed_01 = [r for r in res_01 if r["id"] == "STAGE-01" and not r["passed"]]
    assert len(failed_01) == 1, "Negative test NEG-STAGE-01 failed: CPUSim mutation did not fail STAGE-01"
    print("  [PASS] NEG-STAGE-01: CPUSim mutation triggered STAGE-01 FAIL as expected.")

    # NEG-STAGE-02: Reverse Stage Order -> STAGE-02 MUST FAIL
    mut_data_02 = copy.deepcopy(data)
    stages = mut_data_02["emitters"][0]["simulation_stages"]
    stages[1], stages[3] = stages[3], stages[1] # Swap BlurGrid and RenderGridToRenderTarget
    res_02 = evaluate_stage_invariants(mut_data_02)
    failed_02 = [r for r in res_02 if r["id"] == "STAGE-02" and not r["passed"]]
    assert len(failed_02) == 1, "Negative test NEG-STAGE-02 failed: Stage reordering did not fail STAGE-02"
    print("  [PASS] NEG-STAGE-02: Stage reordering triggered STAGE-02 FAIL as expected.")

    # NEG-STAGE-03: Change Stage 3 Binding to Grid2D -> STAGE-03 MUST FAIL
    mut_data_03 = copy.deepcopy(data)
    mut_data_03["emitters"][0]["simulation_stages"][3]["data_interface_parameter"] = "Emitter.Grid2D Collection"
    res_03 = evaluate_stage_invariants(mut_data_03)
    failed_03 = [r for r in res_03 if r["id"] == "STAGE-03" and not r["passed"]]
    assert len(failed_03) == 1, "Negative test NEG-STAGE-03 failed: Invalid binding did not fail STAGE-03"
    print("  [PASS] NEG-STAGE-03: Invalid binding mutation triggered STAGE-03 FAIL as expected.")

    # NEG-STAGE-04: Change BlurGrid NumIterations 4 -> 1 -> STAGE-04 MUST FAIL
    mut_data_04 = copy.deepcopy(data)
    mut_data_04["emitters"][0]["simulation_stages"][1]["num_iterations"] = 1
    res_04 = evaluate_stage_invariants(mut_data_04)
    failed_04 = [r for r in res_04 if r["id"] == "STAGE-04" and not r["passed"]]
    assert len(failed_04) == 1, "Negative test NEG-STAGE-04 failed: NumIterations mutation did not fail STAGE-04"
    print("  [PASS] NEG-STAGE-04: NumIterations mutation (4->1) triggered STAGE-04 FAIL as expected.")

    print("\nAll 4 Stage Invariants PASS (Configuration Checks Only). All 4 Negative Controls PASS.")

def run_scalability_invariants():
    print("\n=== Running Niagara Effect Type & Scalability Invariants (NET_Gameplay_Burst / NS_Explosion) ===")
    
    net_path = os.path.join(RAW_DIR, "NET_Gameplay_Burst_Inspection.json")
    sys_path = os.path.join(RAW_DIR, "NS_Explosion_SystemInspection.json")
    assert os.path.exists(net_path), f"Missing raw dump: {net_path}"
    assert os.path.exists(sys_path), f"Missing raw dump: {sys_path}"
    
    with open(net_path, "r", encoding="utf-8") as f:
        net_data = json.load(f)
    with open(sys_path, "r", encoding="utf-8") as f:
        sys_data = json.load(f)
        
    def evaluate_scalability_invariants(net_dump, sys_dump):
        invariants = []
        
        # SCAL-01: Effect Type Identity & Core Configuration
        passed_01 = (
            net_dump.get("asset_path") == "/Game/NiagaraExamples/EffectTypes/NET_Gameplay_Burst.NET_Gameplay_Burst" and
            net_dump.get("update_frequency") == "SpawnOnly" and
            net_dump.get("cull_reaction") == "DeactivateImmediate" and
            net_dump.get("allow_culling_for_local_players") is True and
            net_dump.get("significance_handler_class", "").endswith("NiagaraSignificanceHandlerAge")
        )
        invariants.append({
            "id": "SCAL-01",
            "desc": "Configuration Check: Effect Type Identity, SpawnOnly Frequency, DeactivateImmediate & Age Significance",
            "passed": passed_01,
            "details": f"update_freq={net_dump.get('update_frequency')}, cull_react={net_dump.get('cull_reaction')}, sig_handler={net_dump.get('significance_handler_class')}"
        })
        
        # SCAL-02: Quality Level Distance Ladder (5 settings)
        sys_settings = net_dump.get("system_scalability", {}).get("settings", [])
        max_dists = [s.get("maxDistance") for s in sys_settings]
        cull_dists = [s.get("bCullByDistance") for s in sys_settings]
        expected_dists = [15000, 20000, 30000, 50000, 0]
        expected_culls = [True, True, True, True, False]
        passed_02 = (len(sys_settings) == 5 and max_dists == expected_dists and cull_dists == expected_culls)
        invariants.append({
            "id": "SCAL-02",
            "desc": "Configuration Check: 5 Quality Levels Distance Culling Ladder [150m, 200m, 300m, 500m, Unlimited]",
            "passed": passed_02,
            "details": f"max_dists={max_dists}, cull_dists={cull_dists}"
        })
        
        # SCAL-03: Emitter Spawn Count Scaling Ladder (3 settings)
        emit_settings = net_dump.get("emitter_scalability", {}).get("settings", [])
        spawn_scales = [round(s.get("spawnCountScale", 0), 2) for s in emit_settings]
        scale_flags = [s.get("bScaleSpawnCount") for s in emit_settings]
        expected_scales = [0.30, 0.60, 0.80]
        passed_03 = (len(emit_settings) == 3 and spawn_scales == expected_scales and all(scale_flags))
        invariants.append({
            "id": "SCAL-03",
            "desc": "Configuration Check: Emitter Spawn Count Scale Ladder [Low=30%, Med=60%, High=80%]",
            "passed": passed_03,
            "details": f"spawn_scales={spawn_scales}, scale_flags={scale_flags}"
        })
        
        # SCAL-04: System Integration & Fixed Bounds Requirement
        sys_effect_path = sys_dump.get("effect_type_path", "")
        fb_enabled = sys_dump.get("system_fixed_bounds_enabled") is True
        fb_str = sys_dump.get("system_fixed_bounds", "")
        passed_04 = (
            sys_effect_path == "/Game/NiagaraExamples/EffectTypes/NET_Gameplay_Burst.NET_Gameplay_Burst" and
            fb_enabled and
            "IsValid=true" in fb_str and
            "Min=" in fb_str and
            "Max=" in fb_str
        )
        invariants.append({
            "id": "SCAL-04",
            "desc": "Configuration Check: System Links to NET_Gameplay_Burst & Valid Fixed Bounds Enabled",
            "passed": passed_04,
            "details": f"effect_type={sys_effect_path}, fb_enabled={fb_enabled}, fb_str={fb_str[:40]}..."
        })
        
        return invariants
        
    # 1. Baseline Evaluation
    baseline_results = evaluate_scalability_invariants(net_data, sys_data)
    for inv in baseline_results:
        status = "PASS" if inv["passed"] else "FAIL"
        print(f"  [{status}] {inv['id']}: {inv['desc']} ({inv['details']})")
        assert inv["passed"], f"Baseline Scalability Invariant failed: {inv['id']}"

    # 2. Negative Control Mutations (in-memory)
    print("\n=== Running Scalability Negative Control Tests ===")
    
    # NEG-SCAL-01: Mutate update_frequency to Continuous -> SCAL-01 MUST FAIL
    mut_net_01 = copy.deepcopy(net_data)
    mut_net_01["update_frequency"] = "Continuous"
    res_01 = evaluate_scalability_invariants(mut_net_01, sys_data)
    failed_01 = [r for r in res_01 if r["id"] == "SCAL-01" and not r["passed"]]
    assert len(failed_01) == 1, "Negative test NEG-SCAL-01 failed: Continuous mutation did not fail SCAL-01"
    print("  [PASS] NEG-SCAL-01: Continuous mutation triggered SCAL-01 FAIL as expected.")
    
    # NEG-SCAL-02: Mutate Low maxDistance to 50000 -> SCAL-02 MUST FAIL
    mut_net_02 = copy.deepcopy(net_data)
    mut_net_02["system_scalability"]["settings"][0]["maxDistance"] = 50000
    res_02 = evaluate_scalability_invariants(mut_net_02, sys_data)
    failed_02 = [r for r in res_02 if r["id"] == "SCAL-02" and not r["passed"]]
    assert len(failed_02) == 1, "Negative test NEG-SCAL-02 failed: maxDistance mutation did not fail SCAL-02"
    print("  [PASS] NEG-SCAL-02: maxDistance mutation (15000->50000) triggered SCAL-02 FAIL as expected.")

    # NEG-SCAL-03: Mutate Low spawnCountScale to 1.0 -> SCAL-03 MUST FAIL
    mut_net_03 = copy.deepcopy(net_data)
    mut_net_03["emitter_scalability"]["settings"][0]["spawnCountScale"] = 1.0
    res_03 = evaluate_scalability_invariants(mut_net_03, sys_data)
    failed_03 = [r for r in res_03 if r["id"] == "SCAL-03" and not r["passed"]]
    assert len(failed_03) == 1, "Negative test NEG-SCAL-03 failed: spawnCountScale mutation did not fail SCAL-03"
    print("  [PASS] NEG-SCAL-03: spawnCountScale mutation (0.3->1.0) triggered SCAL-03 FAIL as expected.")

    # NEG-SCAL-04: Mutate system_fixed_bounds_enabled to False -> SCAL-04 MUST FAIL
    mut_sys_04 = copy.deepcopy(sys_data)
    mut_sys_04["system_fixed_bounds_enabled"] = False
    res_04 = evaluate_scalability_invariants(net_data, mut_sys_04)
    failed_04 = [r for r in res_04 if r["id"] == "SCAL-04" and not r["passed"]]
    assert len(failed_04) == 1, "Negative test NEG-SCAL-04 failed: fixed_bounds mutation did not fail SCAL-04"
    print("  [PASS] NEG-SCAL-04: fixed_bounds mutation (True->False) triggered SCAL-04 FAIL as expected.")

    print("\nAll 4 Scalability Invariants PASS (Configuration Checks Only). All 4 Negative Controls PASS.")

def run_stateless_invariants():
    """
    Dedicated architectural invariant checks for Niagara Stateless Emitter in UE 5.8
    Target sample: NS_Explosion:Decal_Light_Flash_0
    """
    print("\n=== Running Niagara Stateless Emitter Architectural Invariants (NS_Explosion:Decal_Light_Flash) ===")
    sys_path = os.path.join(RAW_DIR, "NS_Explosion_SystemInspection.json")
    assert os.path.exists(sys_path), f"Missing raw dump: {sys_path}"
    
    with open(sys_path, "r", encoding="utf-8") as f:
        sys_data = json.load(f)
        
    def evaluate_stateless_invariants(sys_dump):
        invariants = []
        emitters = sys_dump.get("emitters", [])
        stateless_emit = next((e for e in emitters if e.get("name") == "Decal_Light_Flash"), None)
        
        # STATELESS-01: Identity, Stateless Mode & Template Path
        passed_01 = False
        details_01 = "Emitter Decal_Light_Flash not found"
        if stateless_emit:
            props = stateless_emit.get("stateless_emitter_properties", {})
            p_dict = props.get("properties", {})
            mode = stateless_emit.get("emitter_mode")
            cls_name = props.get("class")
            tmpl_path = stateless_emit.get("stateless_template_path")
            feature_mask = p_dict.get("AllowedFeatureMask")
            passed_01 = (
                mode == "Stateless" and
                cls_name == "NiagaraStatelessEmitter" and
                tmpl_path == "/Script/Niagara.Default__NiagaraStatelessEmitterDefault" and
                feature_mask == 3
            )
            details_01 = f"mode={mode}, class={cls_name}, template={tmpl_path}, feature_mask={feature_mask}"
            
        invariants.append({
            "id": "STATELESS-01",
            "desc": "Configuration Check: Stateless Emitter Identity, Class, Default Template & FeatureMask=3 (All)",
            "passed": passed_01,
            "details": details_01
        })
        
        # STATELESS-02: Analytical Lifecycle, 3-Tier Timing & Burst Spawning
        passed_02 = False
        details_02 = "Properties missing"
        if stateless_emit:
            p_dict = stateless_emit.get("stateless_emitter_properties", {}).get("properties", {})
            e_state = p_dict.get("EmitterState", {}).get("fields", {})
            loop_beh = e_state.get("LoopBehavior", {}).get("name")
            loop_dur_val = e_state.get("LoopDuration", {}).get("fields", {}).get("ChannelConstantsAndRanges", [0])[0]
            spawn_infos = p_dict.get("SpawnInfos", [])
            spawn_first = spawn_infos[0].get("fields", {}) if len(spawn_infos) > 0 else {}
            spawn_type = spawn_first.get("Type", {}).get("name")
            amount_min = spawn_first.get("Amount", {}).get("fields", {}).get("Min")
            amount_max = spawn_first.get("Amount", {}).get("fields", {}).get("Max")
            spawn_time = spawn_first.get("SpawnTime")
            
            # Particle Lifetime from Initialize Particle module
            init_mod = next((m for m in stateless_emit.get("stateless_modules", []) if m.get("name") == "Initialize Particle"), {})
            init_props = init_mod.get("recipe_properties", {}).get("properties", {})
            lifetime_val = init_props.get("LifetimeDistribution", {}).get("fields", {}).get("ChannelConstantsAndRanges", [0])[0]

            passed_02 = (
                loop_beh == "Once" and
                loop_dur_val == 7 and
                lifetime_val == 10 and
                len(spawn_infos) == 1 and
                spawn_type == "Burst" and
                amount_min == 1 and amount_max == 1 and
                spawn_time == 0
            )
            details_02 = f"loop_beh={loop_beh}, duration={loop_dur_val}s, particle_lifetime={lifetime_val}s, spawn_type={spawn_type}, burst_amount={amount_min}, spawn_time={spawn_time}"
            
        invariants.append({
            "id": "STATELESS-02",
            "desc": "Configuration Check: Analytical Lifecycle & Timing Parameters (Loop Duration 7.0s, Particle Lifetime 10.0s), Single Burst Spawn 1 Particle at t=0",
            "passed": passed_02,
            "details": details_02
        })
        
        # STATELESS-03: Multi-Renderer Co-location & SimTarget CPUSim Invariant
        passed_03 = False
        details_03 = "Renderers missing"
        if stateless_emit:
            p_dict = stateless_emit.get("stateless_emitter_properties", {}).get("properties", {})
            renderers = p_dict.get("RendererProperties", [])
            rend_classes = [r.get("class") for r in renderers]
            expected_rends = [
                "NiagaraDecalRendererProperties",
                "NiagaraLightRendererProperties",
                "NiagaraSpriteRendererProperties"
            ]
            sim_target = p_dict.get("ParticleDataSetCompiledData", {}).get("fields", {}).get("SimTarget", {}).get("name")
            passed_03 = (len(renderers) == 3 and rend_classes == expected_rends and sim_target == "CPUSim")
            details_03 = f"renderers={rend_classes}, sim_target={sim_target}"
            
        invariants.append({
            "id": "STATELESS-03",
            "desc": "Configuration Check: Multi-Renderer Co-location (Decal + Light + Sprite) & SimTarget=CPUSim (LightRenderer enforces CPUSim)",
            "passed": passed_03,
            "details": details_03
        })
        
        # STATELESS-04: Analytical Modules (25 Total, Exactly 6 Enabled) & Compiled Dataset Variables
        passed_04 = False
        details_04 = "Modules or dataset missing"
        if stateless_emit:
            p_dict = stateless_emit.get("stateless_emitter_properties", {}).get("properties", {})
            modules = p_dict.get("Modules", [])
            s_modules = stateless_emit.get("stateless_modules", [])
            enabled_modules = [m.get("name") for m in s_modules if m.get("enabled")]
            expected_enabled = [
                "Initialize Particle",
                "Solve Forces And Velocity",
                "Decal Attributes",
                "Dynamic Material Parameters",
                "Light Attributes",
                "Scale Sprite Size"
            ]
            dset_vars = p_dict.get("ParticleDataSetCompiledData", {}).get("fields", {}).get("Variables", [])
            var_names = [v.get("name") for v in dset_vars]
            required_vars = ["Position", "DecalOrientation", "DecalSize", "DecalFade", "UniqueID"]
            has_required_vars = all(rv in var_names for rv in required_vars)
            
            passed_04 = (
                len(modules) == 25 and
                len(s_modules) == 25 and
                set(enabled_modules) == set(expected_enabled) and
                len(enabled_modules) == 6 and
                has_required_vars
            )
            details_04 = f"total_modules={len(modules)}, enabled_count={len(enabled_modules)}, enabled_names={enabled_modules}, compiled_vars_count={len(var_names)}"
            
        invariants.append({
            "id": "STATELESS-04",
            "desc": "Configuration Check: 25 Stateless Modules (Exactly 6 Enabled, 19 Disabled) & Compiled Dataset Variables",
            "passed": passed_04,
            "details": details_04
        })
        
        return invariants
        
    # 1. Baseline Evaluation
    baseline_results = evaluate_stateless_invariants(sys_data)
    for inv in baseline_results:
        status = "PASS" if inv["passed"] else "FAIL"
        print(f"  [{status}] {inv['id']}: {inv['desc']} ({inv['details']})")
        assert inv["passed"], f"Baseline Stateless Invariant failed: {inv['id']}"

    # 2. Negative Control Mutations (in-memory)
    print("\n=== Running Stateless Negative Control Tests ===")
    
    # NEG-STATELESS-01: Mutate emitter_mode to Standard -> STATELESS-01 MUST FAIL
    mut_sys_01 = copy.deepcopy(sys_data)
    stateless_e01 = next(e for e in mut_sys_01["emitters"] if e.get("name") == "Decal_Light_Flash")
    stateless_e01["emitter_mode"] = "Standard"
    res_01 = evaluate_stateless_invariants(mut_sys_01)
    failed_01 = [r for r in res_01 if r["id"] == "STATELESS-01" and not r["passed"]]
    assert len(failed_01) == 1, "Negative test NEG-STATELESS-01 failed: emitter_mode mutation did not fail STATELESS-01"
    print("  [PASS] NEG-STATELESS-01: emitter_mode mutation (Stateless->Standard) triggered STATELESS-01 FAIL as expected.")

    # NEG-STATELESS-02: Mutate LoopDuration to 1.0 -> STATELESS-02 MUST FAIL
    mut_sys_02 = copy.deepcopy(sys_data)
    stateless_e02 = next(e for e in mut_sys_02["emitters"] if e.get("name") == "Decal_Light_Flash")
    p2 = stateless_e02["stateless_emitter_properties"]["properties"]["EmitterState"]["fields"]["LoopDuration"]["fields"]
    p2["ChannelConstantsAndRanges"] = [1.0]
    res_02 = evaluate_stateless_invariants(mut_sys_02)
    failed_02 = [r for r in res_02 if r["id"] == "STATELESS-02" and not r["passed"]]
    assert len(failed_02) == 1, "Negative test NEG-STATELESS-02 failed: LoopDuration mutation did not fail STATELESS-02"
    print("  [PASS] NEG-STATELESS-02: LoopDuration mutation (7.0->1.0) triggered STATELESS-02 FAIL as expected.")

    # NEG-STATELESS-03: Remove Decal renderer -> STATELESS-03 MUST FAIL
    mut_sys_03 = copy.deepcopy(sys_data)
    stateless_e03 = next(e for e in mut_sys_03["emitters"] if e.get("name") == "Decal_Light_Flash")
    stateless_e03["stateless_emitter_properties"]["properties"]["RendererProperties"].pop(0) # pop Decal
    res_03 = evaluate_stateless_invariants(mut_sys_03)
    failed_03 = [r for r in res_03 if r["id"] == "STATELESS-03" and not r["passed"]]
    assert len(failed_03) == 1, "Negative test NEG-STATELESS-03 failed: Renderer pop mutation did not fail STATELESS-03"
    print("  [PASS] NEG-STATELESS-03: Renderer mutation (removed Decal) triggered STATELESS-03 FAIL as expected.")

    # NEG-STATELESS-04: Remove DecalFade from compiled dataset -> STATELESS-04 MUST FAIL
    mut_sys_04 = copy.deepcopy(sys_data)
    stateless_e04 = next(e for e in mut_sys_04["emitters"] if e.get("name") == "Decal_Light_Flash")
    dset_vars = stateless_e04["stateless_emitter_properties"]["properties"]["ParticleDataSetCompiledData"]["fields"]["Variables"]
    stateless_e04["stateless_emitter_properties"]["properties"]["ParticleDataSetCompiledData"]["fields"]["Variables"] = [
        v for v in dset_vars if v.get("name") != "DecalFade"
    ]
    res_04 = evaluate_stateless_invariants(mut_sys_04)
    failed_04 = [r for r in res_04 if r["id"] == "STATELESS-04" and not r["passed"]]
    assert len(failed_04) == 1, "Negative test NEG-STATELESS-04 failed: DecalFade removal did not fail STATELESS-04"
    print("  [PASS] NEG-STATELESS-04: Dataset mutation (removed DecalFade) triggered STATELESS-04 FAIL as expected.")

    print("\nAll 4 Stateless Invariants PASS (Configuration Checks Only). All 4 Negative Controls PASS.")

def run_parameter_architecture_invariants():
    """
    Dedicated architectural invariant checks for Niagara Parameters Architecture in UE 5.8
    (Niagara Parameter Collections, Parameter Definitions, User Parameters)
    Target samples: NPC_NiagaraExamples, CoreParameters, NS_Explosion
    """
    print("\n=== Running Niagara Shared Parameters Architecture Invariants (NPC / NPD / User Params) ===")
    npc_path = os.path.join(RAW_DIR, "NPC_NiagaraExamples_Inspection.json")
    ref_path = os.path.join(RAW_DIR, "NPC_NiagaraExamples_Referencers.json")
    npd_path = os.path.join(RAW_DIR, "CoreParameters_NPD_Inspection.json")
    usr_path = os.path.join(RAW_DIR, "NS_Explosion_UserParameters.json")
    
    assert os.path.exists(npc_path), f"Missing raw dump: {npc_path}"
    assert os.path.exists(ref_path), f"Missing raw dump: {ref_path}"
    assert os.path.exists(npd_path), f"Missing raw dump: {npd_path}"
    assert os.path.exists(usr_path), f"Missing raw dump: {usr_path}"

    with open(npc_path, "r", encoding="utf-8") as f:
        npc_data = json.load(f)
    with open(ref_path, "r", encoding="utf-8") as f:
        ref_data = json.load(f)
    with open(npd_path, "r", encoding="utf-8") as f:
        npd_data = json.load(f)
    with open(usr_path, "r", encoding="utf-8") as f:
        usr_data = json.load(f)

    def evaluate_parameter_invariants(npc_d, ref_d, npd_d, usr_d):
        invariants = []

        # PARAM-01: NPC Identity, Namespace & MPC Link Contract
        passed_01 = False
        details_01 = "NPC data missing"
        if npc_d:
            kind = npc_d.get("kind")
            asset_path = npc_d.get("asset_path")
            cfg = npc_d.get("configuration", {})
            props = {p.get("name"): p for p in cfg.get("properties", [])}
            ns = props.get("Namespace", {}).get("value_text")
            mpc_link = props.get("SourceMaterialCollection", {}).get("object_path")
            params = props.get("Parameters", {}).get("elements", [])
            default_inst = props.get("DefaultInstance", {}).get("object", {})
            inst_props = {p.get("name"): p for p in default_inst.get("properties", [])}
            storage_text = inst_props.get("ParameterStorage", {}).get("value_text", "")
            
            # Extract ParameterData byte array and verify 32 bytes
            param_data_bytes = []
            if "ParameterData=(" in storage_text:
                raw_bytes_str = storage_text.split("ParameterData=(")[1].split(")")[0]
                if raw_bytes_str:
                    param_data_bytes = [b.strip() for b in raw_bytes_str.split(",") if b.strip()]

            passed_01 = (
                kind == "parameter_collection" and
                asset_path == "/Game/NiagaraExamples/NPC_NiagaraExamples.NPC_NiagaraExamples" and
                ns == "NPC_NiagaraExamples" and
                mpc_link == "/Game/NiagaraExamples/MPC_NiagaraExamples.MPC_NiagaraExamples" and
                len(params) == 6 and
                len(param_data_bytes) == 32 and
                "ParameterData=" in storage_text and
                "WindDirection" in storage_text
            )
            details_01 = f"kind={kind}, ns={ns}, mpc_link={mpc_link}, param_count={len(params)}, storage_bytes={len(param_data_bytes)}"

        invariants.append({
            "id": "PARAM-01",
            "desc": "Configuration Check: NPC Identity, Namespace=NPC_NiagaraExamples, Source MPC Link & 32-Byte Serialized Storage (6 parameters)",
            "passed": passed_01,
            "details": details_01
        })

        # PARAM-02: Package Dependency Closure Invariant (15 Systems)
        passed_02 = False
        details_02 = "Referencer data missing"
        if ref_d:
            pkg_name = ref_d.get("asset_package_name")
            total_refs = ref_d.get("total_matches", 0)
            referencers = ref_d.get("referencers", [])
            ref_pkgs = [r.get("package_name") for r in referencers]
            required_subsystems = [
                "/Game/NiagaraExamples/FX_Explosions/NS_Explosion",
                "/Game/NiagaraExamples/FX_Explosions/NS_Dirt_Explosion",
                "/Game/NiagaraExamples/FX_Misc/NS_Fire",
                "/Game/NiagaraExamples/FX_NDC/NS_NDC_Footsteps_Fire",
                "/Game/NiagaraExamples/FX_Smoke/NS_Chimney_Smoke"
            ]
            has_required = all(rs in ref_pkgs for rs in required_subsystems)
            passed_02 = (
                pkg_name == "/Game/NiagaraExamples/NPC_NiagaraExamples" and
                total_refs == 15 and
                len(referencers) == 15 and
                has_required
            )
            details_02 = f"pkg={pkg_name}, total_refs={total_refs}, required_subsystems_present={has_required}"

        invariants.append({
            "id": "PARAM-02",
            "desc": "Configuration Check: NPC Package Dependency Closure across 15 Referencing Niagara Systems",
            "passed": passed_02,
            "details": details_02
        })

        # PARAM-03: NPD CoreParameters Project Schema Invariant (17 Standard Variables)
        passed_03 = False
        details_03 = "NPD data missing"
        if npd_d:
            kind = npd_d.get("kind")
            asset_path = npd_d.get("asset_path")
            cfg = npd_d.get("configuration", {})
            class_path = cfg.get("class_path")
            props = {p.get("name"): p for p in cfg.get("properties", [])}
            script_vars = props.get("ScriptVariables", {}).get("elements", [])
            var_names = []
            for sv in script_vars:
                sv_props = {p.get("name"): p for p in sv.get("object", {}).get("properties", [])}
                var_val = sv_props.get("Variable", {}).get("value_text", "")
                if "Name=\"" in var_val:
                    name_extracted = var_val.split("Name=\"")[1].split("\"")[0]
                    var_names.append(name_extracted)

            required_core = ["Particles.Position", "Particles.Color", "Particles.Velocity", "Particles.NormalizedAge"]
            has_core = all(rc in var_names for rc in required_core)
            passed_03 = (
                kind == "parameter_definitions" and
                asset_path == "/Niagara/ParameterDefinitions/CoreParameters.CoreParameters" and
                class_path == "/Script/NiagaraEditor.NiagaraParameterDefinitions" and
                len(script_vars) == 17 and
                has_core
            )
            details_03 = f"kind={kind}, class={class_path}, total_vars={len(script_vars)}, core_vars_present={has_core}"

        invariants.append({
            "id": "PARAM-03",
            "desc": "Configuration Check: NPD CoreParameters Project-Level Schema (17 Variables in NiagaraEditor module)",
            "passed": passed_03,
            "details": details_03
        })

        # PARAM-04: User Parameters Per-Instance Interface Invariant (NS_Explosion)
        passed_04 = False
        details_04 = "User params missing"
        if usr_d:
            asset_path = usr_d.get("asset_path")
            total_params = usr_d.get("total_parameter_count", 0)
            params = usr_d.get("parameters", [])
            param_names = [p.get("name") for p in params]
            expected_names = ["User.Decal Material", "User.Dirt Color", "User.Smoke Color"]
            passed_04 = (
                asset_path == "/Game/NiagaraExamples/FX_Explosions/NS_Explosion.NS_Explosion" and
                total_params == 3 and
                param_names == expected_names
            )
            details_04 = f"asset={asset_path}, count={total_params}, names={param_names}"

        invariants.append({
            "id": "PARAM-04",
            "desc": "Configuration Check: User Parameters Interface (3 Parameters: Decal Material, Dirt Color, Smoke Color)",
            "passed": passed_04,
            "details": details_04
        })

        return invariants

    # 1. Baseline Evaluation
    baseline_results = evaluate_parameter_invariants(npc_data, ref_data, npd_data, usr_data)
    for inv in baseline_results:
        status = "PASS" if inv["passed"] else "FAIL"
        print(f"  [{status}] {inv['id']}: {inv['desc']} ({inv['details']})")
        assert inv["passed"], f"Baseline Parameter Invariant failed: {inv['id']}"

    # 2. Negative Control Mutations (in-memory)
    print("\n=== Running Parameter Architecture Negative Control Tests ===")
    
    # NEG-PARAM-01: Mutate NPC Namespace -> PARAM-01 MUST FAIL
    mut_npc_01 = copy.deepcopy(npc_data)
    for p in mut_npc_01["configuration"]["properties"]:
        if p.get("name") == "Namespace":
            p["value_text"] = "Mutated_Namespace"
    res_01 = evaluate_parameter_invariants(mut_npc_01, ref_data, npd_data, usr_data)
    failed_01 = [r for r in res_01 if r["id"] == "PARAM-01" and not r["passed"]]
    assert len(failed_01) == 1, "Negative test NEG-PARAM-01 failed: Namespace mutation did not fail PARAM-01"
    print("  [PASS] NEG-PARAM-01: Namespace mutation triggered PARAM-01 FAIL as expected.")

    # NEG-PARAM-02: Mutate total_matches to 5 -> PARAM-02 MUST FAIL
    mut_ref_02 = copy.deepcopy(ref_data)
    mut_ref_02["total_matches"] = 5
    res_02 = evaluate_parameter_invariants(npc_data, mut_ref_02, npd_data, usr_data)
    failed_02 = [r for r in res_02 if r["id"] == "PARAM-02" and not r["passed"]]
    assert len(failed_02) == 1, "Negative test NEG-PARAM-02 failed: total_matches mutation did not fail PARAM-02"
    print("  [PASS] NEG-PARAM-02: total_matches mutation (15->5) triggered PARAM-02 FAIL as expected.")

    # NEG-PARAM-03: Remove Particles.Position -> PARAM-03 MUST FAIL
    mut_npd_03 = copy.deepcopy(npd_data)
    for p in mut_npd_03["configuration"]["properties"]:
        if p.get("name") == "ScriptVariables":
            p["elements"] = [el for el in p["elements"] if "NiagaraScriptVariable_9" not in el.get("value_text", "")]
    res_03 = evaluate_parameter_invariants(npc_data, ref_data, mut_npd_03, usr_data)
    failed_03 = [r for r in res_03 if r["id"] == "PARAM-03" and not r["passed"]]
    assert len(failed_03) == 1, "Negative test NEG-PARAM-03 failed: Particles.Position removal did not fail PARAM-03"
    print("  [PASS] NEG-PARAM-03: Particles.Position removal triggered PARAM-03 FAIL as expected.")

    # NEG-PARAM-04: Remove User.Dirt Color -> PARAM-04 MUST FAIL
    mut_usr_04 = copy.deepcopy(usr_data)
    mut_usr_04["parameters"] = [p for p in mut_usr_04["parameters"] if p.get("name") != "User.Dirt Color"]
    mut_usr_04["total_parameter_count"] = len(mut_usr_04["parameters"])
    res_04 = evaluate_parameter_invariants(npc_data, ref_data, npd_data, mut_usr_04)
    failed_04 = [r for r in res_04 if r["id"] == "PARAM-04" and not r["passed"]]
    assert len(failed_04) == 1, "Negative test NEG-PARAM-04 failed: User.Dirt Color removal did not fail PARAM-04"
    print("  [PASS] NEG-PARAM-04: User.Dirt Color removal triggered PARAM-04 FAIL as expected.")

    print("\nAll 4 Parameter Architecture Invariants PASS (Configuration Checks Only). All 4 Negative Controls PASS.")

if __name__ == "__main__":
    force = "--collect" in sys.argv
    ensure_raw_dumps(force_collect=force)
    audit_graph_semantics.run_audit()
    run_ndc_invariants()
    run_stage_configuration_invariants()
    run_scalability_invariants()
    run_stateless_invariants()
    run_parameter_architecture_invariants()
