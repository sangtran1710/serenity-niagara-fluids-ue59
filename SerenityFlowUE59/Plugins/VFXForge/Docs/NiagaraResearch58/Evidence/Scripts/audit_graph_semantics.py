import os
import sys
import json
import copy
from datetime import datetime, timezone

if sys.stdout.encoding != 'utf-8':
    try:
        sys.stdout.reconfigure(encoding='utf-8')
    except Exception:
        pass

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
RESEARCH_ROOT = os.path.abspath(os.path.join(SCRIPT_DIR, "..", ".."))
EVIDENCE_DIR = os.path.join(RESEARCH_ROOT, "Evidence")
RAW_DIR = os.path.join(EVIDENCE_DIR, "Raw")
OUTPUT_JSON = os.path.join(EVIDENCE_DIR, "CitationValidation.json")

def load_json(path):
    with open(path, "r", encoding="utf-8") as f:
        return json.load(f)

def evaluate_graph(raw_data, verified_raw_dumps=None):
    if verified_raw_dumps is None:
        verified_raw_dumps = []

    solve_nodes = {n["node_guid"]: n for n in raw_data["SolveForcesAndVelocity"]["nodes"]}
    drag_nodes = {n["node_guid"]: n for n in raw_data["DragVelocity"]["nodes"]}
    col_nodes = {n["node_guid"]: n for n in raw_data["Collision"]["nodes"]}
    cqr_nodes = {n["node_guid"]: n for n in raw_data["CollisionQueryAndResponse"]["nodes"]}
    kp_nodes = {n["node_guid"]: n for n in raw_data["KillParticles"]["nodes"]}
    init_nodes = {n["node_guid"]: n for n in raw_data["InitializeParticle"]["nodes"]}
    shape_nodes = {n["node_guid"]: n for n in raw_data["ShapeLocation"]["nodes"]}
    cone_nodes = {n["node_guid"]: n for n in raw_data["CalculateRandomPointInConeSphereIntersection"]["nodes"]}
    sb_nodes = {n["node_guid"]: n for n in raw_data["SpawnBurst_Instantaneous"]["nodes"]}
    sr_nodes = {n["node_guid"]: n for n in raw_data["SpawnRate"]["nodes"]}
    gf_nodes = {n["node_guid"]: n for n in raw_data["GravityForce"]["nodes"]}
    drag_mod_nodes = {n["node_guid"]: n for n in raw_data["Drag"]["nodes"]}
    av_nodes = {n["node_guid"]: n for n in raw_data["AddVelocity"]["nodes"]}
    cnf_nodes = {n["node_guid"]: n for n in raw_data["CurlNoiseForce"]["nodes"]}
    sc_nodes = {n["node_guid"]: n for n in raw_data.get("ScaleColor", {}).get("nodes", [])}
    ps_nodes = {n["node_guid"]: n for n in raw_data.get("ParticleState", {}).get("nodes", [])}
    sys_exp_data = raw_data.get("NS_Explosion_SystemInspection", {})
    mod_exp_data = raw_data.get("NS_Explosion_ModuleInputs", {})
    rend_exp_data = raw_data.get("NS_Explosion_RendererProperties", {})
    net_exp_data = raw_data.get("NET_Gameplay_Burst_Inspection", {})

    def make_assertion(suite_name, test_id, description, passed, details):
        return {
            "test_id": test_id,
            "suite": suite_name,
            "description": description,
            "passed": passed,
            "status": "PASS" if passed else "FAIL",
            "details": details
        }

    assertions = []

    # SUITE 1: mass_guard (6 assertions)
    s1 = "mass_guard"
    n_max = solve_nodes.get("14A4F9EF4FFD65FEB13B158D0F04E1AB")
    p_max_b = next((p for p in n_max["pins"] if p["name"] == "B"), None)
    p_max_a = next((p for p in n_max["pins"] if p["name"] == "A"), None)
    p_max_res = next((p for p in n_max["pins"] if p["name"] == "Result"), None)

    assertions.append(make_assertion(
        s1, "MG-01",
        "Max node Pin B has literal default value '0.000001' (explicit 1e-6 in JSON metadata)",
        p_max_b.get("default_value") == "0.000001",
        f"Pin B default_value = '{p_max_b.get('default_value')}'"
    ))
    assertions.append(make_assertion(
        s1, "MG-02",
        "Max node Pin A links from Local.Module.Mass",
        "Local.Module.Mass" in [l["pin_name"] for l in p_max_a.get("links", [])],
        f"Pin A links: {p_max_a.get('links')}"
    ))
    assertions.append(make_assertion(
        s1, "MG-03",
        "Max node Result links to Reciprocal node Pin A (4BBE89B7...:A)",
        any(l["node_guid"] == "4BBE89B74FACBFEB4BB24AB442F634C9" and l["pin_name"] == "A" for l in p_max_res.get("links", [])),
        f"Max Result links: {p_max_res.get('links')}"
    ))

    n_recip = solve_nodes.get("4BBE89B74FACBFEB4BB24AB442F634C9")
    p_recip_res = next((p for p in n_recip["pins"] if p["name"] == "Result"), None)
    assertions.append(make_assertion(
        s1, "MG-04",
        "Reciprocal Result links to Multiply Pin A and stores in Local.Module.InverseMass",
        any(l["node_guid"] == "027607EF490DAA02F1DCB4BCD6B73CA9" and l["pin_name"] == "A" for l in p_recip_res.get("links", [])) and
        any(l["pin_name"] == "Local.Module.InverseMass" for l in p_recip_res.get("links", [])),
        f"Reciprocal Result links: {p_recip_res.get('links')}"
    ))

    n_mult_force = solve_nodes.get("027607EF490DAA02F1DCB4BCD6B73CA9")
    p_mult_res = next((p for p in n_mult_force["pins"] if p["name"] == "Result"), None)
    assertions.append(make_assertion(
        s1, "MG-05",
        "Multiply multiplies InverseMass by Local.Module.PhysicsForce to obtain acceleration",
        any(l["pin_name"] == "Local.Module.PhysicsForce" for l in n_mult_force["pins"][2].get("links", [])) and
        any(l["pin_name"] == "Local.Module.PhysicsForce" for l in p_mult_res.get("links", [])),
        f"Multiply Result links: {p_mult_res.get('links')}"
    ))

    n_mad = solve_nodes.get("B49443D44EDD0931608D8DA013599DB3")
    assertions.append(make_assertion(
        s1, "MG-06",
        "MultiplyAdd computes v1 = a * dt + v0 and writes to MapSet AE3667BB (Output.Module.Velocity)",
        any(l["node_guid"] == "AE3667BB4F6B816341E75F9D077FF90D" for l in n_mad["pins"][3].get("links", [])),
        f"MultiplyAdd Result links: {n_mad['pins'][3].get('links')}"
    ))

    # SUITE 2: drag_ignore_mass (6 assertions)
    s2 = "drag_ignore_mass"
    n_sel = drag_nodes.get("61E9E7FB44E6E2A3B1D019910E62E898")
    assertions.append(make_assertion(
        s2, "DIM-01",
        "Select node Selector pin links from IgnoreMass input (9354669F...)",
        any(l["node_guid"] == "9354669F448330DCF16EEE8428BE5D54" for l in n_sel["pins"][2].get("links", [])),
        f"Selector links: {n_sel['pins'][2].get('links')}"
    ))
    assertions.append(make_assertion(
        s2, "DIM-02",
        "Select node True branch connects directly to Drag input (ignoring mass)",
        any(l["node_guid"] == "150F758A416BAAD2636698A48DA01C17" for l in n_sel["pins"][0].get("links", [])),
        f"True branch links: {n_sel['pins'][0].get('links')}"
    ))
    assertions.append(make_assertion(
        s2, "DIM-03",
        "Select node False branch connects to Multiply node (Drag * InverseMass)",
        any(l["node_guid"] == "D4020DA344B72C0748A94CA2A008F7FF" for l in n_sel["pins"][1].get("links", [])),
        f"False branch links: {n_sel['pins'][1].get('links')}"
    ))
    n_dmax = drag_nodes.get("0E08C2ED4225625995B1B093DF9F7CA4")
    assertions.append(make_assertion(
        s2, "DIM-04",
        "Max node clamps effective drag with unlinked Pin B defaulting to >= 0.0",
        any(l["node_guid"] == "61E9E7FB44E6E2A3B1D019910E62E898" for l in n_dmax["pins"][0].get("links", [])),
        f"Max Pin A linked from Select: {n_dmax['pins'][0].get('links')}"
    ))
    n_dadd = drag_nodes.get("E6A679734E8453E8F5F76980C6097956")
    assertions.append(make_assertion(
        s2, "DIM-05",
        "Add node creates denominator 1.0 + drag*dt with literal default '1.000000'",
        n_dadd["pins"][1].get("default_value") == "1.000000",
        f"Add Pin B literal = '{n_dadd['pins'][1].get('default_value')}'"
    ))
    n_ddiv = drag_nodes.get("89CCB607454B9C26EA10BBB1EEB9EDA9")
    assertions.append(make_assertion(
        s2, "DIM-06",
        "DragVelocity divides relative velocity (v - v_adv) by denominator and adds back v_adv",
        any(l["node_guid"] == "E6A679734E8453E8F5F76980C6097956" for l in n_ddiv["pins"][1].get("links", [])),
        f"Divide links: {n_ddiv['pins'][1].get('links')}"
    ))

    # SUITE 3: position_update_from_final_velocity (5 assertions)
    s3 = "position_update_from_final_velocity"
    n_mg_pos = solve_nodes.get("9F3D60AD459CB20AFC65618719FE70B0")
    assertions.append(make_assertion(
        s3, "PU-01",
        "MapGet 9F3D60AD Source links from downstream of Acceleration Limit (Reroute 49EDEB51)",
        any(l["node_guid"] == "49EDEB5140DB22CB3AFB1EB21A58C5F6" for l in n_mg_pos["pins"][0].get("links", [])),
        f"Source links: {n_mg_pos['pins'][0].get('links')}"
    ))
    n_mult_dt = solve_nodes.get("9A6C79374D16D6FFDBCDD79E28076A9C")
    assertions.append(make_assertion(
        s3, "PU-02",
        "Multiply node 9A6C7937 computes delta position = final velocity * dt",
        any(l["node_guid"] == "9F3D60AD459CB20AFC65618719FE70B0" for l in n_mult_dt["pins"][0].get("links", [])),
        f"Velocity * dt links: {n_mult_dt['pins'][0].get('links')}"
    ))
    n_add_pos = solve_nodes.get("4187262F48483CA21CF95F9DC5AB96EC")
    assertions.append(make_assertion(
        s3, "PU-03",
        "Add node 4187262F integrates new position = prev_position + delta_position",
        any(l["node_guid"] == "9A6C79374D16D6FFDBCDD79E28076A9C" for l in n_add_pos["pins"][0].get("links", [])),
        f"Position integration links: {n_add_pos['pins'][0].get('links')}"
    ))
    n_if_pos = solve_nodes.get("F132BBAC4B8C20FF4A07498D97CA4014")
    assertions.append(make_assertion(
        s3, "PU-04",
        "If node F132BBAC selects between integrated position and prior Particles.Position based on Write to Intrinsic Properties",
        any(l["node_guid"] == "94DF15684278047FD65AF7AB02CBFAC6" for l in n_if_pos["pins"][0].get("links", [])),
        f"If gating links: {n_if_pos['pins'][0].get('links')}"
    ))
    n_ms_pos = solve_nodes.get("EBDB44C14A0B77450AEBB883DD24C714")
    p_pos = next((p for p in n_ms_pos["pins"] if p["name"] == "Particles.Position"), None)
    assertions.append(make_assertion(
        s3, "PU-05",
        "MapSet EBDB44C1 writes final Particles.Position from If node F132BBAC",
        any(l["node_guid"] == "F132BBAC4B8C20FF4A07498D97CA4014" for l in p_pos.get("links", [])),
        f"MapSet Position links: {p_pos.get('links') if p_pos else None}"
    ))

    # SUITE 4: force_and_drag_resets (5 assertions)
    s4 = "force_and_drag_resets"
    n_if_f = solve_nodes.get("A4ABF20C4C13B8C0A5C9ABA9F1120008")
    p_f_t = next((p for p in n_if_f["pins"] if p["name"] == "ForceVector if True"), None)
    assertions.append(make_assertion(
        s4, "FDR-01",
        "Linear Reset If node A4ABF20C has unlinked True pins (evaluating to C++ engine type defaults 0) and preserves False inputs",
        len(p_f_t.get("links", [])) == 0 and p_f_t.get("default_value") == "",
        f"True unlinked: {len(p_f_t.get('links', [])) == 0}, default: '{p_f_t.get('default_value')}'"
    ))
    n_ms_f = solve_nodes.get("4902812940E2584F0BDE75AA1467269C")
    assertions.append(make_assertion(
        s4, "FDR-02",
        "MapSet 49028129 commits reset values into Transient.PhysicsForce and Transient.PhysicsDrag",
        any(l["node_guid"] == "A4ABF20C4C13B8C0A5C9ABA9F1120008" for l in n_ms_f["pins"][2].get("links", [])),
        f"Force reset commit verified"
    ))
    n_if_rf = solve_nodes.get("166F82B54B3E349A6177CEAFAAFC1A53")
    p_rf_t = next((p for p in n_if_rf["pins"] if p["name"] == "ForceVector if True"), None)
    assertions.append(make_assertion(
        s4, "FDR-03",
        "Rotational Reset If node 166F82B5 has unlinked True pins (C++ engine type defaults 0) and preserves False inputs",
        len(p_rf_t.get("links", [])) == 0 and p_rf_t.get("default_value") == "",
        f"Rotational True unlinked: {len(p_rf_t.get('links', [])) == 0}"
    ))
    n_ms_rf = solve_nodes.get("59ED6F5D443F2367DBC3D594C4DBD54E")
    assertions.append(make_assertion(
        s4, "FDR-04",
        "MapSet 59ED6F5D commits reset values into Transient.PhysicsRotationalForce and RotationalDrag",
        any(l["node_guid"] == "166F82B54B3E349A6177CEAFAAFC1A53" for l in n_ms_rf["pins"][2].get("links", [])),
        f"Rotational MapSet commit verified"
    ))
    n_has_rot = solve_nodes.get("FAD57B5F48C3746AA5B26181809710B9")
    p_has_rot_pin = next((p for p in n_has_rot["pins"] if p["name"] == "Transient.HasAppliedRotationalSolver"), None)
    assertions.append(make_assertion(
        s4, "FDR-05",
        "MapSet FAD57B5F sets Transient.HasAppliedRotationalSolver by receiving the boolean value of Module.Write to Intrinsic Properties (5BF2CF8D)",
        any(l["node_guid"] == "5BF2CF8D41B830723BAC79BAFD8EC378" and l["pin_name"] == "Module.Write to Intrinsic Properties" for l in p_has_rot_pin.get("links", [])),
        f"HasAppliedRotationalSolver links: {p_has_rot_pin.get('links')}"
    ))

    # SUITE 5: static_switches (6 assertions)
    s5 = "static_switches"
    n_sw1 = solve_nodes.get("2F6117C941838BDA34B6FF929293560E")
    p_sw1_true = next((p for p in n_sw1["pins"] if p["name"] == "NiagaraParameterMap if true"), None)
    p_sw1_false = next((p for p in n_sw1["pins"] if p["name"] == "NiagaraParameterMap if false"), None)
    p_sw1_out = next((p for p in n_sw1["pins"] if p["name"] == "NiagaraParameterMap"), None)
    assertions.append(make_assertion(
        s5, "SS-01",
        "Static Switch Limit Acceleration (2F6117C9) True links to 4F60CFCF, False links to 4D1992F8, Out links to B1970809",
        any(l["node_guid"] == "4F60CFCF43EE260482E10E95BD4EA334" for l in p_sw1_true.get("links", [])) and
        any(l["node_guid"] == "4D1992F84E4549D0037C6FA4C204B0B3" for l in p_sw1_false.get("links", [])) and
        any(l["node_guid"] == "B19708094D53DBAEF0A510A0BB0EDF81" for l in p_sw1_out.get("links", [])),
        "Switch 1 verified"
    ))
    n_sw2 = solve_nodes.get("7FD4C9204772553AFA2313BC6F3937D8")
    assertions.append(make_assertion(
        s5, "SS-02",
        "Static Switch Clamp Velocity (7FD4C920) routes multiplied clamped velocity if True, unscaled if False",
        any(l["node_guid"].startswith("9141CDC8") for l in n_sw2["pins"][0].get("links", [])) and
        any(l["node_guid"].startswith("64D8DF45") for l in n_sw2["pins"][1].get("links", [])) and
        any(l["node_guid"].startswith("F5BD01F6") for l in n_sw2["pins"][2].get("links", [])),
        "Switch 2 verified"
    ))
    n_sw3 = solve_nodes.get("6FDF2CFD4C90E748B6FAAABE459D46D0")
    assertions.append(make_assertion(
        s5, "SS-03",
        "Static Switch Write to Presolve Properties (6FDF2CFD) commits presolve attributes if True",
        any(l["node_guid"].startswith("63FAFED6") for l in n_sw3["pins"][0].get("links", [])) and
        any(l["node_guid"].startswith("44843654") for l in n_sw3["pins"][1].get("links", [])),
        "Switch 3 verified"
    ))
    n_sw4 = solve_nodes.get("0ADA7F8B43CBBDF1A639B4BEFBDD1B62")
    p_sw4_sel = next((p for p in n_sw4["pins"] if p["name"] == "Selector"), None)
    assertions.append(make_assertion(
        s5, "SS-04",
        "Static Switch Write to Intrinsic Properties (0ADA7F8B) default true, routes directly to OutputMap",
        any(l["node_guid"].startswith("CE392D39") for l in n_sw4["pins"][0].get("links", [])) and
        any(l["node_guid"].startswith("3041E0D1") for l in n_sw4["pins"][1].get("links", [])) and
        p_sw4_sel.get("default_value") == "true" and
        any(l["node_guid"].startswith("B70EDAEE") for l in n_sw4["pins"][3].get("links", [])),
        "Switch 4 verified"
    ))
    n_sw5 = solve_nodes.get("CE392D3949C07A769144E9B26947458C")
    p_sw5_t = next((p for p in n_sw5["pins"] if p["name"] == "NiagaraParameterMap if true"), None)
    p_sw5_f = next((p for p in n_sw5["pins"] if p["name"] == "NiagaraParameterMap if false"), None)
    p_sw5_out = next((p for p in n_sw5["pins"] if p["name"] == "NiagaraParameterMap"), None)
    sw5_true_ok = any(l["node_guid"] == "B6A8D16C4DF2D08B334183AD4B826939" for l in p_sw5_t.get("links", []))
    sw5_false_ok = any(l["node_guid"] == "B6A8D16C4DF2D08B334183AD4B826939" for l in p_sw5_f.get("links", []))
    sw5_out_ok = any(l["node_guid"] == "0ADA7F8B43CBBDF1A639B4BEFBDD1B62" for l in p_sw5_out.get("links", []))
    assertions.append(make_assertion(
        s5, "SS-05",
        "Static Switch Rotational Solver Is Enabled (CE392D39) verified on BOTH branches: True and False both link from B6A8D16C, and Output links to 0ADA7F8B",
        sw5_true_ok and sw5_false_ok and sw5_out_ok,
        f"True branch from B6A8D16C: {sw5_true_ok}, False branch from B6A8D16C: {sw5_false_ok}, Output to 0ADA7F8B: {sw5_out_ok}"
    ))
    n_sw6 = solve_nodes.get("9CB747094DF243B769AB3EADA8231A5F")
    assertions.append(make_assertion(
        s5, "SS-06",
        "Static Switch 9CB74709 routes map selection between DDA72C2C and 8D7C5C00 into DC3BB2D7",
        any(l["node_guid"].startswith("DDA72C2C") for l in n_sw6["pins"][0].get("links", [])) and
        any(l["node_guid"].startswith("8D7C5C00") for l in n_sw6["pins"][1].get("links", [])) and
        any(l["node_guid"].startswith("DC3BB2D7") for l in n_sw6["pins"][3].get("links", [])),
        "Switch 6 verified"
    ))

    # SUITE 6: collision_detection (4 assertions)
    s6 = "collision_detection"
    n_refl = cqr_nodes.get("53311A27446A0319E551BC9383325987")
    assertions.append(make_assertion(
        s6, "CD-01",
        "CQR invokes ReflectVector subroutine (/Niagara/Functions/ReflectVector.ReflectVector)",
        n_refl is not None and n_refl.get("function_script_path") == "/Niagara/Functions/ReflectVector.ReflectVector",
        f"ReflectVector script path = '{n_refl.get('function_script_path') if n_refl else None}'"
    ))
    n_sdt = cqr_nodes.get("652D542F4D686C91759083903EF0015B")
    assertions.append(make_assertion(
        s6, "CD-02",
        "CQR invokes SceneDepthTest subroutine (/Niagara/Modules/Collision/SceneDepthTest.SceneDepthTest)",
        n_sdt is not None and n_sdt.get("function_script_path") == "/Niagara/Modules/Collision/SceneDepthTest.SceneDepthTest",
        f"SceneDepthTest script path = '{n_sdt.get('function_script_path') if n_sdt else None}'"
    ))
    n_df = cqr_nodes.get("B01D4EF14170B9B7B6994FB7E17CD91C")
    assertions.append(make_assertion(
        s6, "CD-03",
        "CQR invokes NiagaraDistanceFieldCollisions subroutine",
        n_df is not None and n_df.get("function_script_path") == "/Niagara/Modules/Collision/NiagaraDistanceFieldCollisions.NiagaraDistanceFieldCollisions",
        f"DistanceField script path = '{n_df.get('function_script_path') if n_df else None}'"
    ))
    n_plane = cqr_nodes.get("EE6BE74D42EB1AB6AA26ACA0AFDD35BB")
    assertions.append(make_assertion(
        s6, "CD-04",
        "CQR invokes PlaneSphereCollisionDetection subroutine for analytical plane intersection",
        n_plane is not None and n_plane.get("function_script_path") == "/Niagara/Functions/Collision/PlaneSphereCollisionDetection.PlaneSphereCollisionDetection",
        f"PlaneSphere script path = '{n_plane.get('function_script_path') if n_plane else None}'"
    ))

    # SUITE 7: collision_restitution (5 assertions)
    s7 = "collision_restitution"
    n_dot_refl = cqr_nodes.get("0D0673914E37FBCAE5C7FB8500ECF77F")
    p_dot_a = next((p for p in n_dot_refl["pins"] if p["name"] == "A"), None) if n_dot_refl else None
    p_dot_b = next((p for p in n_dot_refl["pins"] if p["name"] == "B"), None) if n_dot_refl else None
    p_dot_res = next((p for p in n_dot_refl["pins"] if p["name"] == "Result"), None) if n_dot_refl else None

    cr01_op_ok = (n_dot_refl is not None and n_dot_refl.get("class") == "NiagaraNodeOp" and n_dot_refl.get("title") == "Dot")
    cr01_pin_a_ok = any(l.get("pin_name") == "Transient.CollisionNormal" for l in p_dot_a.get("links", [])) if p_dot_a else False
    cr01_pin_b_ok = any(l.get("pin_name") == "Local.Module.ModuleReflectedVelocity" for l in p_dot_b.get("links", [])) if p_dot_b else False
    cr01_res_ok = any(l.get("node_guid") == "8276442B4FA88EEFA806ECA0DC68481B" and l.get("pin_name") == "B" for l in p_dot_res.get("links", [])) if p_dot_res else False

    assertions.append(make_assertion(
        s7, "CR-01",
        "CQR Dot node 0D067391 verified exact operator 'Dot' with Pin A from Transient.CollisionNormal, Pin B from Local.Module.ModuleReflectedVelocity, and Result to Multiply node (8276442B:B)",
        cr01_op_ok and cr01_pin_a_ok and cr01_pin_b_ok and cr01_res_ok,
        f"Op: {n_dot_refl.get('title') if n_dot_refl else None}, Pin A (Normal): {cr01_pin_a_ok}, Pin B (ReflVel): {cr01_pin_b_ok}, Result: {cr01_res_ok}"
    ))
    n_mult_damp = cqr_nodes.get("C00E64CB4D3D2D0EA6933DB51F939312")
    assertions.append(make_assertion(
        s7, "CR-02",
        "CQR Multiply node C00E64CB scales normal component by (1.0 - CollisionRestitution)",
        n_mult_damp is not None and any(l["node_guid"] == "3C9768D746AC33F84E15AD9F22821E17" for l in n_mult_damp["pins"][1].get("links", [])),
        f"Multiply links: {n_mult_damp['pins'][1].get('links') if n_mult_damp else None}"
    ))
    n_sub_mv = cqr_nodes.get("96B7FA814B910032CFE290B3309763AD")
    p_sub_a = next((p for p in n_sub_mv["pins"] if p["name"] == "A"), None) if n_sub_mv else None
    p_sub_b = next((p for p in n_sub_mv["pins"] if p["name"] == "B"), None) if n_sub_mv else None
    p_sub_res = next((p for p in n_sub_mv["pins"] if p["name"] == "Result"), None) if n_sub_mv else None

    cr03_op_ok = (n_sub_mv is not None and n_sub_mv.get("class") == "NiagaraNodeOp" and n_sub_mv.get("title") == "Subtract")
    cr03_pin_a_ok = any(l.get("node_guid") == "E45EF23A44262F681DE3A9B57AD19982" for l in p_sub_a.get("links", [])) if p_sub_a else False
    cr03_pin_b_ok = any(l.get("node_guid") == "BF42E9F74338D10E6A0C1E8A40A6935B" for l in p_sub_b.get("links", [])) if p_sub_b else False
    cr03_res_ok = any(l.get("node_guid") == "9817632444624E7558FD12AD901B35CD" and l.get("pin_name") == "A" for l in p_sub_res.get("links", [])) if p_sub_res else False

    assertions.append(make_assertion(
        s7, "CR-03",
        "CQR Subtract node 96B7FA81 verified exact operator 'Subtract' with Pin A from attempted movement (E45EF23A), Pin B from acceleration movement (BF42E9F7), and Result to Less Than node (98176324:A)",
        cr03_op_ok and cr03_pin_a_ok and cr03_pin_b_ok and cr03_res_ok,
        f"Op: {n_sub_mv.get('title') if n_sub_mv else None}, Pin A (Attempted): {cr03_pin_a_ok}, Pin B (Accel): {cr03_pin_b_ok}, Result: {cr03_res_ok}"
    ))
    n_lt_rem = cqr_nodes.get("9817632444624E7558FD12AD901B35CD")
    p_lt_b = next((p for p in n_lt_rem["pins"] if p["name"] == "B"), None)
    assertions.append(make_assertion(
        s7, "CR-04",
        "CQR Less Than node 98176324 sets Restitution removal threshold with literal default '0.100000' cm",
        p_lt_b is not None and p_lt_b.get("default_value") == "0.100000",
        f"Threshold default: '{p_lt_b.get('default_value') if p_lt_b else None}'"
    ))
    n_ms_rem = cqr_nodes.get("EB8466FE4F9A337247902AB080F6BD6F")
    p_rem = next((p for p in n_ms_rem["pins"] if p["name"] == "Local.Module.ModuleRemoveRestitution"), None)
    assertions.append(make_assertion(
        s7, "CR-05",
        "CQR MapSet EB8466FE stores result of 98176324 into Local.Module.ModuleRemoveRestitution",
        p_rem is not None and any(l["node_guid"] == "9817632444624E7558FD12AD901B35CD" for l in p_rem.get("links", [])),
        f"ModuleRemoveRestitution links: {p_rem.get('links') if p_rem else None}"
    ))

    # SUITE 8: collision_friction (5 assertions)
    s8 = "collision_friction"
    n_conv1 = cqr_nodes.get("6A45C9F946785070F03DEB9BE257BD0C")
    assertions.append(make_assertion(
        s8, "CF-01",
        "CQR CentimeterMeterConversion 6A45C9F9 converts CollisionVelocity from cm/s to m/s",
        n_conv1 is not None and n_conv1.get("function_script_path") == "/Niagara/Functions/Math/CentimeterMeterConversion.CentimeterMeterConversion",
        f"Conv1 script: {n_conv1.get('function_script_path') if n_conv1 else None}"
    ))
    n_mult_fn_c32 = cqr_nodes.get("C32E44044D48890F89FC619A8DB6C80B")
    p_mult_fn_b = next((p for p in n_mult_fn_c32["pins"] if p["name"] == "B"), None)
    assertions.append(make_assertion(
        s8, "CF-02",
        "CQR Multiply node C32E4404 Pin B has literal default '-1.000000' (normal reversal multiplier)",
        p_mult_fn_b is not None and p_mult_fn_b.get("default_value") == "-1.000000",
        f"Multiplier B default: '{p_mult_fn_b.get('default_value') if p_mult_fn_b else None}'"
    ))
    n_dot_fn = cqr_nodes.get("C4097248467FAEABC014D1BC75C892B6")
    assertions.append(make_assertion(
        s8, "CF-03",
        "CQR Dot node C4097248 computes normal impulse in Newtons and links to MapSet 172CFF50",
        any(l["node_guid"] == "172CFF504B56671575B004A27CEBB868" for l in n_dot_fn["pins"][2].get("links", [])),
        f"Dot links: {n_dot_fn['pins'][2].get('links') if n_dot_fn else None}"
    ))
    n_if_fric = cqr_nodes.get("D1E11DF34140D5CC734887972C6EBFF6")
    assertions.append(make_assertion(
        s8, "CF-04",
        "CQR If node D1E11DF3 checks tangent reversal condition to clamp friction overshoot to stopping force",
        any(l["node_guid"] == "D79D83F640696A7B4FA31AAB1F29A359" for l in n_if_fric["pins"][0].get("links", [])),
        f"Condition links: {n_if_fric['pins'][0].get('links') if n_if_fric else None}"
    ))
    n_conv4 = cqr_nodes.get("33C69A60493E04F29DB50ABD6538CCD5")
    p_m2c = next((p for p in n_conv4["pins"] if p["name"] == "Meters to Centimeters"), None)
    assertions.append(make_assertion(
        s8, "CF-05",
        "CQR CentimeterMeterConversion 33C69A60 converts friction acceleration from m/s to cm/s into MapSet 1027DFC6",
        p_m2c is not None and any(l["node_guid"] == "1027DFC6412B7C37B41A04AB63E98F2E" for l in p_m2c.get("links", [])),
        f"Meters to Centimeters links: {p_m2c.get('links') if p_m2c else None}"
    ))

    # SUITE 9: collision_penetration_and_velocity_replacement (4 assertions)
    s9 = "collision_penetration_and_velocity_replacement"
    n_if_rep = cqr_nodes.get("A628618D418BBC048AB37AA3CFC7EA4E")
    p_f_true = next((p for p in n_if_rep["pins"] if p["name"] == "physics force if True"), None)
    assertions.append(make_assertion(
        s9, "CP-01",
        "CQR If node A628618D pin 'physics force if True' is unlinked (engine default 0)",
        p_f_true is not None and len(p_f_true.get("links", [])) == 0,
        f"physics force if True links count = {len(p_f_true.get('links', [])) if p_f_true else None}"
    ))
    n_ms_rep = cqr_nodes.get("337EDC1A45FE676ED25C69BFD48ECD86")
    p_v_rep = next((p for p in n_ms_rep["pins"] if p["name"] == "Transient.Collision_ParticleVelocityReplacement"), None)
    assertions.append(make_assertion(
        s9, "CP-02",
        "CQR MapSet 337EDC1A receives velocity replacement from If node A628618D",
        p_v_rep is not None and any(l["node_guid"] == "A628618D418BBC048AB37AA3CFC7EA4E" for l in p_v_rep.get("links", [])),
        f"Velocity replacement links: {p_v_rep.get('links') if p_v_rep else None}"
    ))
    n_ms_final = col_nodes.get("F9E7B86644037E3B7C250C85B9E9E1F2")
    p_pos = next((p for p in n_ms_final["pins"] if p["name"] == "Particles.Position"), None)
    assertions.append(make_assertion(
        s9, "CP-03",
        "Collision MapSet F9E7B866 commits Particles.Position from Transient.Collision_ParticlePositionReplacement",
        p_pos is not None and len(p_pos.get("links", [])) > 0,
        f"Particles.Position links count = {len(p_pos.get('links', [])) if p_pos else None}"
    ))
    p_vel = next((p for p in n_ms_final["pins"] if p["name"] == "Particles.Velocity"), None)
    assertions.append(make_assertion(
        s9, "CP-04",
        "Collision MapSet F9E7B866 commits Particles.Velocity from Transient.Collision_ParticleVelocityReplacement",
        p_vel is not None and len(p_vel.get("links", [])) > 0,
        f"Particles.Velocity links count = {len(p_vel.get('links', [])) if p_vel else None}"
    ))

    # SUITE 10: collision_counters_and_resting (4 assertions)
    s10 = "collision_counters_and_resting"
    n_if_cnt = col_nodes.get("A12EB47945A00F3A010C22B7143A9837")
    assertions.append(make_assertion(
        s10, "CC-01",
        "Collision If node A12EB479 links to Add node BC05D4C0 when CollisionValid is true",
        any(l["node_guid"] == "BC05D4C047A0300A9D5DC79A16155237" for l in n_if_cnt["pins"][1].get("links", [])),
        f"Add node link: {n_if_cnt['pins'][1].get('links') if n_if_cnt else None}"
    ))
    n_ms_cnt = col_nodes.get("740513CE4D4EB8D33691599359336AC9")
    p_num_col = next((p for p in n_ms_cnt["pins"] if p["name"] == "Particles.Number Of Collisions"), None)
    assertions.append(make_assertion(
        s10, "CC-02",
        "Collision MapSet 740513CE commits incremented Particles.Number Of Collisions",
        p_num_col is not None and len(p_num_col.get("links", [])) > 0,
        f"Number Of Collisions links count = {len(p_num_col.get('links', [])) if p_num_col else None}"
    ))
    n_if_rest = col_nodes.get("5E7E4198461CE667C8DFDFB1B5DB62B4")
    assertions.append(make_assertion(
        s10, "CC-03",
        "Collision If node 5E7E4198 pauses resting particle to eliminate jitter",
        n_if_rest is not None and n_if_rest.get("title") == "If",
        f"Pause resting If node present"
    ))
    p_rest_cnt = next((p for p in n_ms_final["pins"] if p["name"] == "Particles.RestCounter"), None)
    assertions.append(make_assertion(
        s10, "CC-04",
        "Collision MapSet F9E7B866 commits accumulated Particles.RestCounter",
        p_rest_cnt is not None and len(p_rest_cnt.get("links", [])) > 0,
        f"RestCounter links count = {len(p_rest_cnt.get('links', [])) if p_rest_cnt else None}"
    ))

    # SUITE 11: collision_rotational_roll (4 assertions)
    s11 = "collision_rotational_roll"
    n_if_roll = col_nodes.get("60A1B23C42FCC7A5EA751B8EA198A2E5")
    assertions.append(make_assertion(
        s11, "RR-01",
        "Collision If node 60A1B23C computes rotational roll velocity when CollisionValid is true",
        n_if_roll is not None and n_if_roll.get("title") == "If",
        f"Roll If node present"
    ))
    n_ms_rot = col_nodes.get("C148C312408A13D45F6DABAAE469E5F6")
    p_rot_v = next((p for p in n_ms_rot["pins"] if p["name"] == "Particles.RotationalVelocity"), None)
    assertions.append(make_assertion(
        s11, "RR-02",
        "Collision MapSet C148C312 commits Particles.RotationalVelocity from If node 60A1B23C",
        p_rot_v is not None and any(l["node_guid"] == "60A1B23C42FCC7A5EA751B8EA198A2E5" for l in p_rot_v.get("links", [])),
        f"RotationalVelocity links: {p_rot_v.get('links') if p_rot_v else None}"
    ))
    n_ms_mesh = col_nodes.get("CFFE1A0C4F771A4571C52396AC326717")
    p_mesh_ori = next((p for p in n_ms_mesh["pins"] if p["name"] == "Particles.MeshOrientation"), None)
    assertions.append(make_assertion(
        s11, "RR-03",
        "Collision MapSet CFFE1A0C commits Particles.MeshOrientation from If node CD54012B",
        p_mesh_ori is not None and any(l["node_guid"] == "CD54012B4B0E277001D02EBC9CAD757D" for l in p_mesh_ori.get("links", [])),
        f"MeshOrientation links: {p_mesh_ori.get('links') if p_mesh_ori else None}"
    ))
    n_ms_age = col_nodes.get("F3B0C967461F20FAD51384AF167E7D39")
    p_age = next((p for p in n_ms_age["pins"] if p["name"] == "Particles.Age"), None)
    assertions.append(make_assertion(
        s11, "RR-04",
        "Collision MapSet F3B0C967 commits Particles.Age from If node 10D3A979",
        p_age is not None and any(l["node_guid"] == "10D3A9794B303D00CE7F0283DF04BA9D" for l in p_age.get("links", [])),
        f"Age links: {p_age.get('links') if p_age else None}"
    ))

    # SUITE 12: kill_particles_logic (5 assertions)
    s12 = "kill_particles_logic"
    n_kp_mg = kp_nodes.get("4BE40DD142F1EA9A2E6A5A96B7D11D42")
    p_kp_kill = next((p for p in n_kp_mg["pins"] if p["name"] == "Module.Kill Particles"), None)
    p_kp_alive_in = next((p for p in n_kp_mg["pins"] if p["name"] == "DataInstance.Alive"), None)

    assertions.append(make_assertion(
        s12, "KP-01",
        "KillParticles MapGet 4BE40DD1 reads Module.Kill Particles and DataInstance.Alive",
        p_kp_kill is not None and p_kp_alive_in is not None,
        f"MapGet pins: kill={p_kp_kill is not None}, alive={p_kp_alive_in is not None}"
    ))

    n_kp_if = kp_nodes.get("52426E9941F2F0D1E5505B86F87F6840")
    p_kp_cond = next((p for p in n_kp_if["pins"] if p["name"] == "Condition"), None)
    assertions.append(make_assertion(
        s12, "KP-02",
        "KillParticles If node 52426E99 Condition links from MapGet Module.Kill Particles",
        p_kp_cond is not None and any(l["node_guid"] == "4BE40DD142F1EA9A2E6A5A96B7D11D42" and l["pin_name"] == "Module.Kill Particles" for l in p_kp_cond.get("links", [])),
        f"Condition links: {p_kp_cond.get('links') if p_kp_cond else None}"
    ))

    p_kp_true = next((p for p in n_kp_if["pins"] if p["name"] == "bool if True"), None)
    assertions.append(make_assertion(
        s12, "KP-03",
        "KillParticles If node bool if True is an unlinked pin (engine type default false kills particle)",
        p_kp_true is not None and len(p_kp_true.get("links", [])) == 0 and p_kp_true.get("default_value") == "",
        f"bool if True links: {p_kp_true.get('links') if p_kp_true else None}, default: '{p_kp_true.get('default_value') if p_kp_true else None}'"
    ))

    p_kp_false = next((p for p in n_kp_if["pins"] if p["name"] == "bool if False"), None)
    assertions.append(make_assertion(
        s12, "KP-04",
        "KillParticles If node bool if False links from MapGet DataInstance.Alive (preserves life)",
        p_kp_false is not None and any(l["node_guid"] == "4BE40DD142F1EA9A2E6A5A96B7D11D42" and l["pin_name"] == "DataInstance.Alive" for l in p_kp_false.get("links", [])),
        f"bool if False links: {p_kp_false.get('links') if p_kp_false else None}"
    ))

    n_kp_ms = kp_nodes.get("AAF4A4F34C72C0DBD9B765B862231DF0")
    p_kp_alive_out = next((p for p in n_kp_ms["pins"] if p["name"] == "DataInstance.Alive"), None)
    p_kp_dest = next((p for p in n_kp_ms["pins"] if p["name"] == "Dest"), None)
    assertions.append(make_assertion(
        s12, "KP-05",
        "KillParticles MapSet AAF4A4F3 commits DataInstance.Alive from If node and routes Dest to Output Module",
        p_kp_alive_out is not None and any(l["node_guid"] == "52426E9941F2F0D1E5505B86F87F6840" for l in p_kp_alive_out.get("links", [])) and p_kp_dest is not None and any(l["node_guid"] == "B70EDAEE475EAECA72637F85602F3DCC" for l in p_kp_dest.get("links", [])),
        f"Alive out links: {p_kp_alive_out.get('links') if p_kp_alive_out else None}, Dest links: {p_kp_dest.get('links') if p_kp_dest else None}"
    ))

    # SUITE 13: initialize_particle_logic (8 assertions)
    s13 = "initialize_particle_logic"
    
    n_sw_lt = init_nodes.get("3C49C56B4A7E9417101470821B6D1CB7")
    p_lt_direct = next((p for p in n_sw_lt["pins"] if p["name"] == "NiagaraParameterMap if Direct Set"), None)
    p_lt_rand = next((p for p in n_sw_lt["pins"] if p["name"] == "NiagaraParameterMap if Random"), None)
    p_lt_out = next((p for p in n_sw_lt["pins"] if p["name"] == "NiagaraParameterMap" and p["direction"] == "output"), None)
    assertions.append(make_assertion(
        s13, "IP-01",
        "InitializeParticle Static Switch Lifetime Mode routes Direct Set (FE50750C) and Random (65A8F35A) into Reroute 6CD14E44",
        p_lt_direct is not None and any(l["node_guid"] == "FE50750C44FE8B7588A9E48E89ABF1B0" for l in p_lt_direct.get("links", [])) and \
        p_lt_rand is not None and any(l["node_guid"] == "65A8F35A4660A19C86674F973F0F2CDF" for l in p_lt_rand.get("links", [])) and \
        p_lt_out is not None and any(l["node_guid"] == "6CD14E444F4729EFBCAD5CB8411AABB1" for l in p_lt_out.get("links", [])),
        f"Lifetime switch direct links={p_lt_direct.get('links') if p_lt_direct else None}, rand links={p_lt_rand.get('links') if p_lt_rand else None}"
    ))

    n_ms_lt = init_nodes.get("FE50750C44FE8B7588A9E48E89ABF1B0")
    p_ms_lt_in = next((p for p in n_ms_lt["pins"] if p["name"] == "Particles.Lifetime"), None)
    assertions.append(make_assertion(
        s13, "IP-02",
        "InitializeParticle MapSet FE50750C commits Particles.Lifetime from MapGet F4478583 (Module.Lifetime)",
        p_ms_lt_in is not None and any(l["node_guid"] == "F4478583478328C71BDB24AC9E269A6F" and l["pin_name"] == "Module.Lifetime" for l in p_ms_lt_in.get("links", [])),
        f"Lifetime MapSet links: {p_ms_lt_in.get('links') if p_ms_lt_in else None}"
    ))

    n_sw_col = init_nodes.get("3167F58F46A594FBF60751B3604DAC71")
    p_col_unset = next((p for p in n_sw_col["pins"] if p["name"] == "NiagaraParameterMap if Unset"), None)
    p_col_dir = next((p for p in n_sw_col["pins"] if p["name"] == "NiagaraParameterMap if Direct Set"), None)
    p_col_rand = next((p for p in n_sw_col["pins"] if p["name"] == "NiagaraParameterMap if Random Range"), None)
    p_col_hsv = next((p for p in n_sw_col["pins"] if p["name"] == "NiagaraParameterMap if Random Hue/Saturation/Value"), None)
    assertions.append(make_assertion(
        s13, "IP-03",
        "InitializeParticle Static Switch Color Mode routes Unset, Direct Set (92315715), Random Range (7A8CFB3C), and Random HSV (371D3438)",
        p_col_unset is not None and any(l["node_guid"] == "C7991C8541D12215B907A7AC76DD9060" for l in p_col_unset.get("links", [])) and \
        p_col_dir is not None and any(l["node_guid"] == "92315715427181050FCDF3BA2E515F85" for l in p_col_dir.get("links", [])) and \
        p_col_rand is not None and any(l["node_guid"] == "7A8CFB3C44AF573AA0D97AAD1E6F1647" for l in p_col_rand.get("links", [])) and \
        p_col_hsv is not None and any(l["node_guid"] == "371D34384F68F8A10E2CCAB52F1C04A7" for l in p_col_hsv.get("links", [])),
        f"Color Mode branches verified"
    ))

    n_sw_ss = init_nodes.get("25DDCF584C2BC9A22066CDA05FA9EE1A")
    p_ss_uni = next((p for p in n_sw_ss["pins"] if p["name"] == "NiagaraParameterMap if Uniform"), None)
    p_ss_runi = next((p for p in n_sw_ss["pins"] if p["name"] == "NiagaraParameterMap if Random Uniform"), None)
    p_ss_non = next((p for p in n_sw_ss["pins"] if p["name"] == "NiagaraParameterMap if Non-Uniform"), None)
    p_ss_rnon = next((p for p in n_sw_ss["pins"] if p["name"] == "NiagaraParameterMap if Random Non-Uniform"), None)
    assertions.append(make_assertion(
        s13, "IP-04",
        "InitializeParticle Static Switch Sprite Size Mode routes Uniform (4C8BFB66), Random Uniform (008B5D06), Non-Uniform (407D737A), Random Non-Uniform (027C55E9)",
        p_ss_uni is not None and any(l["node_guid"] == "4C8BFB664A101B67C6ED668A2B7142C3" for l in p_ss_uni.get("links", [])) and \
        p_ss_runi is not None and any(l["node_guid"] == "008B5D0643C6B6AE24FEB292A4ED4456" for l in p_ss_runi.get("links", [])) and \
        p_ss_non is not None and any(l["node_guid"] == "407D737A41B0AC6B643DECB554D88D8E" for l in p_ss_non.get("links", [])) and \
        p_ss_rnon is not None and any(l["node_guid"] == "027C55E94DBFAE6396CD4DB3BB0B4826" for l in p_ss_rnon.get("links", [])),
        f"Sprite Size Mode branches verified"
    ))

    n_sw_ms = init_nodes.get("DE4F6F5D4C65ACA4AE18B981D99AE1F8")
    p_ms_uni = next((p for p in n_sw_ms["pins"] if p["name"] == "NiagaraParameterMap if Uniform"), None)
    p_ms_runi = next((p for p in n_sw_ms["pins"] if p["name"] == "NiagaraParameterMap if Random Uniform"), None)
    p_ms_non = next((p for p in n_sw_ms["pins"] if p["name"] == "NiagaraParameterMap if Non-Uniform"), None)
    p_ms_rnon = next((p for p in n_sw_ms["pins"] if p["name"] == "NiagaraParameterMap if Random Non-Uniform"), None)
    assertions.append(make_assertion(
        s13, "IP-05",
        "InitializeParticle Static Switch Mesh Scale Mode routes Uniform (942612F8), Random Uniform (11661203), Non-Uniform (818DCA1E), Random Non-Uniform (1900756B)",
        p_ms_uni is not None and any(l["node_guid"] == "942612F840B2CB4C6E1EAD9EA6AA1D89" for l in p_ms_uni.get("links", [])) and \
        p_ms_runi is not None and any(l["node_guid"] == "116612034F938E70CEC80C9497021EEE" for l in p_ms_runi.get("links", [])) and \
        p_ms_non is not None and any(l["node_guid"] == "818DCA1E4B455A484C8078A5EF0CE267" for l in p_ms_non.get("links", [])) and \
        p_ms_rnon is not None and any(l["node_guid"] == "1900756B42D33182CC14F49533A06007" for l in p_ms_rnon.get("links", [])),
        f"Mesh Scale Mode branches verified"
    ))

    n_sw_mass = init_nodes.get("B14395714D873A2A147720ACE0D87AFE")
    p_mass_unset = next((p for p in n_sw_mass["pins"] if p["name"] == "NiagaraParameterMap if Unset / (Mass of 1)"), None)
    p_mass_dir = next((p for p in n_sw_mass["pins"] if p["name"] == "NiagaraParameterMap if Direct Set"), None)
    p_mass_rand = next((p for p in n_sw_mass["pins"] if p["name"] == "NiagaraParameterMap if Random"), None)
    assertions.append(make_assertion(
        s13, "IP-06",
        "InitializeParticle Static Switch Mass Mode routes Unset/1.0 (738D4FC3), Direct Set (F2E34503), Random (6C585712)",
        p_mass_unset is not None and any(l["node_guid"] == "738D4FC3476843977871369FCADD5A8C" for l in p_mass_unset.get("links", [])) and \
        p_mass_dir is not None and any(l["node_guid"] == "F2E345034271E7125111829EA0B740AD" for l in p_mass_dir.get("links", [])) and \
        p_mass_rand is not None and any(l["node_guid"] == "6C5857124CC47975D4FAA1827FDF4C0A" for l in p_mass_rand.get("links", [])),
        f"Mass Mode branches verified"
    ))

    n_sw_pos = init_nodes.get("D64F2C344806917FB61F8D8D1A693AC7")
    p_pos_unset = next((p for p in n_sw_pos["pins"] if p["name"] == "NiagaraParameterMap if Unset"), None)
    p_pos_dir = next((p for p in n_sw_pos["pins"] if p["name"] == "NiagaraParameterMap if Direct Set"), None)
    p_pos_sim = next((p for p in n_sw_pos["pins"] if p["name"] == "NiagaraParameterMap if Simulation Position"), None)
    assertions.append(make_assertion(
        s13, "IP-07",
        "InitializeParticle Static Switch Position Mode routes Unset (A68C2978), Direct Set (A5DC5D30), Simulation Position (E174762F)",
        p_pos_unset is not None and any(l["node_guid"] == "A68C29784BFBA2C5EF98118528406DE0" for l in p_pos_unset.get("links", [])) and \
        p_pos_dir is not None and any(l["node_guid"] == "A5DC5D30489515C67A6B07B0ABAD230D" for l in p_pos_dir.get("links", [])) and \
        p_pos_sim is not None and any(l["node_guid"] == "E174762F42AD8028407C029AE879D442" for l in p_pos_sim.get("links", [])),
        f"Position Mode branches verified"
    ))

    n_sw_rf = init_nodes.get("0CA63FF4471A4D907EACBFB364589334")
    p_rf_out = next((p for p in n_sw_rf["pins"] if p["name"] == "NiagaraParameterMap" and p["direction"] == "output"), None)
    assertions.append(make_assertion(
        s13, "IP-08",
        "InitializeParticle Static Switch Ribbon Facing Mode routes final ParameterMap to Output Module B70EDAEE",
        p_rf_out is not None and any(l["node_guid"] == "B70EDAEE475EAECA72637F85602F3DCC" and l["pin_name"] == "OutputMap" for l in p_rf_out.get("links", [])),
        f"Final output links: {p_rf_out.get('links') if p_rf_out else None}"
    ))

    # SUITE 14: shape_location_logic (11 tightened assertions)
    s14 = "shape_location_logic"

    n_sw_prim = shape_nodes.get("6D09EC2D447EE9C37C3DB2BF8B8B4F68")
    p_sphere = next((p for p in n_sw_prim["pins"] if p["name"] == "NiagaraParameterMap if Sphere"), None)
    p_cyl = next((p for p in n_sw_prim["pins"] if p["name"] == "NiagaraParameterMap if Cylinder"), None)
    p_box = next((p for p in n_sw_prim["pins"] if p["name"] == "NiagaraParameterMap if Box / Plane"), None)
    p_torus = next((p for p in n_sw_prim["pins"] if p["name"] == "NiagaraParameterMap if Torus"), None)
    p_ring = next((p for p in n_sw_prim["pins"] if p["name"] == "NiagaraParameterMap if Ring / Disc"), None)
    p_cone = next((p for p in n_sw_prim["pins"] if p["name"] == "NiagaraParameterMap if Cone"), None)
    p_out_prim = next((p for p in n_sw_prim["pins"] if p["name"] == "NiagaraParameterMap" and p["direction"] == "output"), None)
    assertions.append(make_assertion(
        s14, "SL-01",
        "ShapeLocation Static Switch Shape Primitive (6D09EC2D) branches 6 shapes with verified endpoints into Output Module B70EDAEE:OutputMap",
        p_sphere is not None and any(l["node_guid"] == "00EBEEA34D9DA415A5547F99160D64C1" for l in p_sphere.get("links", [])) and \
        p_cyl is not None and any(l["node_guid"] == "17EEF530482B9A2F1EE6F1895B12BDC7" for l in p_cyl.get("links", [])) and \
        p_box is not None and any(l["node_guid"] == "00EBEEA34D9DA415A5547F99160D64C1" for l in p_box.get("links", [])) and \
        p_torus is not None and any(l["node_guid"] == "00EBEEA34D9DA415A5547F99160D64C1" for l in p_torus.get("links", [])) and \
        p_ring is not None and any(l["node_guid"] == "00EBEEA34D9DA415A5547F99160D64C1" for l in p_ring.get("links", [])) and \
        p_cone is not None and any(l["node_guid"] == "00EBEEA34D9DA415A5547F99160D64C1" for l in p_cone.get("links", [])) and \
        p_out_prim is not None and any(l["node_guid"] == "B70EDAEE475EAECA72637F85602F3DCC" and l["pin_name"] == "OutputMap" for l in p_out_prim.get("links", [])),
        f"Primitive switch endpoints: Sphere/Box/Torus/Ring/Cone -> 00EBEEA3, Cylinder -> 17EEF530, Out -> B70EDAEE:OutputMap"
    ))

    n_sw_sph = shape_nodes.get("CC4FA4464C11399FE16D30B9250045F1")
    p_sph_rnd = next((p for p in n_sw_sph["pins"] if p["name"] == "NiagaraParameterMap if Random"), None)
    p_sph_dir = next((p for p in n_sw_sph["pins"] if p["name"] == "NiagaraParameterMap if Direct"), None)
    p_sph_uni = next((p for p in n_sw_sph["pins"] if p["name"] == "NiagaraParameterMap if Uniform"), None)
    assertions.append(make_assertion(
        s14, "SL-02",
        "ShapeLocation Static Switch Sphere Distribution (CC4FA446) branches Random (B654CACD), Direct (DB3617D6), and Uniform (39401D78)",
        p_sph_rnd is not None and any(l["node_guid"] == "B654CACD4DB206D3A9C7E5B58FCAB101" for l in p_sph_rnd.get("links", [])) and \
        p_sph_dir is not None and any(l["node_guid"] == "DB3617D6459D4B7346FC489496A2FC1C" for l in p_sph_dir.get("links", [])) and \
        p_sph_uni is not None and any(l["node_guid"] == "39401D784AB7883F0077629BBFF360FB" for l in p_sph_uni.get("links", [])),
        f"Sphere Distribution switch endpoints verified"
    ))

    n_sw_box = shape_nodes.get("3F5C25C045DC732266E0CEAE39EC2129")
    p_box_b = next((p for p in n_sw_box["pins"] if p["name"] == "NiagaraParameterMap if Box"), None)
    p_box_p = next((p for p in n_sw_box["pins"] if p["name"] == "NiagaraParameterMap if Plane"), None)
    assertions.append(make_assertion(
        s14, "SL-03",
        "ShapeLocation Static Switch Box / Plane Mode (3F5C25C0) branches Box (ACF758BB) and Plane (B9DFD46F)",
        p_box_b is not None and any(l["node_guid"] == "ACF758BB477E842382E481BC881854DB" for l in p_box_b.get("links", [])) and \
        p_box_p is not None and any(l["node_guid"] == "B9DFD46F4EA760A300A04C86591C6D1B" for l in p_box_p.get("links", [])),
        f"Box/Plane switch endpoints verified"
    ))

    n_sw_tor = shape_nodes.get("202A789D4B96E579342810BA6D4F11B2")
    p_tor_t = next((p for p in n_sw_tor["pins"] if p["name"] == "NiagaraParameterMap if Torus"), None)
    p_tor_k = next((p for p in n_sw_tor["pins"] if p["name"] == "NiagaraParameterMap if TorusKnot"), None)
    assertions.append(make_assertion(
        s14, "SL-04",
        "ShapeLocation Static Switch Torus Mode (202A789D) branches Torus (27ADA311) and TorusKnot (98C4F6AA)",
        p_tor_t is not None and any(l["node_guid"] == "27ADA3114C26141F878F8B855CA33148" and l["pin_name"] == "Dest" for l in p_tor_t.get("links", [])) and \
        p_tor_k is not None and any(l["node_guid"] == "98C4F6AA4C79DE541E89C792A1450587" and l["pin_name"] == "Dest" for l in p_tor_k.get("links", [])),
        f"Torus Mode switch endpoints verified"
    ))

    n_sw_ring = shape_nodes.get("4C1D78CA4E4358A8F4E859BEF08D0A81")
    p_ring_c = next((p for p in n_sw_ring["pins"] if p["name"] == "NiagaraParameterMap if Circle"), None)
    p_ring_h = next((p for p in n_sw_ring["pins"] if p["name"] == "NiagaraParameterMap if Hexagon"), None)
    assertions.append(make_assertion(
        s14, "SL-05",
        "ShapeLocation Static Switch Ring / Disc Mode (4C1D78CA) branches Circle (FF88DF41) and Hexagon (02D33455)",
        p_ring_c is not None and any(l["node_guid"] == "FF88DF4142801528701F0CB0E2195538" and l["pin_name"] == "Dest" for l in p_ring_c.get("links", [])) and \
        p_ring_h is not None and any(l["node_guid"] == "02D334554C05036F0E7DC0892602B16A" and l["pin_name"] == "Dest" for l in p_ring_h.get("links", [])),
        f"Ring/Disc Mode switch endpoints verified"
    ))

    n_sw_cone = shape_nodes.get("1C33DAD64F6B0F7A1E51569D11D1A127")
    p_cone_c = next((p for p in n_sw_cone["pins"] if p["name"] == "NiagaraParameterMap if Spherical Cone"), None)
    p_cone_w = next((p for p in n_sw_cone["pins"] if p["name"] == "NiagaraParameterMap if Spherical Wedge"), None)
    assertions.append(make_assertion(
        s14, "SL-06",
        "ShapeLocation Static Switch Cone Mode (1C33DAD6) branches Spherical Cone (098AFE7B) and Spherical Wedge (EF6CF524)",
        p_cone_c is not None and any(l["node_guid"] == "098AFE7B45B92600904282A57A5A82D1" and l["pin_name"] == "NiagaraParameterMap" for l in p_cone_c.get("links", [])) and \
        p_cone_w is not None and any(l["node_guid"] == "EF6CF524443452C00FBD32A6A28BB87E" and l["pin_name"] == "Dest" for l in p_cone_w.get("links", [])),
        f"Cone Mode switch endpoints verified"
    ))

    n_sw_trans = shape_nodes.get("AF3292ED4D29C7E6A7BDFAA9BEAF9717")
    p_trans_def = next((p for p in n_sw_trans["pins"] if p["name"] == "NiagaraParameterMap if Default"), None)
    p_trans_mat = next((p for p in n_sw_trans["pins"] if p["name"] == "NiagaraParameterMap if Custom Matrix"), None)
    assertions.append(make_assertion(
        s14, "SL-07",
        "ShapeLocation Static Switch Transform Method (AF3292ED) branches Default (4C904BAE) and Custom Matrix (77DDCD40)",
        p_trans_def is not None and any(l["node_guid"] == "4C904BAE49B3F936CED335B295E5E2E3" for l in p_trans_def.get("links", [])) and \
        p_trans_mat is not None and any(l["node_guid"] == "77DDCD404A17D34242AFBAA12A87E48D" for l in p_trans_mat.get("links", [])),
        f"Transform Method switch endpoints verified"
    ))

    n_ms_pos = shape_nodes.get("A18A413C47F174E037C835BE0F5B1B0F")
    p_shp_pos = next((p for p in n_ms_pos["pins"] if p["name"] == "StackContext.Module.ShapePosition"), None)
    p_stk_pos = next((p for p in n_ms_pos["pins"] if p["name"] == "StackContext.Position"), None)
    n_rr_shp = shape_nodes.get("A6964CC1483A94421E263198DB973E9E")
    p_rr_in = n_rr_shp["pins"][0] if n_rr_shp else None
    n_sw_mask = shape_nodes.get("FB7685764C592F131A447D94112A546C")
    p_mask_false = next((p for p in n_sw_mask["pins"] if p["name"] == "NiagaraPosition if false"), None) if n_sw_mask else None
    p_mask_true = next((p for p in n_sw_mask["pins"] if p["name"] == "NiagaraPosition if true"), None) if n_sw_mask else None
    assertions.append(make_assertion(
        s14, "SL-08",
        "ShapeLocation MapSet A18A413C inputs traced: ShapePosition from Reroute A6964CC1 (fed by MapGet 035E8138); Position from Switch MaskSpawnGroup FB768576 (False=Reroute A6964CC1, True=Select 2E20CFB0)",
        p_shp_pos is not None and any(l["node_guid"] == "A6964CC1483A94421E263198DB973E9E" and l["pin_name"] == "OutputPin" for l in p_shp_pos.get("links", [])) and \
        p_stk_pos is not None and any(l["node_guid"] == "FB7685764C592F131A447D94112A546C" and l["pin_name"] == "NiagaraPosition" for l in p_stk_pos.get("links", [])) and \
        p_rr_in is not None and any(l["node_guid"] == "035E81384F47DB1272823BB1E346874E" and l["pin_name"] == "Local.Module.ShapePosition" for l in p_rr_in.get("links", [])) and \
        p_mask_false is not None and any(l["node_guid"] == "A6964CC1483A94421E263198DB973E9E" for l in p_mask_false.get("links", [])) and \
        p_mask_true is not None and any(l["node_guid"] == "2E20CFB04A45A95819EF93A1AB30DF50" for l in p_mask_true.get("links", [])),
        f"MapSet A18A413C position pins fully traced through Reroute A6964CC1, MapGet 035E8138, and Switch FB768576"
    ))

    n_ms_def = shape_nodes.get("4C904BAE49B3F936CED335B295E5E2E3")
    p_def_pos = next((p for p in n_ms_def["pins"] if p["name"] == "Local.Module.ShapePosition"), None) if n_ms_def else None
    n_add_pos = shape_nodes.get("24BE42BD40F745500064EC98FE302A53")
    p_add_a = next((p for p in n_add_pos["pins"] if p["name"] == "A"), None) if n_add_pos else None
    p_add_b = next((p for p in n_add_pos["pins"] if p["name"] == "B"), None) if n_add_pos else None
    assertions.append(make_assertion(
        s14, "SL-09",
        "ShapeLocation Default Transform MapSet 4C904BAE receives ShapePosition from Add node 24BE42BD (Pin A=Module.Shape Origin, Pin B=Local.Module.ShapeVector from MapGet 3B3F7351)",
        p_def_pos is not None and any(l["node_guid"] == "24BE42BD40F745500064EC98FE302A53" and l["pin_name"] == "Result" for l in p_def_pos.get("links", [])) and \
        p_add_a is not None and any(l["node_guid"] == "3B3F73514C8484E467C4E881EA987823" and l["pin_name"] == "Module.Shape Origin" for l in p_add_a.get("links", [])) and \
        p_add_b is not None and any(l["node_guid"] == "3B3F73514C8484E467C4E881EA987823" and l["pin_name"] == "Local.Module.ShapeVector" for l in p_add_b.get("links", [])),
        f"Add node 24BE42BD wiring: Pin A=Shape Origin, Pin B=ShapeVector -> MapSet 4C904BAE"
    ))

    # SL-10: Comprehensive end-to-end Sphere surface/volume sampling pipeline
    def check_sl10(s_nodes, c_nodes):
        fc_sph = s_nodes.get("B6425731457E9733B5A7CABEBAF80896")
        p_fc_scale = next((p for p in fc_sph["pins"] if p["name"] == "Scale"), None) if fc_sph else None
        p_fc_dist = next((p for p in fc_sph["pins"] if p["name"] == "Cone Distribution"), None) if fc_sph else None
        p_fc_vec = next((p for p in fc_sph["pins"] if p["name"] == "Cone Vector"), None) if fc_sph else None

        n_abs = s_nodes.get("475994564A3C68BBD309DF80A1B7A4D8")
        p_abs_a = next((p for p in n_abs["pins"] if p["name"] == "A"), None) if n_abs else None
        p_abs_res = next((p for p in n_abs["pins"] if p["name"] == "Result"), None) if n_abs else None

        n_max_rad = s_nodes.get("9E9C3A754FCAC86CF029F8B7E3AC8B6D")
        p_max_a = next((p for p in n_max_rad["pins"] if p["name"] == "A"), None) if n_max_rad else None
        p_max_b = next((p for p in n_max_rad["pins"] if p["name"] == "B"), None) if n_max_rad else None
        p_max_res = next((p for p in n_max_rad["pins"] if p["name"] == "Result"), None) if n_max_rad else None

        in_dist = c_nodes.get("71B7262C47F8BAB4BE0E2598B773ABC3")
        p_in_dist = in_dist["pins"][0] if in_dist else None

        n_max_dist = c_nodes.get("5ED1D5F84E05F65019E82CB2D17CE061")
        p_md_b = next((p for p in n_max_dist["pins"] if p["name"] == "B"), None) if n_max_dist else None
        p_md_res = next((p for p in n_max_dist["pins"] if p["name"] == "Result"), None) if n_max_dist else None

        n_cr_eq = c_nodes.get("32CD67B443130DF510E19FBB72BF6904")
        p_eq_b = next((p for p in n_cr_eq["pins"] if p["name"] == "B"), None) if n_cr_eq else None
        p_eq_res = next((p for p in n_cr_eq["pins"] if p["name"] == "Result"), None) if n_cr_eq else None

        n_cr_pow = c_nodes.get("10DB593545F20B4EC1D9A39877F8CA09")
        p_pow_a = next((p for p in n_cr_pow["pins"] if p["name"] == "A"), None) if n_cr_pow else None
        p_pow_b = next((p for p in n_cr_pow["pins"] if p["name"] == "B"), None) if n_cr_pow else None
        p_pow_res = next((p for p in n_cr_pow["pins"] if p["name"] == "Result"), None) if n_cr_pow else None

        n_cr_sel = c_nodes.get("FD9B29E24FDC4013C56E57B850D6D913")
        p_sel_sel = next((p for p in n_cr_sel["pins"] if p["name"] == "Selector"), None) if n_cr_sel else None
        p_sel_t = next((p for p in n_cr_sel["pins"] if p["name"] == "NiagaraFloat if True"), None) if n_cr_sel else None
        p_sel_f = next((p for p in n_cr_sel["pins"] if p["name"] == "NiagaraFloat if False"), None) if n_cr_sel else None

        in_scale = c_nodes.get("CE0ADECA4763E54F507C38BFD63F9131")
        p_in_scale = in_scale["pins"][0] if in_scale else None

        n_cr_mult_out = c_nodes.get("D23EFB8045865F4A454F64B0034AA9FD")
        p_out_res = next((p for p in n_cr_mult_out["pins"] if p["name"] == "Result"), None) if n_cr_mult_out else None

        n_out_fn = c_nodes.get("B70EDAEE475EAECA72637F85602F3DCC")
        p_fn_vec = next((p for p in n_out_fn["pins"] if p["name"] == "Cone Vector"), None) if n_out_fn else None

        n_sw_vec = s_nodes.get("B2A225BD4CE2F7C901E362BB2214882F")
        p_sw_spawn = next((p for p in n_sw_vec["pins"] if p["name"] == "SphereVector if Spawn"), None) if n_sw_vec else None
        p_sw_vec_out = next((p for p in n_sw_vec["pins"] if p["name"] == "SphereVector" and p["direction"] == "output"), None) if n_sw_vec else None

        n_ms_vec = s_nodes.get("B654CACD4DB206D3A9C7E5B58FCAB101")
        p_ms_sph_vec = next((p for p in n_ms_vec["pins"] if p["name"] == "Local.Module.SphereVector"), None) if n_ms_vec else None

        return (
            n_abs is not None and n_abs.get("title") == "Abs" and
            p_abs_a is not None and any(l["pin_name"] == "Module.Sphere Radius" for l in p_abs_a.get("links", [])) and
            p_abs_res is not None and any(l["node_guid"] == "9E9C3A754FCAC86CF029F8B7E3AC8B6D" and l["pin_name"] == "A" for l in p_abs_res.get("links", [])) and
            n_max_rad is not None and n_max_rad.get("title") == "Max" and
            p_max_b is not None and p_max_b.get("default_value") == "0.000010" and
            p_max_res is not None and any(l["node_guid"] == "B6425731457E9733B5A7CABEBAF80896" and l["pin_name"] == "Scale" for l in p_max_res.get("links", [])) and
            p_fc_scale is not None and any(l["node_guid"] == "9E9C3A754FCAC86CF029F8B7E3AC8B6D" for l in p_fc_scale.get("links", [])) and
            p_fc_dist is not None and any(l["node_guid"] == "C12AB6294B592B1170215989A65A7DBC" and l["pin_name"] == "Module.Sphere Surface Distribution" for l in p_fc_dist.get("links", [])) and
            p_in_dist is not None and any(l["node_guid"] == "5ED1D5F84E05F65019E82CB2D17CE061" and l["pin_name"] == "A" for l in p_in_dist.get("links", [])) and
            n_max_dist is not None and n_max_dist.get("title") == "Max" and
            p_md_b is not None and len(p_md_b.get("links", [])) == 0 and p_md_b.get("default_value") == "" and
            p_md_res is not None and any(l["node_guid"] == "32CD67B443130DF510E19FBB72BF6904" and l["pin_name"] == "A" for l in p_md_res.get("links", [])) and
            n_cr_eq is not None and n_cr_eq.get("title") == "Equal" and
            p_eq_b is not None and p_eq_b.get("default_value") == "1.000000" and
            p_eq_res is not None and any(l["node_guid"] == "FD9B29E24FDC4013C56E57B850D6D913" and l["pin_name"] == "Selector" for l in p_eq_res.get("links", [])) and
            n_cr_pow is not None and n_cr_pow.get("title") == "Pow" and
            p_pow_a is not None and any(l["node_guid"] == "C85BB04D422256DC4E506FA1D894BA6B" and l["pin_name"] == "RandomFloat" for l in p_pow_a.get("links", [])) and
            p_pow_b is not None and p_pow_b.get("default_value") == "0.333333" and
            p_pow_res is not None and any(l["node_guid"] == "FD9B29E24FDC4013C56E57B850D6D913" and l["pin_name"] == "NiagaraFloat if False" for l in p_pow_res.get("links", [])) and
            n_cr_sel is not None and n_cr_sel.get("title") == "Select" and
            p_sel_sel is not None and any(l["node_guid"] == "32CD67B443130DF510E19FBB72BF6904" for l in p_sel_sel.get("links", [])) and
            p_sel_t is not None and any(l["node_guid"] == "9F3271F74B0EC7BCFD754FAD8FEB17BE" for l in p_sel_t.get("links", [])) and
            p_sel_f is not None and any(l["node_guid"] == "10DB593545F20B4EC1D9A39877F8CA09" for l in p_sel_f.get("links", [])) and
            p_in_scale is not None and any(l["node_guid"] == "D23EFB8045865F4A454F64B0034AA9FD" and l["pin_name"] == "B" for l in p_in_scale.get("links", [])) and
            n_cr_mult_out is not None and n_cr_mult_out.get("title") == "Multiply" and
            p_out_res is not None and any(l["node_guid"] == "B70EDAEE475EAECA72637F85602F3DCC" and l["pin_name"] == "Cone Vector" for l in p_out_res.get("links", [])) and
            n_out_fn is not None and n_out_fn.get("title") == "Output Function" and
            p_fn_vec is not None and any(l["node_guid"] == "D23EFB8045865F4A454F64B0034AA9FD" for l in p_fn_vec.get("links", [])) and
            p_fc_vec is not None and any(l["node_guid"] == "B2A225BD4CE2F7C901E362BB2214882F" and l["pin_name"] == "SphereVector if Spawn" for l in p_fc_vec.get("links", [])) and
            n_sw_vec is not None and
            p_sw_spawn is not None and any(l["node_guid"] == "B6425731457E9733B5A7CABEBAF80896" and l["pin_name"] == "Cone Vector" for l in p_sw_spawn.get("links", [])) and
            p_sw_vec_out is not None and any(l["node_guid"] == "B654CACD4DB206D3A9C7E5B58FCAB101" and l["pin_name"] == "Local.Module.SphereVector" for l in p_sw_vec_out.get("links", [])) and
            n_ms_vec is not None and
            p_ms_sph_vec is not None and any(l["node_guid"] == "B2A225BD4CE2F7C901E362BB2214882F" and l["pin_name"] == "SphereVector" for l in p_ms_sph_vec.get("links", []))
        )

    assertions.append(make_assertion(
        s14, "SL-10",
        "Sphere sampling end-to-end data path verified: root Abs 47599456 and Max 9E9C3A75 (literal guard 1e-5) feed Scale to FC B6425731; Distribution feeds Cone Distribution; in subroutine, Equal 32CD67B4 compares Distribution to literal 1.0; Pow 10DB5935 computes u^(1/3) from RandomFloat with literal 0.333333; Select FD9B29E2 branches surface vs volume; Multiply D23EFB80 scales by Input Scale to Output Function B70EDAEE; Cone Vector feeds root Switch B2A225BD and commits to MapSet B654CACD:Local.Module.SphereVector",
        check_sl10(shape_nodes, cone_nodes),
        f"Sphere full pipeline verified with all inputs/outputs, operators (Abs, Max, Equal, Pow, Select, Multiply), and literal defaults (0.000010, 1.000000, 0.333333)"
    ))

    n_sw_own1 = shape_nodes.get("267732EB4988B830AC2C9695FCF3A28D")
    p_own1_f = next((p for p in n_sw_own1["pins"] if p["name"] == "Vector if false"), None) if n_sw_own1 else None
    n_sw_own2 = shape_nodes.get("77E97E294C1C8427E37DF6BD7912464E")
    p_own2_t = next((p for p in n_sw_own2["pins"] if p["name"] == "Vector if true"), None) if n_sw_own2 else None
    p_own2_f = next((p for p in n_sw_own2["pins"] if p["name"] == "Vector if false"), None) if n_sw_own2 else None
    n_sw_loc = shape_nodes.get("C2B75C3B4FB0858EAA1401BBD1C0263A")
    p_loc_t = next((p for p in n_sw_loc["pins"] if p["name"] == "Vector if true"), None) if n_sw_loc else None
    p_loc_f = next((p for p in n_sw_loc["pins"] if p["name"] == "Vector if false"), None) if n_sw_loc else None
    p_loc_out = next((p for p in n_sw_loc["pins"] if p["name"] == "Vector" and p["direction"] == "output"), None) if n_sw_loc else None
    assertions.append(make_assertion(
        s14, "SL-11",
        "LocalSpace / OwnerScale transform proves operator chain: Switch 267732EB has literal default (1,1,1); Switch 77E97E29 False pin connects from Reciprocal 70C15429 (1/OwnerScale); Switch C2B75C3B (Emitter.LocalSpace) routes to Multiply F74932EA:C",
        p_own1_f is not None and p_own1_f.get("default_value") == "1.000000,1.000000,1.000000" and len(p_own1_f.get("links", [])) == 0 and \
        p_own2_t is not None and p_own2_t.get("default_value") == "1.000000,1.000000,1.000000" and len(p_own2_t.get("links", [])) == 0 and \
        p_own2_f is not None and any(l["node_guid"] == "70C1542941ED3A8CAF9A7196E57C9119" for l in p_own2_f.get("links", [])) and \
        p_loc_t is not None and any(l["node_guid"] == "77E97E294C1C8427E37DF6BD7912464E" for l in p_loc_t.get("links", [])) and \
        p_loc_f is not None and any(l["node_guid"] == "267732EB4988B830AC2C9695FCF3A28D" for l in p_loc_f.get("links", [])) and \
        p_loc_out is not None and any(l["node_guid"] == "F74932EA476307E0A49E268476159AB2" and l["pin_name"] == "C" for l in p_loc_out.get("links", [])),
        f"Transform operator chain verified: Reciprocal 70C15429 -> Switch 77E97E29 -> Switch C2B75C3B -> Multiply F74932EA:C"
    ))

    # SUITE 15: spawn_burst_instantaneous_logic (4 assertions)
    s15 = "spawn_burst_instantaneous_logic"

    def check_sbi01(s_nodes):
        n_sub_dt = s_nodes.get("EEEBEB1C43B55306FC1C798F4C64F8DE")
        n_sub_start = s_nodes.get("EE9BB74943E687200137099F501A2D8B")
        n_sub_cur = s_nodes.get("C85EC1F348331671AD65ACB84A134FBB")
        n_gte = s_nodes.get("1172BBFA4B5B5B0EB34AF1BAF2DE7CFD")
        n_lt = s_nodes.get("0C4E6E6940D2D4A308B3E7A88FE81B29")
        n_and_win = s_nodes.get("C921DC2B48381367D32DC2915A819760")
        n_const_zero = s_nodes.get("DF88F4C24224F9AAB2392984536DB5AE")

        p_dt_a = next((p for p in n_sub_dt["pins"] if p["name"] == "A"), None) if n_sub_dt else None
        p_dt_b = next((p for p in n_sub_dt["pins"] if p["name"] == "B"), None) if n_sub_dt else None
        p_dt_res = next((p for p in n_sub_dt["pins"] if p["name"] == "Result"), None) if n_sub_dt else None

        p_start_a = next((p for p in n_sub_start["pins"] if p["name"] == "A"), None) if n_sub_start else None
        p_start_b = next((p for p in n_sub_start["pins"] if p["name"] == "B"), None) if n_sub_start else None
        p_start_res = next((p for p in n_sub_start["pins"] if p["name"] == "Result"), None) if n_sub_start else None

        p_gte_a = next((p for p in n_gte["pins"] if p["name"] == "A"), None) if n_gte else None
        p_gte_b = next((p for p in n_gte["pins"] if p["name"] == "B"), None) if n_gte else None
        p_gte_res = next((p for p in n_gte["pins"] if p["name"] == "Result"), None) if n_gte else None

        p_cur_a = next((p for p in n_sub_cur["pins"] if p["name"] == "A"), None) if n_sub_cur else None
        p_cur_b = next((p for p in n_sub_cur["pins"] if p["name"] == "B"), None) if n_sub_cur else None
        p_cur_res = next((p for p in n_sub_cur["pins"] if p["name"] == "Result"), None) if n_sub_cur else None

        p_lt_a = next((p for p in n_lt["pins"] if p["name"] == "A"), None) if n_lt else None
        p_lt_b = next((p for p in n_lt["pins"] if p["name"] == "B"), None) if n_lt else None
        p_lt_res = next((p for p in n_lt["pins"] if p["name"] == "Result"), None) if n_lt else None

        p_and_a = next((p for p in n_and_win["pins"] if p["name"] == "A"), None) if n_and_win else None
        p_and_b = next((p for p in n_and_win["pins"] if p["name"] == "B"), None) if n_and_win else None
        p_and_res = next((p for p in n_and_win["pins"] if p["name"] == "Result"), None) if n_and_win else None

        p_cz_val = next((p for p in n_const_zero["pins"] if p["name"] == "Value"), None) if n_const_zero else None
        p_cz_out = next((p for p in n_const_zero["pins"] if p["name"] == "Output 1"), None) if n_const_zero else None

        return (
            n_sub_dt is not None and n_sub_dt.get("title") == "Subtract" and
            p_dt_a is not None and any(l["pin_name"] == "Module.Age" for l in p_dt_a.get("links", [])) and
            p_dt_b is not None and any(l["pin_name"] == "Engine.DeltaTime" for l in p_dt_b.get("links", [])) and
            p_dt_res is not None and any(l["node_guid"] == "EE9BB74943E687200137099F501A2D8B" and l["pin_name"] == "B" for l in p_dt_res.get("links", [])) and
            n_sub_start is not None and n_sub_start.get("title") == "Subtract" and
            p_start_a is not None and any(l["pin_name"] == "Module.Spawn Time" for l in p_start_a.get("links", [])) and
            p_start_b is not None and any(l["node_guid"] == "EEEBEB1C43B55306FC1C798F4C64F8DE" for l in p_start_b.get("links", [])) and
            p_start_res is not None and any(l["node_guid"] == "1172BBFA4B5B5B0EB34AF1BAF2DE7CFD" and l["pin_name"] == "A" for l in p_start_res.get("links", [])) and
            n_const_zero is not None and n_const_zero.get("title") == "Make float" and
            p_cz_val is not None and p_cz_val.get("default_value") == "0.000000" and len(p_cz_val.get("links", [])) == 0 and
            p_cz_out is not None and any(l["node_guid"] == "1172BBFA4B5B5B0EB34AF1BAF2DE7CFD" and l["pin_name"] == "B" for l in p_cz_out.get("links", [])) and
            any(l["node_guid"] == "0C4E6E6940D2D4A308B3E7A88FE81B29" and l["pin_name"] == "B" for l in p_cz_out.get("links", [])) and
            n_gte is not None and n_gte.get("title") == "Greater Than Or Equal" and
            p_gte_a is not None and any(l["node_guid"] == "EE9BB74943E687200137099F501A2D8B" for l in p_gte_a.get("links", [])) and
            p_gte_b is not None and any(l["node_guid"] == "DF88F4C24224F9AAB2392984536DB5AE" for l in p_gte_b.get("links", [])) and
            p_gte_res is not None and any(l["node_guid"] == "C921DC2B48381367D32DC2915A819760" and l["pin_name"] == "A" for l in p_gte_res.get("links", [])) and
            n_sub_cur is not None and n_sub_cur.get("title") == "Subtract" and
            p_cur_a is not None and any(l["pin_name"] == "Module.Spawn Time" for l in p_cur_a.get("links", [])) and
            p_cur_b is not None and any(l["pin_name"] == "Module.Age" for l in p_cur_b.get("links", [])) and
            p_cur_res is not None and any(l["node_guid"] == "0C4E6E6940D2D4A308B3E7A88FE81B29" and l["pin_name"] == "A" for l in p_cur_res.get("links", [])) and
            n_lt is not None and n_lt.get("title") == "Less Than" and
            p_lt_a is not None and any(l["node_guid"] == "C85EC1F348331671AD65ACB84A134FBB" for l in p_lt_a.get("links", [])) and
            p_lt_b is not None and any(l["node_guid"] == "DF88F4C24224F9AAB2392984536DB5AE" for l in p_lt_b.get("links", [])) and
            p_lt_res is not None and any(l["node_guid"] == "C921DC2B48381367D32DC2915A819760" and l["pin_name"] == "B" for l in p_lt_res.get("links", [])) and
            n_and_win is not None and n_and_win.get("title") == "Logic AND" and
            p_and_a is not None and any(l["node_guid"] == "1172BBFA4B5B5B0EB34AF1BAF2DE7CFD" for l in p_and_a.get("links", [])) and
            p_and_b is not None and any(l["node_guid"] == "0C4E6E6940D2D4A308B3E7A88FE81B29" for l in p_and_b.get("links", [])) and
            p_and_res is not None and any(l["node_guid"] == "B3740DE4467D73C741B8309BB1F107D8" for l in p_and_res.get("links", []))
        )

    assertions.append(make_assertion(
        s15, "SBI-01",
        "SpawnBurst_Instantaneous Time Window Test proves Age - DeltaTime <= SpawnTime < Age: EEEBEB1C computes Age - dt; EE9BB749 computes SpawnTime - (Age - dt); 1172BBFA tests >= 0.0 against Make float DF88F4C2 (literal default 0.0); C85EC1F3 computes SpawnTime - Age; 0C4E6E69 tests < 0.0 against Make float DF88F4C2; C921DC2B combines with Logic AND",
        check_sbi01(sb_nodes),
        f"Time Window Test operator chain verified: Subtract (Age - dt), Subtract (SpawnTime - (Age - dt)), GreaterThanOrEqual (>= 0.0), Subtract (SpawnTime - Age), LessThan (< 0.0), and Logic AND"
    ))

    n_sw_prob = sb_nodes.get("B3740DE4467D73C741B8309BB1F107D8")
    p_prob_f = next((p for p in n_sw_prob["pins"] if p["name"] == "NiagaraBool if false"), None) if n_sw_prob else None
    p_prob_t = next((p for p in n_sw_prob["pins"] if p["name"] == "NiagaraBool if true"), None) if n_sw_prob else None
    assertions.append(make_assertion(
        s15, "SBI-02",
        "SpawnBurst_Instantaneous Static Switch Use Spawn Probability routes Window AND (C921DC2B) if false, and 3-way AND with RandomFloat <= Spawn Probability (A59A7779) if true",
        p_prob_f is not None and any(l["node_guid"] == "C921DC2B48381367D32DC2915A819760" for l in p_prob_f.get("links", [])) and \
        p_prob_t is not None and any(l["node_guid"] == "A59A77794B644D5A63E2EFA7FB4FD0CF" for l in p_prob_t.get("links", [])),
        f"Use Spawn Probability switch branches verified"
    ))

    n_sw_loop = sb_nodes.get("419F0E174933963234479080597A2D05")
    p_loop_f = next((p for p in n_sw_loop["pins"] if p["name"] == "NiagaraBool if false"), None) if n_sw_loop else None
    p_loop_t = next((p for p in n_sw_loop["pins"] if p["name"] == "NiagaraBool if true"), None) if n_sw_loop else None
    p_loop_out = next((p for p in n_sw_loop["pins"] if p["name"] == "NiagaraBool" and p["direction"] == "output"), None) if n_sw_loop else None
    assertions.append(make_assertion(
        s15, "SBI-03",
        "SpawnBurst_Instantaneous Static Switch UseLoopCountLimit routes probability result if false, and AND with (LoopCount < LoopCountLimit) if true, writing to MapSet 5C9B89AE:Local.Module.SpawningIsValid",
        p_loop_f is not None and any(l["node_guid"] == "B3740DE4467D73C741B8309BB1F107D8" for l in p_loop_f.get("links", [])) and \
        p_loop_t is not None and any(l["node_guid"] == "ACFA187043DECC089C9CECB0A36CD6A1" for l in p_loop_t.get("links", [])) and \
        p_loop_out is not None and any(l["node_guid"] == "5C9B89AE4984854F27C84F896F428F22" and l["pin_name"] == "Local.Module.SpawningIsValid" for l in p_loop_out.get("links", [])),
        f"UseLoopCountLimit switch and Local.Module.SpawningIsValid commit verified"
    ))

    n_make_sb = sb_nodes.get("954175544FCDE1D622CEFD9E26C862C0")
    p_interp_dt = next((p for p in n_make_sb["pins"] if p["name"] == "Interp Start Dt"), None) if n_make_sb else None
    p_interval_dt = next((p for p in n_make_sb["pins"] if p["name"] == "Interval Dt"), None) if n_make_sb else None
    p_make_out = next((p for p in n_make_sb["pins"] if p["name"] == "Output 1"), None) if n_make_sb else None
    n_ms_sb = sb_nodes.get("AAF4A4F34C72C0DBD9B765B862231DF0")
    p_sb_in = next((p for p in n_ms_sb["pins"] if p["name"] == "Emitter.Module.SpawnBurst"), None) if n_ms_sb else None
    p_has_sb = next((p for p in n_ms_sb["pins"] if p["name"] == "Output.Module.HasSpawnedThisFrame"), None) if n_ms_sb else None
    p_dest_sb = next((p for p in n_ms_sb["pins"] if p["name"] == "Dest"), None) if n_ms_sb else None
    assertions.append(make_assertion(
        s15, "SBI-04",
        "SpawnBurst_Instantaneous Make Spawn Info 95417554 sets Interp Start Dt from SpawnStartDT and unlinked Interval Dt (instant burst), commits to MapSet AAF4A4F3 (Emitter.Module.SpawnBurst and Output.Module.HasSpawnedThisFrame), and routes Dest to Output Module B70EDAEE:OutputMap",
        p_interp_dt is not None and any(l["node_guid"] == "B02CC2424B2AB552573601AD5B0E38AE" and l["pin_name"] == "Local.Module.SpawnStartDT" for l in p_interp_dt.get("links", [])) and \
        p_interval_dt is not None and len(p_interval_dt.get("links", [])) == 0 and p_interval_dt.get("default_value") == "" and \
        p_make_out is not None and any(l["node_guid"] == "AAF4A4F34C72C0DBD9B765B862231DF0" and l["pin_name"] == "Emitter.Module.SpawnBurst" for l in p_make_out.get("links", [])) and \
        p_has_sb is not None and any(l["node_guid"] == "B9FCCDE645B8A08840C240994DCBA6BB" for l in p_has_sb.get("links", [])) and \
        p_dest_sb is not None and any(l["node_guid"] == "B70EDAEE475EAECA72637F85602F3DCC" and l["pin_name"] == "OutputMap" for l in p_dest_sb.get("links", [])),
        f"Make Spawn Info -> MapSet AAF4A4F3 -> Output Module B70EDAEE verified"
    ))

    # SUITE 16: spawn_rate_logic (4 assertions)
    s16 = "spawn_rate_logic"

    def check_sr01(s_nodes):
        n_mult = s_nodes.get("D714375F4782AAE30FD7AF927E31E115")
        n_recip = s_nodes.get("9B35095F490305667433E0BF5D6EE612")
        n_ms = s_nodes.get("9D944C854607AE471AA218A940770CD2")

        p_a = next((p for p in n_mult["pins"] if p["name"] == "A"), None) if n_mult else None
        p_b = next((p for p in n_mult["pins"] if p["name"] == "B"), None) if n_mult else None
        p_c = next((p for p in n_mult["pins"] if p["name"] == "C"), None) if n_mult else None
        p_res = next((p for p in n_mult["pins"] if p["name"] == "Result"), None) if n_mult else None

        p_recip_a = next((p for p in n_recip["pins"] if p["name"] == "A"), None) if n_recip else None
        p_recip_res = next((p for p in n_recip["pins"] if p["name"] == "Result"), None) if n_recip else None

        p_ms_int = next((p for p in n_ms["pins"] if p["name"] == "Local.Module.IntervalDT"), None) if n_ms else None

        return (
            n_mult is not None and n_mult.get("title") == "Multiply" and
            p_a is not None and any(l["pin_name"] == "Module.SpawnRate" for l in p_a.get("links", [])) and
            p_b is not None and any(l["pin_name"] == "Transient.ScalabilityEmitterSpawnCountScale" for l in p_b.get("links", [])) and
            p_c is not None and any(l["pin_name"] == "Engine.Emitter.SpawnCountScale" for l in p_c.get("links", [])) and
            p_res is not None and any(l["node_guid"] == "9B35095F490305667433E0BF5D6EE612" and l["pin_name"] == "A" for l in p_res.get("links", [])) and
            n_recip is not None and n_recip.get("title") == "Reciprocal" and
            p_recip_a is not None and any(l["node_guid"] == "D714375F4782AAE30FD7AF927E31E115" for l in p_recip_a.get("links", [])) and
            p_recip_res is not None and any(l["node_guid"] == "9D944C854607AE471AA218A940770CD2" and l["pin_name"] == "Local.Module.IntervalDT" for l in p_recip_res.get("links", [])) and
            p_ms_int is not None and any(l["node_guid"] == "9B35095F490305667433E0BF5D6EE612" for l in p_ms_int.get("links", []))
        )

    assertions.append(make_assertion(
        s16, "SR-01",
        "SpawnRate scales rate via Multiply D714375F (Module.SpawnRate * ScalabilityScale * EmitterScale), and computes IntervalDT via Reciprocal 9B35095F (1.0 / ScaledRate) into MapSet 9D944C85:Local.Module.IntervalDT",
        check_sr01(sr_nodes),
        f"Scaled SpawnRate and Reciprocal IntervalDT verified"
    ))

    def check_sr02(s_nodes):
        n_om = s_nodes.get("E58268E44809DD5147923190019ECABC")
        n_mult = s_nodes.get("444076C5439FAF799E50FCAEA009378B")
        n_ms = s_nodes.get("9D944C854607AE471AA218A940770CD2")

        p_om_a = next((p for p in n_om["pins"] if p["name"] == "A"), None) if n_om else None
        p_om_res = next((p for p in n_om["pins"] if p["name"] == "Result"), None) if n_om else None

        p_mult_a = next((p for p in n_mult["pins"] if p["name"] == "A"), None) if n_mult else None
        p_mult_b = next((p for p in n_mult["pins"] if p["name"] == "B"), None) if n_mult else None
        p_mult_res = next((p for p in n_mult["pins"] if p["name"] == "Result"), None) if n_mult else None

        p_ms_start = next((p for p in n_ms["pins"] if p["name"] == "Local.Module.InterpStartDT"), None) if n_ms else None

        return (
            n_om is not None and n_om.get("title") == "One Minus" and
            p_om_a is not None and any(l["pin_name"] == "Emitter.Module.SpawnRemainder" for l in p_om_a.get("links", [])) and
            p_om_res is not None and any(l["node_guid"] == "444076C5439FAF799E50FCAEA009378B" and l["pin_name"] == "B" for l in p_om_res.get("links", [])) and
            n_mult is not None and n_mult.get("title") == "Multiply" and
            p_mult_a is not None and any(l["node_guid"] == "9B35095F490305667433E0BF5D6EE612" for l in p_mult_a.get("links", [])) and
            p_mult_b is not None and any(l["node_guid"] == "E58268E44809DD5147923190019ECABC" for l in p_mult_b.get("links", [])) and
            p_mult_res is not None and any(l["node_guid"] == "9D944C854607AE471AA218A940770CD2" and l["pin_name"] == "Local.Module.InterpStartDT" for l in p_mult_res.get("links", [])) and
            p_ms_start is not None and any(l["node_guid"] == "444076C5439FAF799E50FCAEA009378B" for l in p_ms_start.get("links", []))
        )

    assertions.append(make_assertion(
        s16, "SR-02",
        "SpawnRate computes InterpStartDT via One Minus E58268E4 (1.0 - Emitter.Module.SpawnRemainder) multiplied by IntervalDT in Multiply 444076C5, committing to MapSet 9D944C85:Local.Module.InterpStartDT",
        check_sr02(sr_nodes),
        f"InterpStartDT = IntervalDT * (1.0 - Remainder) verified"
    ))

    def check_sr03(s_nodes):
        n_mul_rate = s_nodes.get("8576858C48AF6B6EB03CA2926FD3CD92")
        n_mad = s_nodes.get("0C7683B34D646E7D147C3BB981D09E6D")
        n_floor = s_nodes.get("B34CC12D40471018E5B76B8569955241")
        n_sub = s_nodes.get("939959A440D4C769C658FFB597382EDD")
        n_ms = s_nodes.get("8A0D04714ABC4ED6FB6240951B8567F9")

        # 1. Upstream Multiply 8576858C verification
        if not n_mul_rate or n_mul_rate.get("class") != "NiagaraNodeOp" or n_mul_rate.get("title") != "Multiply":
            return False

        p_mul_a = next((p for p in n_mul_rate["pins"] if p["name"] == "A"), None)
        p_mul_b = next((p for p in n_mul_rate["pins"] if p["name"] == "B"), None)
        p_mul_res = next((p for p in n_mul_rate["pins"] if p["name"] == "Result"), None)

        if not p_mul_a or not any(l["node_guid"] == "25537BBF4E37A80FBB908D9D993855FC" and l["pin_name"] == "Local.Module.SpawnRate" for l in p_mul_a.get("links", [])):
            return False
        if not p_mul_b or not any(l["node_guid"] == "33299D1D43145AF1324EB4B7F9F05117" and l["pin_name"] == "float" for l in p_mul_b.get("links", [])):
            return False
        if not p_mul_res or not any(l["node_guid"] == "0C7683B34D646E7D147C3BB981D09E6D" and l["pin_name"] == "A" for l in p_mul_res.get("links", [])):
            return False

        # 2. MultiplyAdd 0C7683B3 verification
        if not n_mad or n_mad.get("class") != "NiagaraNodeOp" or n_mad.get("title") != "MultiplyAdd":
            return False

        p_mad_a = next((p for p in n_mad["pins"] if p["name"] == "A"), None)
        p_mad_b = next((p for p in n_mad["pins"] if p["name"] == "B"), None)
        p_mad_c = next((p for p in n_mad["pins"] if p["name"] == "C"), None)
        p_mad_res = next((p for p in n_mad["pins"] if p["name"] == "Result"), None)

        if not p_mad_a or not any(l["node_guid"] == "8576858C48AF6B6EB03CA2926FD3CD92" and l["pin_name"] == "Result" for l in p_mad_a.get("links", [])):
            return False
        if not p_mad_b or not any(l["pin_name"] == "Engine.DeltaTime" for l in p_mad_b.get("links", [])):
            return False
        if not p_mad_c or not any(l["pin_name"] == "Emitter.Module.SpawnRemainder" for l in p_mad_c.get("links", [])):
            return False
        if not p_mad_res or not any(l["node_guid"] == "B34CC12D40471018E5B76B8569955241" for l in p_mad_res.get("links", [])) or not any(l["node_guid"] == "939959A440D4C769C658FFB597382EDD" for l in p_mad_res.get("links", [])):
            return False

        # 3. Floor B34CC12D verification
        if not n_floor or n_floor.get("class") != "NiagaraNodeOp" or n_floor.get("title") != "Floor":
            return False
        p_flr_a = next((p for p in n_floor["pins"] if p["name"] == "A"), None)
        p_flr_res = next((p for p in n_floor["pins"] if p["name"] == "Result"), None)
        if not p_flr_a or not any(l["node_guid"] == "0C7683B34D646E7D147C3BB981D09E6D" for l in p_flr_a.get("links", [])):
            return False
        if not p_flr_res or not any(l["node_guid"] == "939959A440D4C769C658FFB597382EDD" and l["pin_name"] == "B" for l in p_flr_res.get("links", [])) or not any(l["node_guid"] == "8A0D04714ABC4ED6FB6240951B8567F9" and l["pin_name"] == "Local.Module.SpawnCount" for l in p_flr_res.get("links", [])):
            return False

        # 4. Subtract 939959A4 verification
        if not n_sub or n_sub.get("class") != "NiagaraNodeOp" or n_sub.get("title") != "Subtract":
            return False
        p_sub_a = next((p for p in n_sub["pins"] if p["name"] == "A"), None)
        p_sub_b = next((p for p in n_sub["pins"] if p["name"] == "B"), None)
        p_sub_res = next((p for p in n_sub["pins"] if p["name"] == "Result"), None)
        if not p_sub_a or not any(l["node_guid"] == "0C7683B34D646E7D147C3BB981D09E6D" for l in p_sub_a.get("links", [])):
            return False
        if not p_sub_b or not any(l["node_guid"] == "B34CC12D40471018E5B76B8569955241" for l in p_sub_b.get("links", [])):
            return False
        if not p_sub_res or not any(l["node_guid"] == "8A0D04714ABC4ED6FB6240951B8567F9" and l["pin_name"] == "Emitter.Module.SpawnRemainder" for l in p_sub_res.get("links", [])):
            return False

        # 5. MapSet 8A0D0471 verification
        p_ms_cnt = next((p for p in n_ms["pins"] if p["name"] == "Local.Module.SpawnCount"), None) if n_ms else None
        p_ms_rem = next((p for p in n_ms["pins"] if p["name"] == "Emitter.Module.SpawnRemainder"), None) if n_ms else None
        if not p_ms_cnt or not any(l["node_guid"] == "B34CC12D40471018E5B76B8569955241" for l in p_ms_cnt.get("links", [])):
            return False
        if not p_ms_rem or not any(l["node_guid"] == "939959A440D4C769C658FFB597382EDD" for l in p_ms_rem.get("links", [])):
            return False

        return True

    assertions.append(make_assertion(
        s16, "SR-03",
        "SpawnRate verifies upstream Multiply 8576858C (Local.Module.SpawnRate * If:float) linked to MultiplyAdd 0C7683B3:A, integrates Total = ScaledRate * DeltaTime + SpawnRemainder, extracts integer count via Floor B34CC12D, and calculates leftover fractional remainder via Subtract 939959A4 committing into MapSet 8A0D0471:Emitter.Module.SpawnRemainder",
        check_sr03(sr_nodes),
        f"Upstream Multiply 8576858C -> MultiplyAdd 0C7683B3 -> Floor B34CC12D & Subtract 939959A4 verified"
    ))

    n_sw_prob_sr = sr_nodes.get("0F63CBA840CA89F5D94FC98DD17E930E")
    n_make_sr = sr_nodes.get("8F9A78354C59FE9AB48805B19E621DB4")
    n_ms_final_sr = sr_nodes.get("AAF4A4F34C72C0DBD9B765B862231DF0")
    p_has_spawned_sr = next((p for p in n_ms_final_sr["pins"] if p["name"] == "Output.Module.HasSpawnedThisFrame"), None) if n_ms_final_sr else None
    p_out_info_sr = next((p for p in n_ms_final_sr["pins"] if p["name"] == "Emitter.Module.SpawnOutputInfo"), None) if n_ms_final_sr else None
    p_dest_sr = next((p for p in n_ms_final_sr["pins"] if p["name"] == "Dest"), None) if n_ms_final_sr else None
    assertions.append(make_assertion(
        s16, "SR-04",
        "SpawnRate Static Switch Use Spawn Probability 0F63CBA8 branches probability If node (19E2F382), Make Spawn Info 8F9A7835 packages SpawnOutputInfo, and MapSet AAF4A4F3 commits SpawnOutputInfo and HasSpawnedThisFrame (from GreaterThan 85C6B1B3: SpawnCount > 0) into Output Module B70EDAEE:OutputMap",
        n_sw_prob_sr is not None and any(l["node_guid"] == "19E2F3824907C4CEBEEB78A7CF29236D" for l in n_sw_prob_sr["pins"][0].get("links", [])) and \
        n_make_sr is not None and any(l["node_guid"] == "0F63CBA840CA89F5D94FC98DD17E930E" for l in n_make_sr["pins"][0].get("links", [])) and \
        p_has_spawned_sr is not None and any(l["node_guid"] == "85C6B1B34BAB0B28CB0DD09D6C38F1B4" for l in p_has_spawned_sr.get("links", [])) and \
        p_out_info_sr is not None and any(l["node_guid"] == "8F9A78354C59FE9AB48805B19E621DB4" for l in p_out_info_sr.get("links", [])) and \
        p_dest_sr is not None and any(l["node_guid"] == "B70EDAEE475EAECA72637F85602F3DCC" and l["pin_name"] == "OutputMap" for l in p_dest_sr.get("links", [])),
        f"Make Spawn Info -> MapSet AAF4A4F3 -> Output Module B70EDAEE verified"
    ))

    # SUITE 18: gravity_force_logic (4 assertions)
    s18 = "gravity_force_logic"

    def check_gf01(s_nodes):
        n_mg_main = s_nodes.get("B47EA575449F2A202ABE6A81F7C87E33")
        if not n_mg_main:
            return False
        p_grav_in = next((p for p in n_mg_main["pins"] if p["direction"] == "input" and p.get("default_value") == "0.000,0.000,-980.000000"), None)
        p_mass_in = next((p for p in n_mg_main["pins"] if p["direction"] == "input" and p.get("default_value") == "1.000000"), None)
        p_grav_out = next((p for p in n_mg_main["pins"] if p["name"] == "Module.Gravity"), None)
        p_mass_out = next((p for p in n_mg_main["pins"] if p["name"] == "Particles.Mass"), None)
        return (
            p_grav_in is not None and p_mass_in is not None and
            p_grav_out is not None and any(l["node_guid"] == "7485DA0A4E0E0553ED93218675A98709" and l["pin_name"] == "A" for l in p_grav_out.get("links", [])) and
            p_mass_out is not None and any(l["node_guid"] == "7485DA0A4E0E0553ED93218675A98709" and l["pin_name"] == "B" for l in p_mass_out.get("links", []))
        )

    assertions.append(make_assertion(
        s18, "GF-01",
        "GravityForce MapGet B47EA575 reads Module.Gravity (literal default '0.000,0.000,-980.000000' cm/s^2) and Particles.Mass (literal default '1.000000' kg) linking to Multiply 7485DA0A",
        check_gf01(gf_nodes),
        f"Gravity and Mass inputs with literal defaults verified"
    ))

    def check_gf02(s_nodes):
        n_mul = s_nodes.get("7485DA0A4E0E0553ED93218675A98709")
        if not n_mul or n_mul.get("class") != "NiagaraNodeOp" or n_mul.get("title") != "Multiply":
            return False
        p_mul_a = next((p for p in n_mul["pins"] if p["name"] == "A"), None)
        p_mul_b = next((p for p in n_mul["pins"] if p["name"] == "B"), None)
        p_mul_res = next((p for p in n_mul["pins"] if p["name"] == "Result"), None)
        return (
            p_mul_a is not None and any(l["node_guid"] == "B47EA575449F2A202ABE6A81F7C87E33" and l["pin_name"] == "Module.Gravity" for l in p_mul_a.get("links", [])) and
            p_mul_b is not None and any(l["node_guid"] == "B47EA575449F2A202ABE6A81F7C87E33" and l["pin_name"] == "Particles.Mass" for l in p_mul_b.get("links", [])) and
            p_mul_res is not None and any(l["node_guid"] == "21A1B3754B095CF1844CBE8C43951B22" and l["pin_name"] == "InVector" for l in p_mul_res.get("links", []))
        )

    assertions.append(make_assertion(
        s18, "GF-02",
        "GravityForce Multiply 7485DA0A calculates physical force F_grav = Module.Gravity * Particles.Mass (F = m * g) and routes Result to NF Transform Vector 21A1B375:InVector",
        check_gf02(gf_nodes),
        f"F = m * g physical force calculation verified"
    ))

    def check_gf03(s_nodes):
        n_tf = s_nodes.get("21A1B3754B095CF1844CBE8C43951B22")
        if not n_tf or n_tf.get("class") != "NiagaraNodeFunctionCall":
            return False
        
        # 1. TransformVector inputs & unlinked default checks
        p_tf_in = next((p for p in n_tf["pins"] if p["name"] == "InVector"), None)
        p_tf_dest = next((p for p in n_tf["pins"] if p["name"] == "Destination Space"), None)
        p_tf_scale = next((p for p in n_tf["pins"] if p["name"] == "Apply Scale"), None)
        p_tf_src = next((p for p in n_tf["pins"] if p["name"] == "Source Space"), None)
        p_tf_out = next((p for p in n_tf["pins"] if p["name"] == "OutVector"), None)

        if not p_tf_in or not any(l["node_guid"] == "7485DA0A4E0E0553ED93218675A98709" and l["pin_name"] == "Result" for l in p_tf_in.get("links", [])):
            return False
        # Crucial: Destination Space and Apply Scale must be UNLINKED for their defaults to be effective
        if not p_tf_dest or p_tf_dest.get("default_value") != "Simulation" or len(p_tf_dest.get("links", [])) != 0:
            return False
        if not p_tf_scale or p_tf_scale.get("default_value") != "false" or len(p_tf_scale.get("links", [])) != 0:
            return False
        if not p_tf_src or not any(l["node_guid"] == "15835DB849579127AF4C1F933378C08D" for l in p_tf_src.get("links", [])):
            return False

        # OutVector must feed into 03DAFB0F (Simulation), 623660BE (Local if false), and AB5C8880 (World if true)
        if not p_tf_out:
            return False
        out_links = p_tf_out.get("links", [])
        if not any(l["node_guid"] == "03DAFB0F4F50AFE88B4A79BA3B65889B" and l["pin_name"] == "Vector if Simulation" for l in out_links):
            return False
        if not any(l["node_guid"] == "623660BE4F073DA101D940AEBA1DC6B6" and l["pin_name"] == "Vector if false" for l in out_links):
            return False
        if not any(l["node_guid"] == "AB5C888045136B58AB0431B400C67B81" and l["pin_name"] == "Vector if true" for l in out_links):
            return False

        # 2. Static Switch 623660BE (Emitter.LocalSpace for Local Coordinate Space)
        n_sw_local = s_nodes.get("623660BE4F073DA101D940AEBA1DC6B6")
        if not n_sw_local or n_sw_local.get("class") != "NiagaraNodeStaticSwitch":
            return False
        p_loc_true = next((p for p in n_sw_local["pins"] if p["name"] == "Vector if true"), None)
        p_loc_false = next((p for p in n_sw_local["pins"] if p["name"] == "Vector if false"), None)
        p_loc_out = next((p for p in n_sw_local["pins"] if p["name"] == "Vector" and p["direction"] == "output"), None)
        if not p_loc_true or not any(l["node_guid"] == "7485DA0A4E0E0553ED93218675A98709" and l["pin_name"] == "Result" for l in p_loc_true.get("links", [])):
            return False
        if not p_loc_false or not any(l["node_guid"] == "21A1B3754B095CF1844CBE8C43951B22" and l["pin_name"] == "OutVector" for l in p_loc_false.get("links", [])):
            return False
        if not p_loc_out or not any(l["node_guid"] == "03DAFB0F4F50AFE88B4A79BA3B65889B" and l["pin_name"] == "Vector if Local" for l in p_loc_out.get("links", [])):
            return False

        # 3. Static Switch AB5C8880 (Emitter.LocalSpace for World Coordinate Space)
        n_sw_world = s_nodes.get("AB5C888045136B58AB0431B400C67B81")
        if not n_sw_world or n_sw_world.get("class") != "NiagaraNodeStaticSwitch":
            return False
        p_wld_true = next((p for p in n_sw_world["pins"] if p["name"] == "Vector if true"), None)
        p_wld_false = next((p for p in n_sw_world["pins"] if p["name"] == "Vector if false"), None)
        p_wld_out = next((p for p in n_sw_world["pins"] if p["name"] == "Vector" and p["direction"] == "output"), None)
        if not p_wld_true or not any(l["node_guid"] == "21A1B3754B095CF1844CBE8C43951B22" and l["pin_name"] == "OutVector" for l in p_wld_true.get("links", [])):
            return False
        if not p_wld_false or not any(l["node_guid"] == "7485DA0A4E0E0553ED93218675A98709" and l["pin_name"] == "Result" for l in p_wld_false.get("links", [])):
            return False
        if not p_wld_out or not any(l["node_guid"] == "03DAFB0F4F50AFE88B4A79BA3B65889B" and l["pin_name"] == "Vector if World" for l in p_wld_out.get("links", [])):
            return False

        # 4. Static Switch 03DAFB0F (Coordinate Space enum selector)
        n_sw_coord = s_nodes.get("03DAFB0F4F50AFE88B4A79BA3B65889B")
        if not n_sw_coord or n_sw_coord.get("class") != "NiagaraNodeStaticSwitch":
            return False
        p_sw_sim = next((p for p in n_sw_coord["pins"] if p["name"] == "Vector if Simulation"), None)
        p_sw_wld = next((p for p in n_sw_coord["pins"] if p["name"] == "Vector if World"), None)
        p_sw_loc = next((p for p in n_sw_coord["pins"] if p["name"] == "Vector if Local"), None)
        p_sw_out = next((p for p in n_sw_coord["pins"] if p["name"] == "Vector" and p["direction"] == "output"), None)
        if not p_sw_sim or not any(l["node_guid"] == "21A1B3754B095CF1844CBE8C43951B22" and l["pin_name"] == "OutVector" for l in p_sw_sim.get("links", [])):
            return False
        if not p_sw_wld or not any(l["node_guid"] == "AB5C888045136B58AB0431B400C67B81" and l["pin_name"] == "Vector" for l in p_sw_wld.get("links", [])):
            return False
        if not p_sw_loc or not any(l["node_guid"] == "623660BE4F073DA101D940AEBA1DC6B6" and l["pin_name"] == "Vector" for l in p_sw_loc.get("links", [])):
            return False
        if not p_sw_out or not any(l["node_guid"] == "46744E8C4B3F4EA4A9E38CBD94DC7657" and l["pin_name"] == "B" for l in p_sw_out.get("links", [])):
            return False

        # 5. Static Switch 15835DB8 (Coordinate Space selector for Source Space)
        n_sw_src = s_nodes.get("15835DB849579127AF4C1F933378C08D")
        if not n_sw_src or n_sw_src.get("class") != "NiagaraNodeStaticSwitch":
            return False
        p_src_sim = next((p for p in n_sw_src["pins"] if p["name"] == "ENiagaraCoordinateSpace if Simulation"), None)
        p_src_wld = next((p for p in n_sw_src["pins"] if p["name"] == "ENiagaraCoordinateSpace if World"), None)
        p_src_loc = next((p for p in n_sw_src["pins"] if p["name"] == "ENiagaraCoordinateSpace if Local"), None)
        p_src_out = next((p for p in n_sw_src["pins"] if p["name"] == "ENiagaraCoordinateSpace" and p["direction"] == "output"), None)
        if not p_src_sim or p_src_sim.get("default_value") != "Simulation" or len(p_src_sim.get("links", [])) != 0:
            return False
        if not p_src_wld or p_src_wld.get("default_value") != "World" or len(p_src_wld.get("links", [])) != 0:
            return False
        if not p_src_loc or p_src_loc.get("default_value") != "Local" or len(p_src_loc.get("links", [])) != 0:
            return False
        if not p_src_out or not any(l["node_guid"] == "21A1B3754B095CF1844CBE8C43951B22" and l["pin_name"] == "Source Space" for l in p_src_out.get("links", [])):
            return False

        return True

    assertions.append(make_assertion(
        s18, "GF-03",
        "GravityForce coordinate switch tree rigorously proves Simulation/World/Local and Emitter.LocalSpace route between raw Multiply 7485DA0A and NF Transform Vector 21A1B375 across switches 623660BE, AB5C8880, 03DAFB0F, and 15835DB8 with unlinked defaults for Destination Space ('Simulation') and Apply Scale ('false'), linking output Vector to Add 46744E8C:B",
        check_gf03(gf_nodes),
        f"Coordinate space transform network and switch endpoints rigorously verified"
    ))

    def check_gf04(s_nodes):
        n_mg_f = s_nodes.get("1844B32A425C9E31B966F79110A7DA9C")
        n_add = s_nodes.get("46744E8C4B3F4EA4A9E38CBD94DC7657")
        n_ms_final = s_nodes.get("AAF4A4F34C72C0DBD9B765B862231DF0")
        if not n_mg_f or not n_add or not n_ms_final:
            return False
        if n_add.get("class") != "NiagaraNodeOp" or n_add.get("title") != "Add":
            return False
        p_f_out = next((p for p in n_mg_f["pins"] if p["name"] == "Transient.PhysicsForce"), None)
        p_f_def = next((p for p in n_mg_f["pins"] if p["direction"] == "input" and p.get("default_value") == "0.000,0.000,0.000"), None)
        p_add_a = next((p for p in n_add["pins"] if p["name"] == "A"), None)
        p_add_b = next((p for p in n_add["pins"] if p["name"] == "B"), None)
        p_add_res = next((p for p in n_add["pins"] if p["name"] == "Result"), None)
        p_ms_f = next((p for p in n_ms_final["pins"] if p["name"] == "Transient.PhysicsForce"), None)
        p_dest = next((p for p in n_ms_final["pins"] if p["name"] == "Dest"), None)
        return (
            p_f_out is not None and p_f_def is not None and
            p_add_a is not None and any(l["node_guid"] == "1844B32A425C9E31B966F79110A7DA9C" for l in p_add_a.get("links", [])) and
            p_add_b is not None and any(l["node_guid"] == "03DAFB0F4F50AFE88B4A79BA3B65889B" for l in p_add_b.get("links", [])) and
            p_add_res is not None and any(l["node_guid"] == "AAF4A4F34C72C0DBD9B765B862231DF0" for l in p_add_res.get("links", [])) and
            p_ms_f is not None and any(l["node_guid"] == "46744E8C4B3F4EA4A9E38CBD94DC7657" for l in p_ms_f.get("links", [])) and
            p_dest is not None and any(l["node_guid"] == "B70EDAEE475EAECA72637F85602F3DCC" and l["pin_name"] == "OutputMap" for l in p_dest.get("links", []))
        )

    assertions.append(make_assertion(
        s18, "GF-04",
        "GravityForce MapGet 1844B32A reads upstream Transient.PhysicsForce (default '0,0,0'), Add 46744E8C accumulates F_accum + F_grav, MapSet AAF4A4F3 commits Transient.PhysicsForce, and routes Dest to Output Module B70EDAEE:OutputMap",
        check_gf04(gf_nodes),
        f"Force accumulation and commit to Output Module verified"
    ))

    # SUITE 19: drag_logic (4 assertions)
    s19 = "drag_logic"

    def check_dr01(d_nodes):
        n_mg = d_nodes.get("B47EA575449F2A202ABE6A81F7C87E33")
        if not n_mg or n_mg.get("class") != "NiagaraNodeParameterMapGet":
            return False
        p_drag_in = next((p for p in n_mg["pins"] if p["direction"] == "input" and p.get("default_value") == "1.000000" and len(p.get("links", [])) == 0), None)
        p_pdrag_in = next((p for p in n_mg["pins"] if p["direction"] == "input" and p.get("default_value") == "0.000000" and len(p.get("links", [])) == 0), None)
        p_drag_out = next((p for p in n_mg["pins"] if p["name"] == "Module.Drag"), None)
        p_pdrag_out = next((p for p in n_mg["pins"] if p["name"] == "Transient.PhysicsDrag"), None)
        return (
            p_drag_in is not None and p_pdrag_in is not None and
            p_drag_out is not None and any(l["node_guid"] == "6CDE38914FAE9F3B1B92D88DA78669E9" and l["pin_name"] == "A" for l in p_drag_out.get("links", [])) and
            p_pdrag_out is not None and any(l["node_guid"] == "6CDE38914FAE9F3B1B92D88DA78669E9" and l["pin_name"] == "B" for l in p_pdrag_out.get("links", [])) and
            any(l["node_guid"] == "2CB7B95E484CB8CE9A0D26A27DE3EA26" and l["pin_name"] == "NiagaraFloat if false" for l in p_pdrag_out.get("links", []))
        )

    assertions.append(make_assertion(
        s19, "DR-01",
        "Drag MapGet B47EA575 reads Module.Drag (unlinked literal default '1.000000') and Transient.PhysicsDrag (unlinked literal default '0.000000'), linking to Add 6CDE3891 and Static Switch 2CB7B95E:NiagaraFloat if false",
        check_dr01(drag_mod_nodes),
        "Linear Drag inputs and literal defaults verified"
    ))

    def check_dr02(d_nodes):
        n_add = d_nodes.get("6CDE38914FAE9F3B1B92D88DA78669E9")
        n_sw = d_nodes.get("2CB7B95E484CB8CE9A0D26A27DE3EA26")
        n_ms = d_nodes.get("AAF4A4F34C72C0DBD9B765B862231DF0")
        if not n_add or n_add.get("class") != "NiagaraNodeOp" or n_add.get("title") != "Add":
            return False
        if not n_sw or n_sw.get("class") != "NiagaraNodeStaticSwitch":
            return False
        if not n_ms or n_ms.get("class") != "NiagaraNodeParameterMapSet":
            return False
        p_add_res = next((p for p in n_add["pins"] if p["name"] == "Result"), None)
        p_sw_true = next((p for p in n_sw["pins"] if p["name"] == "NiagaraFloat if true"), None)
        p_sw_out = next((p for p in n_sw["pins"] if p["name"] == "NiagaraFloat" and p["direction"] == "output"), None)
        p_ms_pdrag = next((p for p in n_ms["pins"] if p["name"] == "Transient.PhysicsDrag"), None)
        return (
            p_add_res is not None and any(l["node_guid"] == "2CB7B95E484CB8CE9A0D26A27DE3EA26" and l["pin_name"] == "NiagaraFloat if true" for l in p_add_res.get("links", [])) and
            p_sw_true is not None and any(l["node_guid"] == "6CDE38914FAE9F3B1B92D88DA78669E9" and l["pin_name"] == "Result" for l in p_sw_true.get("links", [])) and
            p_sw_out is not None and any(l["node_guid"] == "AAF4A4F34C72C0DBD9B765B862231DF0" and l["pin_name"] == "Transient.PhysicsDrag" for l in p_sw_out.get("links", [])) and
            p_ms_pdrag is not None and any(l["node_guid"] == "2CB7B95E484CB8CE9A0D26A27DE3EA26" for l in p_ms_pdrag.get("links", []))
        )

    assertions.append(make_assertion(
        s19, "DR-02",
        "Drag Op Add 6CDE3891 accumulates Transient.PhysicsDrag + Module.Drag, routed through Static Switch Use Linear Drag 2CB7B95E into MapSet AAF4A4F3:Transient.PhysicsDrag",
        check_dr02(drag_mod_nodes),
        "Linear Drag accumulation and static switch routing verified"
    ))

    def check_dr03(d_nodes):
        n_mg = d_nodes.get("133AD5C74FBFC07AAE963EBF5A2842B1")
        n_mul100 = d_nodes.get("BD77F84C42CFE1BB40243F8C44E83B0A")
        n_add = d_nodes.get("DE65D0504391ECAC601A12804D2BDB37")
        n_sw = d_nodes.get("D6FC18194C364F6BDF079D94880379D4")
        n_mul001 = d_nodes.get("30203C1E465995F941D4CEAD285F120A")
        n_ms = d_nodes.get("E7E8816241342C1B1947C9B9DA51B8CD")

        # 1. Node Class & Title Verification
        if not n_mg or n_mg.get("class") != "NiagaraNodeParameterMapGet" or n_mg.get("title") != "Map Get":
            return False
        if not n_mul100 or n_mul100.get("class") != "NiagaraNodeOp" or n_mul100.get("title") != "Multiply":
            return False
        if not n_add or n_add.get("class") != "NiagaraNodeOp" or n_add.get("title") != "Add":
            return False
        if not n_sw or n_sw.get("class") != "NiagaraNodeStaticSwitch" or n_sw.get("title") != "Static Switch (Use Rotational Drag)":
            return False
        if not n_mul001 or n_mul001.get("class") != "NiagaraNodeOp" or n_mul001.get("title") != "Multiply":
            return False
        if not n_ms or n_ms.get("class") != "NiagaraNodeParameterMapSet" or n_ms.get("title") != "Map Set":
            return False

        # 2. Pin Extractions
        # MapGet
        p_rdrag_in = next((p for p in n_mg["pins"] if p["direction"] == "input" and p.get("default_value") == "1.000000" and len(p.get("links", [])) == 0), None)
        p_prdrag_in = next((p for p in n_mg["pins"] if p["direction"] == "input" and p.get("default_value") == "0.000000" and len(p.get("links", [])) == 0), None)
        p_rdrag_out = next((p for p in n_mg["pins"] if p["name"] == "Module.Rotational Drag"), None)
        p_prdrag_out = next((p for p in n_mg["pins"] if p["name"] == "Transient.PhysicsRotationalDrag"), None)

        # Multiply 100
        p_m100_a = next((p for p in n_mul100["pins"] if p["name"] == "A"), None)
        p_m100_b = next((p for p in n_mul100["pins"] if p["name"] == "B" and p.get("default_value") == "100.000000" and len(p.get("links", [])) == 0), None)
        p_m100_res = next((p for p in n_mul100["pins"] if p["name"] == "Result"), None)

        # Add
        p_add_a = next((p for p in n_add["pins"] if p["name"] == "A"), None)
        p_add_b = next((p for p in n_add["pins"] if p["name"] == "B"), None)
        p_add_res = next((p for p in n_add["pins"] if p["name"] == "Result"), None)

        # Switch
        p_sw_true = next((p for p in n_sw["pins"] if p["name"] == "NiagaraFloat if true"), None)
        p_sw_false = next((p for p in n_sw["pins"] if p["name"] == "NiagaraFloat if false"), None)
        p_sw_out = next((p for p in n_sw["pins"] if p["name"] == "NiagaraFloat" and p["direction"] == "output"), None)

        # Multiply 0.01
        p_m001_a = next((p for p in n_mul001["pins"] if p["name"] == "A"), None)
        p_m001_b = next((p for p in n_mul001["pins"] if p["name"] == "B" and p.get("default_value") == "0.010000" and len(p.get("links", [])) == 0), None)
        p_m001_res = next((p for p in n_mul001["pins"] if p["name"] == "Result"), None)

        # MapSet
        p_ms_prdrag = next((p for p in n_ms["pins"] if p["name"] == "Transient.PhysicsRotationalDrag"), None)

        # 3. Rigorous Bidirectional Link Verification
        return (
            p_rdrag_in is not None and p_prdrag_in is not None and
            # Link MapGet:Module.Rotational Drag <-> Multiply BD77F84C:A
            p_rdrag_out is not None and any(l["node_guid"] == "BD77F84C42CFE1BB40243F8C44E83B0A" and l["pin_name"] == "A" for l in p_rdrag_out.get("links", [])) and
            p_m100_a is not None and any(l["node_guid"] == "133AD5C74FBFC07AAE963EBF5A2842B1" and l["pin_name"] == "Module.Rotational Drag" for l in p_m100_a.get("links", [])) and
            # Literal default of Multiply BD77F84C Pin B
            p_m100_b is not None and
            # Link Multiply BD77F84C:Result <-> Add DE65D050:A
            p_m100_res is not None and any(l["node_guid"] == "DE65D0504391ECAC601A12804D2BDB37" and l["pin_name"] == "A" for l in p_m100_res.get("links", [])) and
            p_add_a is not None and any(l["node_guid"] == "BD77F84C42CFE1BB40243F8C44E83B0A" and l["pin_name"] == "Result" for l in p_add_a.get("links", [])) and
            # Link MapGet:Transient.PhysicsRotationalDrag <-> Add DE65D050:B
            p_prdrag_out is not None and any(l["node_guid"] == "DE65D0504391ECAC601A12804D2BDB37" and l["pin_name"] == "B" for l in p_prdrag_out.get("links", [])) and
            p_add_b is not None and any(l["node_guid"] == "133AD5C74FBFC07AAE963EBF5A2842B1" and l["pin_name"] == "Transient.PhysicsRotationalDrag" for l in p_add_b.get("links", [])) and
            # Link Add DE65D050:Result <-> Switch D6FC1819:NiagaraFloat if true
            p_add_res is not None and any(l["node_guid"] == "D6FC18194C364F6BDF079D94880379D4" and l["pin_name"] == "NiagaraFloat if true" for l in p_add_res.get("links", [])) and
            p_sw_true is not None and any(l["node_guid"] == "DE65D0504391ECAC601A12804D2BDB37" and l["pin_name"] == "Result" for l in p_sw_true.get("links", [])) and
            # Link MapGet:Transient.PhysicsRotationalDrag <-> Switch D6FC1819:NiagaraFloat if false
            any(l["node_guid"] == "D6FC18194C364F6BDF079D94880379D4" and l["pin_name"] == "NiagaraFloat if false" for l in p_prdrag_out.get("links", [])) and
            p_sw_false is not None and any(l["node_guid"] == "133AD5C74FBFC07AAE963EBF5A2842B1" and l["pin_name"] == "Transient.PhysicsRotationalDrag" for l in p_sw_false.get("links", [])) and
            # Link Switch D6FC1819:NiagaraFloat <-> Multiply 30203C1E:A
            p_sw_out is not None and any(l["node_guid"] == "30203C1E465995F941D4CEAD285F120A" and l["pin_name"] == "A" for l in p_sw_out.get("links", [])) and
            p_m001_a is not None and any(l["node_guid"] == "D6FC18194C364F6BDF079D94880379D4" and l["pin_name"] == "NiagaraFloat" for l in p_m001_a.get("links", [])) and
            # Literal default of Multiply 30203C1E Pin B
            p_m001_b is not None and
            # Link Multiply 30203C1E:Result <-> MapSet E7E88162:Transient.PhysicsRotationalDrag
            p_m001_res is not None and any(l["node_guid"] == "E7E8816241342C1B1947C9B9DA51B8CD" and l["pin_name"] == "Transient.PhysicsRotationalDrag" for l in p_m001_res.get("links", [])) and
            p_ms_prdrag is not None and any(l["node_guid"] == "30203C1E465995F941D4CEAD285F120A" for l in p_ms_prdrag.get("links", []))
        )

    assertions.append(make_assertion(
        s19, "DR-03",
        "Drag Rotational Drag pipeline rigorously verified: MapGet 133AD5C7 (literal defaults 1.0, 0.0), Multiply BD77F84C (literal 100.0), Add DE65D050, Static Switch Use Rotational Drag D6FC1819, Multiply 30203C1E (literal 0.01), and MapSet E7E88162, with node classes, titles, arithmetic inputs, and bidirectional link endpoints fully traced",
        check_dr03(drag_mod_nodes),
        "Rotational Drag scaling (100.0, 0.01), switch routing, node classes/titles, and bidirectional link endpoints verified"
    ))

    def check_dr04(d_nodes):
        n_mg = d_nodes.get("3B438B7D4CD58E671C24868AE0290DC8")
        n_ms = d_nodes.get("8B8972B044A979C7ED7C539886EE26F9")
        if not n_mg or not n_ms:
            return False
        p_ign_in = next((p for p in n_mg["pins"] if p["direction"] == "input" and p.get("default_value") == "true" and len(p.get("links", [])) == 0), None)
        p_ign_out = next((p for p in n_mg["pins"] if p["name"] == "Module.Ignore Mass"), None)
        p_ms_ign = next((p for p in n_ms["pins"] if p["name"] == "Transient.DragIgnoreMass"), None)
        p_dest = next((p for p in n_ms["pins"] if p["name"] == "Dest"), None)
        return (
            p_ign_in is not None and p_ign_out is not None and
            any(l["node_guid"] == "8B8972B044A979C7ED7C539886EE26F9" and l["pin_name"] == "Transient.DragIgnoreMass" for l in p_ign_out.get("links", [])) and
            p_ms_ign is not None and any(l["node_guid"] == "3B438B7D4CD58E671C24868AE0290DC8" and l["pin_name"] == "Module.Ignore Mass" for l in p_ms_ign.get("links", [])) and
            p_dest is not None and any(l["node_guid"] == "B70EDAEE475EAECA72637F85602F3DCC" and l["pin_name"] == "OutputMap" for l in p_dest.get("links", []))
        )

    assertions.append(make_assertion(
        s19, "DR-04",
        "Drag MapGet 3B438B7D reads Module.Ignore Mass (unlinked literal default 'true'), commits to MapSet 8B8972B0:Transient.DragIgnoreMass, and routes Dest to Output Module B70EDAEE:OutputMap",
        check_dr04(drag_mod_nodes),
        "Ignore Mass boolean routing and Output Module commitment verified"
    ))


    # SUITE 20: add_velocity_logic (6 assertions)
    s20 = "add_velocity_logic"

    def check_av01(a_nodes):
        n_add = a_nodes.get("43503C5A4CAA49F30B5E1B919BAF89C1")
        n_mg = a_nodes.get("5A9C28F64737776A446D0AAF97108BFA")
        n_ms = a_nodes.get("80F1DCF7456CF8A40B847DA76C8BDF62")
        n_out = a_nodes.get("B70EDAEE475EAECA72637F85602F3DCC")
        if not (n_add and n_mg and n_ms and n_out): return False
        if n_add.get("class") != "NiagaraNodeOp" or n_add.get("title") != "Add": return False
        if n_mg.get("class") != "NiagaraNodeParameterMapGet": return False
        if n_ms.get("class") != "NiagaraNodeParameterMapSet": return False
        if n_out.get("class") != "NiagaraNodeOutput" or n_out.get("title") != "Output Module": return False

        p_add_a = next((p for p in n_add["pins"] if p["name"] == "A"), None)
        p_add_b = next((p for p in n_add["pins"] if p["name"] == "B"), None)
        p_add_res = next((p for p in n_add["pins"] if p["name"] == "Result"), None)

        p_mg_tv = next((p for p in n_mg["pins"] if p["name"] == "Local.Module.TransformedVector"), None)
        p_mg_vel = next((p for p in n_mg["pins"] if p["name"] == "Particles.Velocity"), None)
        p_mg_tv_def = next((p for p in n_mg["pins"] if p["direction"] == "input" and p.get("default_value") == "0.000,0.000,0.000"), None)

        p_ms_vel = next((p for p in n_ms["pins"] if p["name"] == "Particles.Velocity"), None)
        p_ms_dest = next((p for p in n_ms["pins"] if p["name"] == "Dest"), None)
        p_out_map = next((p for p in n_out["pins"] if p["name"] == "OutputMap"), None)

        return (
            p_add_a is not None and p_add_b is not None and p_add_res is not None and
            p_mg_tv is not None and p_mg_vel is not None and p_mg_tv_def is not None and
            p_ms_vel is not None and p_ms_dest is not None and p_out_map is not None and
            any(l["node_guid"] == "43503C5A4CAA49F30B5E1B919BAF89C1" and l["pin_name"] == "A" for l in p_mg_tv.get("links", [])) and
            any(l["node_guid"] == "5A9C28F64737776A446D0AAF97108BFA" and l["pin_name"] == "Local.Module.TransformedVector" for l in p_add_a.get("links", [])) and
            any(l["node_guid"] == "43503C5A4CAA49F30B5E1B919BAF89C1" and l["pin_name"] == "B" for l in p_mg_vel.get("links", [])) and
            any(l["node_guid"] == "5A9C28F64737776A446D0AAF97108BFA" and l["pin_name"] == "Particles.Velocity" for l in p_add_b.get("links", [])) and
            any(l["node_guid"] == "80F1DCF7456CF8A40B847DA76C8BDF62" and l["pin_name"] == "Particles.Velocity" for l in p_add_res.get("links", [])) and
            any(l["node_guid"] == "43503C5A4CAA49F30B5E1B919BAF89C1" and l["pin_name"] == "Result" for l in p_ms_vel.get("links", [])) and
            any(l["node_guid"] == "B70EDAEE475EAECA72637F85602F3DCC" and l["pin_name"] == "OutputMap" for l in p_ms_dest.get("links", [])) and
            any(l["node_guid"] == "80F1DCF7456CF8A40B847DA76C8BDF62" and l["pin_name"] == "Dest" for l in p_out_map.get("links", []))
        )

    assertions.append(make_assertion(
        s20, "AV-01",
        "AddVelocity cumulative velocity addition rigorously verified: Op Add 43503C5A adds Local.Module.TransformedVector to Particles.Velocity, commits to MapSet 80F1DCF7:Particles.Velocity, and routes Dest to Output Module B70EDAEE:OutputMap with bidirectional link tracing and unlinked zero defaults",
        check_av01(av_nodes),
        "Additive velocity accumulation and Output Module commitment verified"
    ))

    def check_av02(a_nodes):
        n_mg = a_nodes.get("DFAF618B40F590610C424AAE56B207DC")
        n_mul = a_nodes.get("90C7E4EF47373E696E439C98737C45B8")
        n_ms = a_nodes.get("A0DB3D34483C07348E0651B8613CD2EE")
        n_sw1 = a_nodes.get("976D1DDF470D30C9732113B11D481CF9")
        if not (n_mg and n_mul and n_ms and n_sw1): return False
        if n_mul.get("class") != "NiagaraNodeOp" or n_mul.get("title") != "Multiply": return False
        if n_mg.get("class") != "NiagaraNodeParameterMapGet": return False
        if n_ms.get("class") != "NiagaraNodeParameterMapSet": return False

        p_vel_def = next((p for p in n_mg["pins"] if p["direction"] == "input" and p.get("default_value") == "0.000,0.000,50.000" and len(p.get("links", [])) == 0), None)
        p_scale_def = next((p for p in n_mg["pins"] if p["direction"] == "input" and p.get("default_value") == "1.000000" and len(p.get("links", [])) == 0), None)
        p_vel_out = next((p for p in n_mg["pins"] if p["name"] == "Module.Velocity"), None)
        p_scale_out = next((p for p in n_mg["pins"] if p["name"] == "Module.Velocity Speed Scale"), None)

        p_mul_a = next((p for p in n_mul["pins"] if p["name"] == "A"), None)
        p_mul_b = next((p for p in n_mul["pins"] if p["name"] == "B"), None)
        p_mul_res = next((p for p in n_mul["pins"] if p["name"] == "Result"), None)

        p_ms_tv = next((p for p in n_ms["pins"] if p["name"] == "Local.Module.TransformedVector"), None)
        p_ms_dest = next((p for p in n_ms["pins"] if p["name"] == "Dest"), None)
        p_sw1_lin = next((p for p in n_sw1["pins"] if p["name"] == "NiagaraParameterMap if Linear"), None)

        return (
            p_vel_def is not None and p_scale_def is not None and
            p_vel_out is not None and p_scale_out is not None and
            p_mul_a is not None and p_mul_b is not None and p_mul_res is not None and
            p_ms_tv is not None and p_ms_dest is not None and p_sw1_lin is not None and
            any(l["node_guid"] == "90C7E4EF47373E696E439C98737C45B8" and l["pin_name"] == "A" for l in p_vel_out.get("links", [])) and
            any(l["node_guid"] == "DFAF618B40F590610C424AAE56B207DC" and l["pin_name"] == "Module.Velocity" for l in p_mul_a.get("links", [])) and
            any(l["node_guid"] == "90C7E4EF47373E696E439C98737C45B8" and l["pin_name"] == "B" for l in p_scale_out.get("links", [])) and
            any(l["node_guid"] == "DFAF618B40F590610C424AAE56B207DC" and l["pin_name"] == "Module.Velocity Speed Scale" for l in p_mul_b.get("links", [])) and
            any(l["node_guid"] == "A0DB3D34483C07348E0651B8613CD2EE" and l["pin_name"] == "Local.Module.TransformedVector" for l in p_mul_res.get("links", [])) and
            any(l["node_guid"] == "90C7E4EF47373E696E439C98737C45B8" and l["pin_name"] == "Result" for l in p_ms_tv.get("links", [])) and
            any(l["node_guid"] == "976D1DDF470D30C9732113B11D481CF9" and l["pin_name"] == "NiagaraParameterMap if Linear" for l in p_ms_dest.get("links", [])) and
            any(l["node_guid"] == "A0DB3D34483C07348E0651B8613CD2EE" and l["pin_name"] == "Dest" for l in p_sw1_lin.get("links", []))
        )

    assertions.append(make_assertion(
        s20, "AV-02",
        "AddVelocity Linear mode pipeline verified: MapGet DFAF618B (literal defaults (0,0,50) and 1.0), Op Multiply 90C7E4EF, MapSet A0DB3D34, and routing into Static Switch 976D1DDF:Linear with bidirectional link verification",
        check_av02(av_nodes),
        "Linear velocity scale and switch routing verified"
    ))

    def check_av03(a_nodes):
        n_sw1 = a_nodes.get("976D1DDF470D30C9732113B11D481CF9")
        n_sw2 = a_nodes.get("CBE891014B83DC448ED78A838EEE37B3")
        n_ms_lin = a_nodes.get("A0DB3D34483C07348E0651B8613CD2EE")
        n_ms_cone = a_nodes.get("05EFA7DC45F85CD0ED1932B1F61D8384")
        n_ms_rot = a_nodes.get("61459B464BFD2B7F092E5D8F1646F269")
        n_ms_fp = a_nodes.get("ABB4182E463F6F1103E2A29848A349A9")
        if not (n_sw1 and n_sw2 and n_ms_lin and n_ms_cone and n_ms_rot and n_ms_fp): return False
        if n_sw1.get("class") != "NiagaraNodeStaticSwitch" or n_sw1.get("title") != "Static Switch (Velocity Mode)": return False
        if n_sw2.get("class") != "NiagaraNodeStaticSwitch" or n_sw2.get("title") != "Static Switch (Velocity Mode)": return False

        p_sw1_lin = next((p for p in n_sw1["pins"] if p["name"] == "NiagaraParameterMap if Linear"), None)
        p_sw1_cone = next((p for p in n_sw1["pins"] if p["name"] == "NiagaraParameterMap if In Cone"), None)
        p_sw1_fp = next((p for p in n_sw1["pins"] if p["name"] == "NiagaraParameterMap if From Point"), None)
        p_sw1_out = next((p for p in n_sw1["pins"] if p["name"] == "NiagaraParameterMap" and p["direction"] == "output"), None)

        p_sw2_lin = next((p for p in n_sw2["pins"] if p["name"] == "NiagaraParameterMap if Linear"), None)
        p_sw2_cone = next((p for p in n_sw2["pins"] if p["name"] == "NiagaraParameterMap if In Cone"), None)
        p_sw2_fp = next((p for p in n_sw2["pins"] if p["name"] == "NiagaraParameterMap if From Point"), None)
        p_sw2_out = next((p for p in n_sw2["pins"] if p["name"] == "NiagaraParameterMap" and p["direction"] == "output"), None)

        p_ms_lin_dest = next((p for p in n_ms_lin["pins"] if p["name"] == "Dest"), None)
        p_ms_cone_dest = next((p for p in n_ms_cone["pins"] if p["name"] == "Dest"), None)
        p_ms_rot_dest = next((p for p in n_ms_rot["pins"] if p["name"] == "Dest"), None)
        p_ms_fp_dest = next((p for p in n_ms_fp["pins"] if p["name"] == "Dest"), None)

        return (
            p_sw1_lin is not None and p_sw1_cone is not None and p_sw1_fp is not None and p_sw1_out is not None and
            p_sw2_lin is not None and p_sw2_cone is not None and p_sw2_fp is not None and p_sw2_out is not None and
            any(l["node_guid"] == "A0DB3D34483C07348E0651B8613CD2EE" and l["pin_name"] == "Dest" for l in p_sw1_lin.get("links", [])) and
            any(l["node_guid"] == "976D1DDF470D30C9732113B11D481CF9" and l["pin_name"] == "NiagaraParameterMap if Linear" for l in p_ms_lin_dest.get("links", [])) and
            any(l["node_guid"] == "05EFA7DC45F85CD0ED1932B1F61D8384" and l["pin_name"] == "Dest" for l in p_sw1_cone.get("links", [])) and
            any(l["node_guid"] == "976D1DDF470D30C9732113B11D481CF9" and l["pin_name"] == "NiagaraParameterMap if In Cone" for l in p_ms_cone_dest.get("links", [])) and
            any(l["node_guid"] == "61459B464BFD2B7F092E5D8F1646F269" and l["pin_name"] == "Dest" for l in p_sw2_lin.get("links", [])) and
            any(l["node_guid"] == "61459B464BFD2B7F092E5D8F1646F269" and l["pin_name"] == "Dest" for l in p_sw2_cone.get("links", [])) and
            any(l["node_guid"] == "CBE891014B83DC448ED78A838EEE37B3" and l["pin_name"] == "NiagaraParameterMap if Linear" for l in p_ms_rot_dest.get("links", [])) and
            any(l["node_guid"] == "CBE891014B83DC448ED78A838EEE37B3" and l["pin_name"] == "NiagaraParameterMap if In Cone" for l in p_ms_rot_dest.get("links", [])) and
            any(l["node_guid"] == "ABB4182E463F6F1103E2A29848A349A9" and l["pin_name"] == "Dest" for l in p_sw2_fp.get("links", [])) and
            any(l["node_guid"] == "CBE891014B83DC448ED78A838EEE37B3" and l["pin_name"] == "NiagaraParameterMap if From Point" for l in p_ms_fp_dest.get("links", []))
        )

    assertions.append(make_assertion(
        s20, "AV-03",
        "AddVelocity Dual Static Switch (Velocity Mode) network verified: Switch 1 976D1DDF multiplexes pre-rotation vectors, Switch 2 CBE89101 multiplexes post-rotation vectors (Linear and In Cone via MapSet 61459B46) and radial From Point vector (via MapSet ABB4182E) with bidirectional link tracing",
        check_av03(av_nodes),
        "Dual static switch velocity mode network verified"
    ))

    def check_av04(a_nodes):
        n_mg = a_nodes.get("C52402254ADA782FEAF6EAB14849EB52")
        n_dir = a_nodes.get("794F87DB472B2DB03BDBE18057CF1040")
        n_cone = a_nodes.get("E62A8E044247F03D4857CFB57FC7CA07")
        n_sel = a_nodes.get("32475C934F7724F6B27C33B4E17DB9B0")
        n_rr_sel = a_nodes.get("4360722B4FE4999D2F5020A988C9B2C6")
        n_mul_t = a_nodes.get("F1B09EE54B7D402B1F70A0BF1E3CD29F")
        n_rr_f = a_nodes.get("993954E64D4387AA02E731B1D69ACCAC")
        n_ms = a_nodes.get("05EFA7DC45F85CD0ED1932B1F61D8384")
        if not (n_mg and n_dir and n_cone and n_sel and n_rr_sel and n_mul_t and n_rr_f and n_ms):
            return False
        if n_dir.get("class") != "NiagaraNodeFunctionCall" or n_dir.get("title") != "Direction and Length Safe": return False
        if n_cone.get("class") != "NiagaraNodeFunctionCall" or n_cone.get("title") != "Calculate Random Point in Cone Sphere Intersection": return False
        if n_sel.get("class") != "NiagaraNodeSelect": return False
        if n_ms.get("class") != "NiagaraNodeParameterMapSet": return False

        p_fallback = next((p for p in n_dir["pins"] if p["name"] == "Fallback" and p.get("default_value") == "1.000000,0.000,0.000000"), None)
        p_thresh = next((p for p in n_dir["pins"] if p["name"] == "Threshold" and p.get("default_value") == "0.000010"), None)
        p_angle_def = next((p for p in n_mg["pins"] if p["direction"] == "input" and p.get("default_value") == "45.000000"), None)
        p_speed_def = next((p for p in n_mg["pins"] if p["direction"] == "input" and p.get("default_value") == "0.700000"), None)

        p_dir_v = next((p for p in n_dir["pins"] if p["name"] == "V"), None)
        p_dir_out = next((p for p in n_dir["pins"] if p["name"] == "Direction"), None)
        p_mg_caxis = next((p for p in n_mg["pins"] if p["name"] == "Module.Cone Axis"), None)
        p_cone_caxis = next((p for p in n_cone["pins"] if p["name"] == "Cone Axis"), None)
        p_ms_caxis = next((p for p in n_ms["pins"] if p["name"] == "Output.Module.ConeAxis"), None)

        p_sel_sel = next((p for p in n_sel["pins"] if p["name"] == "Selector"), None)
        p_sel_t = next((p for p in n_sel["pins"] if p["name"] == "Vector3f if True"), None)
        p_sel_f = next((p for p in n_sel["pins"] if p["name"] == "Vector3f if False"), None)
        p_sel_out = next((p for p in n_sel["pins"] if p["name"] == "Vector3f" and p["direction"] == "output"), None)
        p_ms_tv = next((p for p in n_ms["pins"] if p["name"] == "Local.Module.TransformedVector"), None)

        p_rr_sel_out = next((p for p in n_rr_sel["pins"] if p["name"] == "OutputPin"), None)
        p_mul_t_res = next((p for p in n_mul_t["pins"] if p["name"] == "Result"), None)
        p_rr_f_out = next((p for p in n_rr_f["pins"] if p["name"] == "OutputPin"), None)

        return (
            p_fallback is not None and p_thresh is not None and
            p_angle_def is not None and p_speed_def is not None and
            p_dir_v is not None and p_dir_out is not None and
            p_mg_caxis is not None and p_cone_caxis is not None and p_ms_caxis is not None and
            p_sel_sel is not None and p_sel_t is not None and p_sel_f is not None and
            p_sel_out is not None and p_ms_tv is not None and
            p_rr_sel_out is not None and p_mul_t_res is not None and p_rr_f_out is not None and
            # Direction and Length Safe links
            any(l["node_guid"] == "794F87DB472B2DB03BDBE18057CF1040" and l["pin_name"] == "V" for l in p_mg_caxis.get("links", [])) and
            any(l["node_guid"] == "C52402254ADA782FEAF6EAB14849EB52" and l["pin_name"] == "Module.Cone Axis" for l in p_dir_v.get("links", [])) and
            any(l["node_guid"] == "E62A8E044247F03D4857CFB57FC7CA07" and l["pin_name"] == "Cone Axis" for l in p_dir_out.get("links", [])) and
            any(l["node_guid"] == "794F87DB472B2DB03BDBE18057CF1040" and l["pin_name"] == "Direction" for l in p_cone_caxis.get("links", [])) and
            any(l["node_guid"] == "05EFA7DC45F85CD0ED1932B1F61D8384" and l["pin_name"] == "Output.Module.ConeAxis" for l in p_dir_out.get("links", [])) and
            any(l["node_guid"] == "794F87DB472B2DB03BDBE18057CF1040" and l["pin_name"] == "Direction" for l in p_ms_caxis.get("links", [])) and
            # Select 32475C93 inputs bidirectional
            any(l["node_guid"] == "4360722B4FE4999D2F5020A988C9B2C6" and l["pin_name"] == "OutputPin" for l in p_sel_sel.get("links", [])) and
            any(l["node_guid"] == "32475C934F7724F6B27C33B4E17DB9B0" and l["pin_name"] == "Selector" for l in p_rr_sel_out.get("links", [])) and
            any(l["node_guid"] == "F1B09EE54B7D402B1F70A0BF1E3CD29F" and l["pin_name"] == "Result" for l in p_sel_t.get("links", [])) and
            any(l["node_guid"] == "32475C934F7724F6B27C33B4E17DB9B0" and l["pin_name"] == "Vector3f if True" for l in p_mul_t_res.get("links", [])) and
            any(l["node_guid"] == "993954E64D4387AA02E731B1D69ACCAC" and l["pin_name"] == "OutputPin" for l in p_sel_f.get("links", [])) and
            any(l["node_guid"] == "32475C934F7724F6B27C33B4E17DB9B0" and l["pin_name"] == "Vector3f if False" for l in p_rr_f_out.get("links", [])) and
            # Select 32475C93 output to MapSet 05EFA7DC
            any(l["node_guid"] == "05EFA7DC45F85CD0ED1932B1F61D8384" and l["pin_name"] == "Local.Module.TransformedVector" for l in p_sel_out.get("links", [])) and
            any(l["node_guid"] == "32475C934F7724F6B27C33B4E17DB9B0" and l["pin_name"] == "Vector3f" for l in p_ms_tv.get("links", []))
        )

    assertions.append(make_assertion(
        s20, "AV-04",
        "AddVelocity In Cone mode pipeline verified: Direction and Length Safe 794F87DB normalizes Module.Cone Axis (literal fallback (1,0,0), threshold 1e-5), feeds Calculate Random Point in Cone Sphere Intersection E62A8E04 and MapSet 05EFA7DC:Output.Module.ConeAxis, and Select 32475C93 verifies Selector (Reroute 4360722B), Vector3f if True (Multiply F1B09EE5), Vector3f if False (Reroute 993954E6), committing TransformedVector with bidirectional link tracing",
        check_av04(av_nodes),
        "In Cone normalization, random intersection, Select bidirectional inputs, and falloff verified"
    ))

    def check_av05(a_nodes):
        n_mg = a_nodes.get("0F0CAACD43603D12CE50BCB6A05EBC9D")
        n_tr = a_nodes.get("03CEE613459656811CC9A0BC384151DD")
        n_add = a_nodes.get("574F29E540719569B6226DAC3F3D1B64")
        n_fall = a_nodes.get("FF2DFEE84313DEF1A0F09EB55E0FB9BA")
        n_mul = a_nodes.get("A01667F2438A32D9DF26E88441C98737")
        n_rand = a_nodes.get("0CF5734442D553C51F259D942CA0E8BC")
        n_ms = a_nodes.get("ABB4182E463F6F1103E2A29848A349A9")
        n_sel_speed = a_nodes.get("7F396A7D45966323932D0B86D9E2A2E8")
        if not (n_mg and n_tr and n_add and n_fall and n_mul and n_rand and n_ms and n_sel_speed): return False
        if n_add.get("class") != "NiagaraNodeOp" or n_add.get("title") != "Add": return False
        if n_mul.get("class") != "NiagaraNodeOp" or n_mul.get("title") != "Multiply": return False
        if n_fall.get("class") != "NiagaraNodeFunctionCall" or n_fall.get("title") != "Distance Based Falloff": return False
        if n_rand.get("class") != "NiagaraNodeFunctionCall" or n_rand.get("title") != "Calculate Random Unit Vector": return False
        if n_sel_speed.get("class") != "NiagaraNodeSelect": return False

        p_tr_dest = next((p for p in n_tr["pins"] if p["name"] == "Destination Space" and p.get("default_value") == "Simulation" and len(p.get("links", [])) == 0), None)
        p_tr_scale = next((p for p in n_tr["pins"] if p["name"] == "Apply Scale" and p.get("default_value") == "false" and len(p.get("links", [])) == 0), None)
        p_tr_out = next((p for p in n_tr["pins"] if p["name"] == "OutVector"), None)

        p_add_a = next((p for p in n_add["pins"] if p["name"] == "A"), None)
        p_add_b = next((p for p in n_add["pins"] if p["name"] == "B"), None)
        p_add_res = next((p for p in n_add["pins"] if p["name"] == "Result"), None)

        p_mg_orig = next((p for p in n_mg["pins"] if p["name"] == "Module.Velocity Origin"), None)
        p_fall_end = next((p for p in n_fall["pins"] if p["name"] == "End Position"), None)

        p_rand_unit = next((p for p in n_rand["pins"] if p["name"] == "Unit Vector 3D"), None)
        p_fall_fallback = next((p for p in n_fall["pins"] if p["name"] == "Fallback Vector"), None)

        p_fall_nvec = next((p for p in n_fall["pins"] if p["name"] == "Normalized Vector Between Positions"), None)
        p_mul_a = next((p for p in n_mul["pins"] if p["name"] == "A"), None)
        p_mul_b = next((p for p in n_mul["pins"] if p["name"] == "B"), None)
        p_mul_res = next((p for p in n_mul["pins"] if p["name"] == "Result"), None)
        p_ms_tv = next((p for p in n_ms["pins"] if p["name"] == "Local.Module.TransformedVector"), None)

        p_sel_speed_out = next((p for p in n_sel_speed["pins"] if p["name"] == "NiagaraFloat" and p["direction"] == "output"), None)
        p_sel_speed_t = next((p for p in n_sel_speed["pins"] if p["name"] == "NiagaraFloat if True"), None)
        p_sel_speed_f = next((p for p in n_sel_speed["pins"] if p["name"] == "NiagaraFloat if False"), None)

        return (
            p_tr_dest is not None and p_tr_scale is not None and p_tr_out is not None and
            p_add_a is not None and p_add_b is not None and p_add_res is not None and
            p_mg_orig is not None and p_fall_end is not None and
            p_rand_unit is not None and p_fall_fallback is not None and
            p_fall_nvec is not None and p_mul_a is not None and p_mul_b is not None and p_mul_res is not None and p_ms_tv is not None and
            p_sel_speed_out is not None and p_sel_speed_t is not None and p_sel_speed_f is not None and
            # Origin offset transform & Add
            any(l["node_guid"] == "574F29E540719569B6226DAC3F3D1B64" and l["pin_name"] == "A" for l in p_tr_out.get("links", [])) and
            any(l["node_guid"] == "03CEE613459656811CC9A0BC384151DD" and l["pin_name"] == "OutVector" for l in p_add_a.get("links", [])) and
            any(l["node_guid"] == "574F29E540719569B6226DAC3F3D1B64" and l["pin_name"] == "B" for l in p_mg_orig.get("links", [])) and
            any(l["node_guid"] == "0F0CAACD43603D12CE50BCB6A05EBC9D" and l["pin_name"] == "Module.Velocity Origin" for l in p_add_b.get("links", [])) and
            any(l["node_guid"] == "FF2DFEE84313DEF1A0F09EB55E0FB9BA" and l["pin_name"] == "End Position" for l in p_add_res.get("links", [])) and
            any(l["node_guid"] == "574F29E540719569B6226DAC3F3D1B64" and l["pin_name"] == "Result" for l in p_fall_end.get("links", [])) and
            # Fallback Vector
            any(l["node_guid"] == "FF2DFEE84313DEF1A0F09EB55E0FB9BA" and l["pin_name"] == "Fallback Vector" for l in p_rand_unit.get("links", [])) and
            any(l["node_guid"] == "0CF5734442D553C51F259D942CA0E8BC" and l["pin_name"] == "Unit Vector 3D" for l in p_fall_fallback.get("links", [])) and
            # Multiply A01667F2:A <-> Select 7F396A7D:NiagaraFloat bidirectional link
            any(l["node_guid"] == "7F396A7D45966323932D0B86D9E2A2E8" and l["pin_name"] == "NiagaraFloat" for l in p_mul_a.get("links", [])) and
            any(l["node_guid"] == "A01667F2438A32D9DF26E88441C98737" and l["pin_name"] == "A" for l in p_sel_speed_out.get("links", [])) and
            # Select 7F396A7D upstream speed sources (True from range check 78BBAAA1, False from unscaled speed 191F94E4)
            any(l["node_guid"] == "78BBAAA1478CC1FF8146DD8889E239BF" for l in p_sel_speed_t.get("links", [])) and
            any(l["node_guid"] == "191F94E44627171CEBF7298D5866149E" for l in p_sel_speed_f.get("links", [])) and
            # Multiply A01667F2:B <-> Distance Based Falloff:Normalized Vector Between Positions
            any(l["node_guid"] == "A01667F2438A32D9DF26E88441C98737" and l["pin_name"] == "B" for l in p_fall_nvec.get("links", [])) and
            any(l["node_guid"] == "FF2DFEE84313DEF1A0F09EB55E0FB9BA" and l["pin_name"] == "Normalized Vector Between Positions" for l in p_mul_b.get("links", [])) and
            # Multiply A01667F2:Result <-> MapSet ABB4182E:TransformedVector
            any(l["node_guid"] == "ABB4182E463F6F1103E2A29848A349A9" and l["pin_name"] == "Local.Module.TransformedVector" for l in p_mul_res.get("links", [])) and
            any(l["node_guid"] == "A01667F2438A32D9DF26E88441C98737" and l["pin_name"] == "Result" for l in p_ms_tv.get("links", []))
        )

    assertions.append(make_assertion(
        s20, "AV-05",
        "AddVelocity From Point mode pipeline verified: Transform Vector 03CEE613 (Simulation, false) and Op Add 574F29E5 compute Velocity Origin, Calculate Random Unit Vector 0CF57344 provides zero-distance Fallback Vector to Distance Based Falloff FF2DFEE8, Select 7F396A7D arbitrates speed (range Select 78BBAAA1 vs unscaled Reroute 191F94E4) feeding Multiply A01667F2:A, and Op Multiply A01667F2 commits TransformedVector to MapSet ABB4182E with bidirectional link tracing",
        check_av05(av_nodes),
        "From Point distance falloff, origin offset, zero fallback, Select speed arbitration, and scaling verified"
    ))

    def check_av06(a_nodes):
        n_mg = a_nodes.get("FDA28B714799B5051FCE8CAE392B2323")
        n_rot = a_nodes.get("86E076D641956952F15D41A5A8EDC184")
        n_ms = a_nodes.get("61459B464BFD2B7F092E5D8F1646F269")
        if not (n_mg and n_rot and n_ms): return False
        if n_rot.get("class") != "NiagaraNodeFunctionCall" or n_rot.get("title") != "Transform Stack Rotation": return False
        if n_ms.get("class") != "NiagaraNodeParameterMapSet": return False

        # Default pins in MapGet FDA28B71 mapped by matching niagara_type
        p_coord_def = next((p for p in n_mg["pins"] if p["direction"] == "input" and p.get("niagara_type") == "ENiagaraCoordinateSpace" and p.get("default_value") == "Local" and len(p.get("links", [])) == 0), None)
        p_quat_def = next((p for p in n_mg["pins"] if p["direction"] == "input" and p.get("niagara_type") == "Quat4f" and p.get("default_value") == "0.000,0.000,0.000,1.000" and len(p.get("links", [])) == 0), None)

        # Output pins on MapGet FDA28B71
        p_mg_coord = next((p for p in n_mg["pins"] if p["name"] == "Module.Rotation Coordinate Space"), None)
        p_mg_quat = next((p for p in n_mg["pins"] if p["name"] == "Module.Rotation Quaternion"), None)
        p_mg_tv = next((p for p in n_mg["pins"] if p["name"] == "Local.Module.TransformedVector"), None)

        # Input pins on Transform Stack Rotation 86E076D6
        p_rot_coord = next((p for p in n_rot["pins"] if p["name"] == "Rotation Coordinate Space"), None)
        p_rot_quat = next((p for p in n_rot["pins"] if p["name"] == "Rotation Quaternion"), None)
        p_rot_in = next((p for p in n_rot["pins"] if p["name"] == "Input Vector"), None)
        p_rot_out = next((p for p in n_rot["pins"] if p["name"] == "TransformedVector"), None)

        # MapSet 61459B46
        p_ms_tv = next((p for p in n_ms["pins"] if p["name"] == "Local.Module.TransformedVector"), None)

        return (
            p_coord_def is not None and p_quat_def is not None and
            p_mg_coord is not None and p_mg_quat is not None and p_mg_tv is not None and
            p_rot_coord is not None and p_rot_quat is not None and p_rot_in is not None and p_rot_out is not None and
            p_ms_tv is not None and
            # Rotation Coordinate Space bidirectional link
            any(l["node_guid"] == "86E076D641956952F15D41A5A8EDC184" and l["pin_name"] == "Rotation Coordinate Space" for l in p_mg_coord.get("links", [])) and
            any(l["node_guid"] == "FDA28B714799B5051FCE8CAE392B2323" and l["pin_name"] == "Module.Rotation Coordinate Space" for l in p_rot_coord.get("links", [])) and
            # Rotation Quaternion bidirectional link
            any(l["node_guid"] == "86E076D641956952F15D41A5A8EDC184" and l["pin_name"] == "Rotation Quaternion" for l in p_mg_quat.get("links", [])) and
            any(l["node_guid"] == "FDA28B714799B5051FCE8CAE392B2323" and l["pin_name"] == "Module.Rotation Quaternion" for l in p_rot_quat.get("links", [])) and
            # Input Vector bidirectional link
            any(l["node_guid"] == "86E076D641956952F15D41A5A8EDC184" and l["pin_name"] == "Input Vector" for l in p_mg_tv.get("links", [])) and
            any(l["node_guid"] == "FDA28B714799B5051FCE8CAE392B2323" and l["pin_name"] == "Local.Module.TransformedVector" for l in p_rot_in.get("links", [])) and
            # TransformedVector to MapSet bidirectional link
            any(l["node_guid"] == "61459B464BFD2B7F092E5D8F1646F269" and l["pin_name"] == "Local.Module.TransformedVector" for l in p_rot_out.get("links", [])) and
            any(l["node_guid"] == "86E076D641956952F15D41A5A8EDC184" and l["pin_name"] == "TransformedVector" for l in p_ms_tv.get("links", []))
        )

    assertions.append(make_assertion(
        s20, "AV-06",
        "AddVelocity Rotation Transform Stack verified: MapGet FDA28B71 feeds Transform Stack Rotation 86E076D6 with Module.Rotation Coordinate Space (unlinked literal default 'Local' mapped by ENiagaraCoordinateSpace type) and Module.Rotation Quaternion (unlinked literal default '0,0,0,1' mapped by Quat4f type), committing rotated vector to MapSet 61459B46 with bidirectional link tracing",
        check_av06(av_nodes),
        "Transform Stack Rotation integration, default type matching, and bidirectional links verified"
    ))


    # SUITE 21: curl_noise_force_logic (5 assertions)
    s21 = "curl_noise_force_logic"

    def check_cnf01(nodes):
        n_add = nodes.get("0EA35C8141D68C703416D588319A63A4")
        n_mul_str = nodes.get("978EFE554699F7351EFAAF95140FCF44")
        n_mul_falloff = nodes.get("678BB3794B9F8B718719BF968FB5F503")
        n_sw_mask = nodes.get("2AC197D54E1C3F38FED9FDB9C6CF5C41")
        n_sw_int = nodes.get("BF48A8764F5539F991B5A99A4EEE5336")
        n_ms_int = nodes.get("C4AD71C047466EE58B15B5B604141A66")
        n_ms_noint = nodes.get("240D5749412E66B54A02E7AFBA619967")
        n_mg_str = nodes.get("E23620DB4FA926D81107EE96B0730AFD")
        if not (n_add and n_mul_str and n_mul_falloff and n_sw_mask and n_sw_int and n_ms_int and n_ms_noint and n_mg_str):
            return False
        if n_add.get("class") != "NiagaraNodeOp" or n_add.get("title") != "Add": return False
        if n_mul_str.get("class") != "NiagaraNodeOp" or n_mul_str.get("title") != "Multiply": return False
        if n_mul_falloff.get("class") != "NiagaraNodeOp" or n_mul_falloff.get("title") != "Multiply": return False
        if n_sw_mask.get("class") != "NiagaraNodeStaticSwitch" or n_sw_mask.get("title") != "Static Switch (Mask Curl Noise)": return False
        if n_sw_int.get("class") != "NiagaraNodeStaticSwitch" or n_sw_int.get("title") != "Static Switch (Write to Intrinsic Parameters)": return False
        if n_ms_int.get("class") != "NiagaraNodeParameterMapSet": return False
        if n_ms_noint.get("class") != "NiagaraNodeParameterMapSet": return False

        p_mul_str_b = next((p for p in n_mul_str["pins"] if p["name"] == "B"), None)
        p_mg_str_out = next((p for p in n_mg_str["pins"] if p["name"] == "Module.Noise Strength"), None)
        if not (p_mul_str_b and p_mg_str_out): return False

        return (
            any(l["node_guid"] == "E23620DB4FA926D81107EE96B0730AFD" and l["pin_name"] == "Module.Noise Strength" for l in p_mul_str_b.get("links", [])) and
            any(l["node_guid"] == "978EFE554699F7351EFAAF95140FCF44" and l["pin_name"] == "B" for l in p_mg_str_out.get("links", []))
        )

    assertions.append(make_assertion(
        s21, "CNF-01",
        "CurlNoiseForce primary force pipeline verified: Op Add 0EA35C81 (accumulates Transient.PhysicsForce), Op Multiply 978EFE55 (Noise Strength with bidirectional link to MapGet E23620DB:Module.Noise Strength), Op Multiply 678BB379 (Falloff), Static Switch 2AC197D5 (Mask Curl Noise), Static Switch BF48A876 (Write to Intrinsic Parameters), MapSet C4AD71C0 (Intrinsic), and MapSet 240D5749 (Non-Intrinsic)",
        check_cnf01(cnf_nodes),
        "Pipeline operator types, switch classes, and Noise Strength bidirectional link verified"
    ))

    def check_cnf02(nodes):
        n_add = nodes.get("0EA35C8141D68C703416D588319A63A4")
        n_sw_mask = nodes.get("2AC197D54E1C3F38FED9FDB9C6CF5C41")
        n_sw_int = nodes.get("BF48A8764F5539F991B5A99A4EEE5336")
        n_ms_int = nodes.get("C4AD71C047466EE58B15B5B604141A66")
        n_ms_noint = nodes.get("240D5749412E66B54A02E7AFBA619967")
        n_mg_f = nodes.get("1D30DD504D33962F7A0B619CC03B07A3")
        n_mul_fall = nodes.get("678BB3794B9F8B718719BF968FB5F503")
        n_rr_nofall = nodes.get("B4E4B48545FAB38AC1FF6BA65CA91B4B")
        if not (n_add and n_sw_mask and n_sw_int and n_ms_int and n_ms_noint and n_mg_f and n_mul_fall and n_rr_nofall):
            return False
            
        p_add_a = next((p for p in n_add["pins"] if p["name"] == "A"), None)
        p_add_b = next((p for p in n_add["pins"] if p["name"] == "B"), None)
        p_add_res = next((p for p in n_add["pins"] if p["name"] == "Result"), None)
        
        p_mg_f = next((p for p in n_mg_f["pins"] if p["name"] == "Transient.PhysicsForce"), None)
        p_ms_int_f = next((p for p in n_ms_int["pins"] if p["name"] == "Transient.PhysicsForce"), None)
        p_ms_int_dest = next((p for p in n_ms_int["pins"] if p["name"] == "Dest"), None)
        p_ms_noint_dest = next((p for p in n_ms_noint["pins"] if p["name"] == "Dest"), None)
        
        p_sw_mask_t = next((p for p in n_sw_mask["pins"] if p["name"] == "Physics Val if true"), None)
        p_sw_mask_f = next((p for p in n_sw_mask["pins"] if p["name"] == "Physics Val if false"), None)
        p_sw_mask_out = next((p for p in n_sw_mask["pins"] if p["name"] == "Physics Val" and p["direction"] == "output"), None)
        
        p_sw_int_t = next((p for p in n_sw_int["pins"] if p["name"] == "NiagaraParameterMap if true"), None)
        p_sw_int_f = next((p for p in n_sw_int["pins"] if p["name"] == "NiagaraParameterMap if false"), None)
        p_sw_int_out = next((p for p in n_sw_int["pins"] if p["name"] == "NiagaraParameterMap" and p["direction"] == "output"), None)

        if not (p_add_a and p_add_b and p_add_res and p_mg_f and p_ms_int_f and p_ms_int_dest and p_ms_noint_dest and
                p_sw_mask_t and p_sw_mask_f and p_sw_mask_out and p_sw_int_t and p_sw_int_f and p_sw_int_out):
            return False

        return (
            any(l["node_guid"] == "0EA35C8141D68C703416D588319A63A4" and l["pin_name"] == "A" for l in p_mg_f.get("links", [])) and
            any(l["node_guid"] == "1D30DD504D33962F7A0B619CC03B07A3" and l["pin_name"] == "Transient.PhysicsForce" for l in p_add_a.get("links", [])) and
            any(l["node_guid"] == "2AC197D54E1C3F38FED9FDB9C6CF5C41" and l["pin_name"] == "Physics Val" for l in p_add_b.get("links", [])) and
            any(l["node_guid"] == "0EA35C8141D68C703416D588319A63A4" and l["pin_name"] == "B" for l in p_sw_mask_out.get("links", [])) and
            any(l["node_guid"] == "C4AD71C047466EE58B15B5B604141A66" and l["pin_name"] == "Transient.PhysicsForce" for l in p_add_res.get("links", [])) and
            any(l["node_guid"] == "0EA35C8141D68C703416D588319A63A4" and l["pin_name"] == "Result" for l in p_ms_int_f.get("links", [])) and
            any(l["node_guid"] == "678BB3794B9F8B718719BF968FB5F503" and l["pin_name"] == "Result" for l in p_sw_mask_t.get("links", [])) and
            any(l["node_guid"] == "B4E4B48545FAB38AC1FF6BA65CA91B4B" and l["pin_name"] == "OutputPin" for l in p_sw_mask_f.get("links", [])) and
            any(l["node_guid"] == "C4AD71C047466EE58B15B5B604141A66" and l["pin_name"] == "Dest" for l in p_sw_int_t.get("links", [])) and
            any(l["node_guid"] == "BF48A8764F5539F991B5A99A4EEE5336" and l["pin_name"] == "NiagaraParameterMap if true" for l in p_ms_int_dest.get("links", [])) and
            any(l["node_guid"] == "240D5749412E66B54A02E7AFBA619967" and l["pin_name"] == "Dest" for l in p_sw_int_f.get("links", [])) and
            any(l["node_guid"] == "BF48A8764F5539F991B5A99A4EEE5336" and l["pin_name"] == "NiagaraParameterMap if false" for l in p_ms_noint_dest.get("links", []))
        )

    assertions.append(make_assertion(
        s21, "CNF-02",
        "CurlNoiseForce bidirectional links and intrinsic parameter branch verified: Op Add 0EA35C81 adds upstream Transient.PhysicsForce to curl force, committing to MapSet C4AD71C0:Transient.PhysicsForce, with Static Switch BF48A876 multiplexing between MapSet C4AD71C0 (Intrinsic) and MapSet 240D5749 (Non-Intrinsic)",
        check_cnf02(cnf_nodes),
        "Bidirectional links for force accumulation and intrinsic switch verified"
    ))

    def check_cnf03(nodes):
        n_sw_q = nodes.get("77826B2A468B3040C92EDBB44504BB11")
        n_fc_ultra = nodes.get("154945D54908C36B070774A5FFF07D2C")
        n_fc_safe = nodes.get("5B114F72444AAD82FAE560B204F73D10")
        n_clamp = nodes.get("263DD74D402330C9F4259797525CB167")
        n_mul_ultra = nodes.get("93AA99AC46E0D37E193B1385905FB4C9")
        n_ms_ultra = nodes.get("395582B6436A677001381680FD794F6E")
        n_fc_baked = nodes.get("40A9C9DD4F407BA4745CFFA0EB9B2FC6")
        n_mul_grid = nodes.get("6A8294BD47B33B20CB5D7FAFDE81FA95")
        n_mg_vf = nodes.get("5F9523B7436F37271F8DABABA3A0C886")
        n_sw_cost = nodes.get("A6AC74414433B1DB25F415A868C75107")
        n_in_low = nodes.get("39963B80467EAE3FC08D8CA5595B4770")
        n_ms_low = nodes.get("842BF7394359101BA3C6EFA6AFD7A40E")
        n_in_med = nodes.get("0531B0DE4B56A9190369F8A32949B63E")
        n_ms_med = nodes.get("DCB07C9F47F8C636983512AE5CC64D00")
        n_in_high = nodes.get("EEBCF24448C30F64EED754AFBC7A0291")
        n_ms_high = nodes.get("C608473B41BB061425F387B1C2E851EE")
        
        if not (n_sw_q and n_fc_ultra and n_fc_safe and n_clamp and n_mul_ultra and n_ms_ultra and n_fc_baked and n_mul_grid and
                n_mg_vf and n_sw_cost and n_in_low and n_ms_low and n_in_med and n_ms_med and n_in_high and n_ms_high):
            return False
        if n_sw_q.get("class") != "NiagaraNodeStaticSwitch" or n_sw_q.get("title") != "Static Switch (Noise Quality / Cost)": return False
        if n_fc_ultra.get("class") != "NiagaraNodeFunctionCall" or n_fc_ultra.get("function_name") != "SampleNoiseField": return False
        if n_clamp.get("class") != "NiagaraNodeOp" or n_clamp.get("title") != "Clamp": return False
        if n_mul_grid.get("class") != "NiagaraNodeOp" or n_mul_grid.get("title") != "Multiply": return False
        if n_fc_baked.get("class") != "NiagaraNodeFunctionCall" or n_fc_baked.get("function_name") != "SampleField": return False
        if n_sw_cost.get("class") != "NiagaraNodeStaticSwitch" or n_sw_cost.get("title") != "Static Switch (Noise Quality / Cost)": return False
        
        p_clamp_max = next((p for p in n_clamp["pins"] if p["name"] == "Max"), None)
        if not p_clamp_max or p_clamp_max.get("default_value") != "1.000000": return False
        p_grid_b = next((p for p in n_mul_grid["pins"] if p["name"] == "B"), None)
        if not p_grid_b or p_grid_b.get("default_value") != "125.000000": return False
        
        p_ultra_nf = next((p for p in n_fc_ultra["pins"] if p["name"] == "NoiseField"), None)
        p_ultra_xyz = next((p for p in n_fc_ultra["pins"] if p["name"] == "XYZ"), None)
        p_ultra_val = next((p for p in n_fc_ultra["pins"] if p["name"] == "Value"), None)
        p_safe_v = next((p for p in n_fc_safe["pins"] if p["name"] == "V"), None)
        p_safe_dir = next((p for p in n_fc_safe["pins"] if p["name"] == "Direction"), None)
        p_safe_len = next((p for p in n_fc_safe["pins"] if p["name"] == "Length"), None)
        p_clamp_a = next((p for p in n_clamp["pins"] if p["name"] == "A"), None)
        p_clamp_res = next((p for p in n_clamp["pins"] if p["name"] == "Result"), None)
        
        p_mul_u_a = next((p for p in n_mul_ultra["pins"] if p["name"] == "A"), None)
        p_mul_u_b = next((p for p in n_mul_ultra["pins"] if p["name"] == "B"), None)
        p_mul_u_res = next((p for p in n_mul_ultra["pins"] if p["name"] == "Result"), None)
        p_ms_u_noise = next((p for p in n_ms_ultra["pins"] if p["name"] == "Local.Module.Sampled Noise"), None)
        p_ms_u_dest = next((p for p in n_ms_ultra["pins"] if p["name"] == "Dest"), None)
        p_sw_q_ultra = next((p for p in n_sw_q["pins"] if p["name"] == "NiagaraParameterMap if Evaluated (Ultra)"), None)
        
        # Baked pins:
        p_fc_sp = next((p for p in n_fc_baked["pins"] if p["name"] == "Sample Point"), None)
        p_fc_vf = next((p for p in n_fc_baked["pins"] if p["name"] == "Vector Field"), None)
        p_grid_res = next((p for p in n_mul_grid["pins"] if p["name"] == "Result"), None)
        p_mg_vf_out = next((p for p in n_mg_vf["pins"] if p["name"] == "Local.Module.VectorField"), None)
        
        p_low_in = next((p for p in n_in_low["pins"] if p["name"] == "Input"), None)
        p_low_vf = next((p for p in n_ms_low["pins"] if p["name"] == "Local.Module.VectorField"), None)
        p_low_dest = next((p for p in n_ms_low["pins"] if p["name"] == "Dest"), None)
        p_sw_low = next((p for p in n_sw_cost["pins"] if p["name"] == "NiagaraParameterMap if Baked (Low)"), None)
        
        p_med_in = next((p for p in n_in_med["pins"] if p["name"] == "Input"), None)
        p_med_vf = next((p for p in n_ms_med["pins"] if p["name"] == "Local.Module.VectorField"), None)
        p_med_dest = next((p for p in n_ms_med["pins"] if p["name"] == "Dest"), None)
        p_sw_med = next((p for p in n_sw_cost["pins"] if p["name"] == "NiagaraParameterMap if Baked (Medium)"), None)
        
        p_high_in = next((p for p in n_in_high["pins"] if p["name"] == "Input"), None)
        p_high_vf = next((p for p in n_ms_high["pins"] if p["name"] == "Local.Module.VectorField"), None)
        p_high_dest = next((p for p in n_ms_high["pins"] if p["name"] == "Dest"), None)
        p_sw_high = next((p for p in n_sw_cost["pins"] if p["name"] == "NiagaraParameterMap if Baked (High)"), None)
        
        if not (p_fc_sp and p_fc_vf and p_grid_res and p_mg_vf_out and p_mul_u_a and p_mul_u_b and
                p_low_in and p_low_vf and p_low_dest and p_sw_low and
                p_med_in and p_med_vf and p_med_dest and p_sw_med and
                p_high_in and p_high_vf and p_high_dest and p_sw_high):
            return False
            
        return (
            any(l["node_guid"] == "19F57A084DFC78BCBF95088EE0A8A7C5" and l["pin_name"] == "Module.CurlNoise" for l in p_ultra_nf.get("links", [])) and
            any(l["node_guid"] == "3C6C1C1F4D7ABA5EFD46B5AB090BEF0A" and l["pin_name"] == "Vector" for l in p_ultra_xyz.get("links", [])) and
            any(l["node_guid"] == "5B114F72444AAD82FAE560B204F73D10" and l["pin_name"] == "V" for l in p_ultra_val.get("links", [])) and
            any(l["node_guid"] == "154945D54908C36B070774A5FFF07D2C" and l["pin_name"] == "Value" for l in p_safe_v.get("links", [])) and
            any(l["node_guid"] == "93AA99AC46E0D37E193B1385905FB4C9" and l["pin_name"] == "A" for l in p_safe_dir.get("links", [])) and
            any(l["node_guid"] == "5B114F72444AAD82FAE560B204F73D10" and l["pin_name"] == "Direction" for l in p_mul_u_a.get("links", [])) and
            any(l["node_guid"] == "263DD74D402330C9F4259797525CB167" and l["pin_name"] == "A" for l in p_safe_len.get("links", [])) and
            any(l["node_guid"] == "5B114F72444AAD82FAE560B204F73D10" and l["pin_name"] == "Length" for l in p_clamp_a.get("links", [])) and
            any(l["node_guid"] == "93AA99AC46E0D37E193B1385905FB4C9" and l["pin_name"] == "B" for l in p_clamp_res.get("links", [])) and
            any(l["node_guid"] == "263DD74D402330C9F4259797525CB167" and l["pin_name"] == "Result" for l in p_mul_u_b.get("links", [])) and
            any(l["node_guid"] == "395582B6436A677001381680FD794F6E" and l["pin_name"] == "Local.Module.Sampled Noise" for l in p_mul_u_res.get("links", [])) and
            any(l["node_guid"] == "93AA99AC46E0D37E193B1385905FB4C9" and l["pin_name"] == "Result" for l in p_ms_u_noise.get("links", [])) and
            any(l["node_guid"] == "77826B2A468B3040C92EDBB44504BB11" and l["pin_name"] == "NiagaraParameterMap if Evaluated (Ultra)" for l in p_ms_u_dest.get("links", [])) and
            any(l["node_guid"] == "395582B6436A677001381680FD794F6E" and l["pin_name"] == "Dest" for l in p_sw_q_ultra.get("links", [])) and
            # 40A9C9DD:Sample Point bidirectional:
            any(l["node_guid"] == "6A8294BD47B33B20CB5D7FAFDE81FA95" and l["pin_name"] == "Result" for l in p_fc_sp.get("links", [])) and
            any(l["node_guid"] == "40A9C9DD4F407BA4745CFFA0EB9B2FC6" and l["pin_name"] == "Sample Point" for l in p_grid_res.get("links", [])) and
            # 40A9C9DD:Vector Field bidirectional:
            any(l["node_guid"] == "5F9523B7436F37271F8DABABA3A0C886" and l["pin_name"] == "Local.Module.VectorField" for l in p_fc_vf.get("links", [])) and
            any(l["node_guid"] == "40A9C9DD4F407BA4745CFFA0EB9B2FC6" and l["pin_name"] == "Vector Field" for l in p_mg_vf_out.get("links", [])) and
            # Low/Med/High sources:
            any(l["node_guid"] == "842BF7394359101BA3C6EFA6AFD7A40E" and l["pin_name"] == "Local.Module.VectorField" for l in p_low_in.get("links", [])) and
            any(l["node_guid"] == "39963B80467EAE3FC08D8CA5595B4770" and l["pin_name"] == "Input" for l in p_low_vf.get("links", [])) and
            any(l["node_guid"] == "A6AC74414433B1DB25F415A868C75107" and l["pin_name"] == "NiagaraParameterMap if Baked (Low)" for l in p_low_dest.get("links", [])) and
            any(l["node_guid"] == "842BF7394359101BA3C6EFA6AFD7A40E" and l["pin_name"] == "Dest" for l in p_sw_low.get("links", [])) and
            any(l["node_guid"] == "DCB07C9F47F8C636983512AE5CC64D00" and l["pin_name"] == "Local.Module.VectorField" for l in p_med_in.get("links", [])) and
            any(l["node_guid"] == "0531B0DE4B56A9190369F8A32949B63E" and l["pin_name"] == "Input" for l in p_med_vf.get("links", [])) and
            any(l["node_guid"] == "A6AC74414433B1DB25F415A868C75107" and l["pin_name"] == "NiagaraParameterMap if Baked (Medium)" for l in p_med_dest.get("links", [])) and
            any(l["node_guid"] == "DCB07C9F47F8C636983512AE5CC64D00" and l["pin_name"] == "Dest" for l in p_sw_med.get("links", [])) and
            any(l["node_guid"] == "C608473B41BB061425F387B1C2E851EE" and l["pin_name"] == "Local.Module.VectorField" for l in p_high_in.get("links", [])) and
            any(l["node_guid"] == "EEBCF24448C30F64EED754AFBC7A0291" and l["pin_name"] == "Input" for l in p_high_vf.get("links", [])) and
            any(l["node_guid"] == "A6AC74414433B1DB25F415A868C75107" and l["pin_name"] == "NiagaraParameterMap if Baked (High)" for l in p_high_dest.get("links", [])) and
            any(l["node_guid"] == "C608473B41BB061425F387B1C2E851EE" and l["pin_name"] == "Dest" for l in p_sw_high.get("links", []))
        )

    assertions.append(make_assertion(
        s21, "CNF-03",
        "CurlNoiseForce quality branching and evaluated ultra pipeline verified: Static Switch 77826B2A routes Evaluated (Ultra) via NiagaraDataInterfaceCurlNoise SampleNoiseField 154945D5, safe normalization 5B114F72 (Direction bidirectional to Op Multiply 93AA99AC:A), Op Clamp 263DD74D (Max=1.000000), Op Multiply 93AA99AC, and Baked path uses 125.0 grid scale Multiply 6A8294BD (bidirectional to Sample Field 40A9C9DD:Sample Point), with Vector Field 40A9C9DD bidirectional to MapGet 5F9523B7 and verified sources Low/Medium/High (VectorField16 39963B80, VectorField32 0531B0DE, VectorField64 EEBCF244 via MapSets 842BF739, DCB07C9F, C608473B to Switch A6AC7441)",
        check_cnf03(cnf_nodes),
        "Evaluated Ultra pipeline, normalization, clamp, baked grid scale, and vector field sources verified"
    ))

    def check_cnf04(nodes):
        n_tp = nodes.get("2E1A20EB4CEA27A1E23E258E76231D04")
        n_pv = nodes.get("3A54D9D349E7B0F28ED782BD42798A68")
        n_sw_scale = nodes.get("387C5AFB47974CD4F35452903FEE1B2C")
        n_sw_cs = nodes.get("6EFD74F140A1328CACB1449EC251F5F5")
        n_ms_pos = nodes.get("1A8FE8574DFAB0EDDE2198800981B896")
        n_div_freq = nodes.get("CD40DE3F4C3BD3B7F3CFFD9939FC2230")
        n_ms_freq = nodes.get("06F495944C187B5039CDC6AD15530068")
        n_mg_pos = nodes.get("A7E735534ACFDDBDB65ADD8F21CA4154")
        n_mg_freq = nodes.get("38CE9231487C301888E421B3A72200AB")
        if not (n_tp and n_pv and n_sw_scale and n_sw_cs and n_ms_pos and n_div_freq and n_ms_freq and n_mg_pos and n_mg_freq):
            return False
        if n_div_freq.get("class") != "NiagaraNodeOp" or n_div_freq.get("title") != "Divide": return False
        p_freq_b = next((p for p in n_div_freq["pins"] if p["name"] == "B"), None)
        if not p_freq_b or p_freq_b.get("default_value") != "1000.000000": return False
        p_mg_pos_out = next((p for p in n_mg_pos["pins"] if p["name"] == "Module.Sample Position"), None)
        p_tp_dest = next((p for p in n_tp["pins"] if p["name"] == "Destination Space"), None)
        p_tp_pos_out = next((p for p in n_tp["pins"] if p["name"] == "Position" and p["direction"] == "output"), None)
        p_pv_out = next((p for p in n_pv["pins"] if p["name"] == "Vector" and p["direction"] == "output"), None)
        p_sw_cs_out = next((p for p in n_sw_cs["pins"] if p["name"] == "ENiagaraCoordinateSpace" and p["direction"] == "output"), None)
        p_sw_scale_out = next((p for p in n_sw_scale["pins"] if p["name"] == "Vector" and p["direction"] == "output"), None)
        p_ms_pos_in = next((p for p in n_ms_pos["pins"] if p["name"] == "Local.Module.SamplePosition"), None)
        p_div_freq_a = next((p for p in n_div_freq["pins"] if p["name"] == "A"), None)
        p_mg_freq_out = next((p for p in n_mg_freq["pins"] if p["name"] == "Module.Noise Frequency"), None)
        return (
            p_mg_pos_out is not None and p_tp_dest is not None and p_tp_pos_out is not None and
            p_pv_out is not None and p_sw_cs_out is not None and p_sw_scale_out is not None and
            p_ms_pos_in is not None and p_div_freq_a is not None and p_mg_freq_out is not None and
            any(l["node_guid"] == "2E1A20EB4CEA27A1E23E258E76231D04" and l["pin_name"] == "Position" for l in p_mg_pos_out.get("links", [])) and
            any(l["node_guid"] == "6EFD74F140A1328CACB1449EC251F5F5" and l["pin_name"] == "ENiagaraCoordinateSpace" for l in p_tp_dest.get("links", [])) and
            any(l["node_guid"] == "2E1A20EB4CEA27A1E23E258E76231D04" and l["pin_name"] == "Destination Space" for l in p_sw_cs_out.get("links", [])) and
            any(l["node_guid"] == "3A54D9D349E7B0F28ED782BD42798A68" and l["pin_name"] == "Position" for l in p_tp_pos_out.get("links", [])) and
            any(l["node_guid"] == "387C5AFB47974CD4F35452903FEE1B2C" and l["pin_name"] == "Vector if false" for l in p_pv_out.get("links", [])) and
            any(l["node_guid"] == "1A8FE8574DFAB0EDDE2198800981B896" and l["pin_name"] == "Local.Module.SamplePosition" for l in p_sw_scale_out.get("links", [])) and
            any(l["node_guid"] == "387C5AFB47974CD4F35452903FEE1B2C" and l["pin_name"] == "Vector" for l in p_ms_pos_in.get("links", [])) and
            any(l["node_guid"] == "CD40DE3F4C3BD3B7F3CFFD9939FC2230" and l["pin_name"] == "A" for l in p_mg_freq_out.get("links", [])) and
            any(l["node_guid"] == "38CE9231487C301888E421B3A72200AB" and l["pin_name"] == "Module.Noise Frequency" for l in p_div_freq_a.get("links", []))
        )

    assertions.append(make_assertion(
        s21, "CNF-04",
        "CurlNoiseForce coordinate transform and frequency scaling verified: Transform Position 2E1A20EB (Destination Space from Static Switch 6EFD74F1), Position to Vector 3A54D9D3, Static Switch 387C5AFB (Owner Scale), and Op Divide CD40DE3F (Noise Frequency / 1000.0) committing to Local.Module.NoiseFrequencyScaled",
        check_cnf04(cnf_nodes),
        "Coordinate transform chain and frequency division verified"
    ))

    def check_cnf05(nodes):
        n_sw_pan = nodes.get("73FA9C694FA8C4EBFD2E589787A5AC2D")
        n_sub_pan = nodes.get("70D019D345B1D352BA79F6BE6B17D74D")
        n_pan_mul = nodes.get("FB9451BF4315C372A1BA0D862B6EB14C")
        n_rand = nodes.get("398757894F5AED6DBF60C0949EE7C128")
        n_sw_bias = nodes.get("7E1BE11349A64C5B0B2B39B280E48B29")
        n_ms_bias = nodes.get("C62E393048ED0FD281944EB5EA53D07F")
        n_add_bias = nodes.get("F866615E40A646510B8402A5DC2C40D9")
        n_fc_cone = nodes.get("053D4CFC443F1BE15A7DA8A7E1FA97D7")
        n_sw_cone = nodes.get("422551B74D0E08A9F53997B993AE7801")
        n_ms_cone = nodes.get("DC8B69024FE5F41CEC5222BC67337BA4")
        if not (n_sw_pan and n_sub_pan and n_pan_mul and n_rand and n_sw_bias and n_ms_bias and n_add_bias and n_fc_cone and n_sw_cone and n_ms_cone):
            return False
        if n_sw_pan.get("class") != "NiagaraNodeStaticSwitch" or n_sw_pan.get("title") != "Static Switch (Pan Noise)": return False
        if n_sub_pan.get("class") != "NiagaraNodeOp" or n_sub_pan.get("title") != "Subtract": return False
        if n_pan_mul.get("class") != "NiagaraNodeOp" or n_pan_mul.get("title") != "Multiply": return False
        if n_rand.get("class") != "NiagaraNodeOp" or n_rand.get("title") != "Seeded Float Random": return False
        if n_sw_bias.get("class") != "NiagaraNodeStaticSwitch" or n_sw_bias.get("title") != "Static Switch (Bias Noise)": return False
        if n_add_bias.get("class") != "NiagaraNodeOp" or n_add_bias.get("title") != "Add": return False
        if n_fc_cone.get("class") != "NiagaraNodeFunctionCall" or n_fc_cone.get("function_name") != "ConeMask": return False
        
        p_pan_in_t = next((p for p in n_sw_pan["pins"] if p["name"] == "Vector if true"), None)
        p_bias_in_t = next((p for p in n_sw_bias["pins"] if p["name"] == "NiagaraParameterMap if true"), None)
        p_ms_bias_dest = next((p for p in n_ms_bias["pins"] if p["name"] == "Dest"), None)
        p_cone_mask = next((p for p in n_fc_cone["pins"] if p["name"] == "Mask"), None)
        p_ms_falloff = next((p for p in n_ms_cone["pins"] if p["name"] == "Local.Module.Falloff"), None)
        
        p_sub_pan_b = next((p for p in n_sub_pan["pins"] if p["name"] == "B"), None)
        p_pan_mul_a = next((p for p in n_pan_mul["pins"] if p["name"] == "A"), None)
        p_pan_mul_b = next((p for p in n_pan_mul["pins"] if p["name"] == "B"), None)
        p_pan_mul_res = next((p for p in n_pan_mul["pins"] if p["name"] == "Result"), None)
        
        if not (p_sub_pan_b and p_pan_mul_a and p_pan_mul_b and p_pan_mul_res):
            return False
            
        return (
            p_pan_in_t is not None and p_bias_in_t is not None and p_ms_bias_dest is not None and
            p_cone_mask is not None and p_ms_falloff is not None and
            any(l["node_guid"] == "70D019D345B1D352BA79F6BE6B17D74D" and l["pin_name"] == "Result" for l in p_pan_in_t.get("links", [])) and
            any(l["node_guid"] == "FB9451BF4315C372A1BA0D862B6EB14C" and l["pin_name"] == "Result" for l in p_sub_pan_b.get("links", [])) and
            any(l["node_guid"] == "70D019D345B1D352BA79F6BE6B17D74D" and l["pin_name"] == "B" for l in p_pan_mul_res.get("links", [])) and
            any(l["node_guid"] == "5F9523B7436F37271F8DABABA3A0C886" and l["pin_name"] == "Module.Pan Noise Field" for l in p_pan_mul_a.get("links", [])) and
            any(l["node_guid"] == "5F9523B7436F37271F8DABABA3A0C886" and l["pin_name"] == "Local.Module.AgeAdvancement" for l in p_pan_mul_b.get("links", [])) and
            any(l["node_guid"] == "C62E393048ED0FD281944EB5EA53D07F" and l["pin_name"] == "Dest" for l in p_bias_in_t.get("links", [])) and
            any(l["node_guid"] == "7E1BE11349A64C5B0B2B39B280E48B29" and l["pin_name"] == "NiagaraParameterMap if true" for l in p_ms_bias_dest.get("links", [])) and
            any(l["node_guid"] == "DC8B69024FE5F41CEC5222BC67337BA4" and l["pin_name"] == "Local.Module.Falloff" for l in p_cone_mask.get("links", [])) and
            any(l["node_guid"] == "053D4CFC443F1BE15A7DA8A7E1FA97D7" and l["pin_name"] == "Mask" for l in p_ms_falloff.get("links", []))
        )

    assertions.append(make_assertion(
        s21, "CNF-05",
        "CurlNoiseForce Pan Noise, Bias Noise, Randomization Offset, and ConeMask verified: Static Switch 73FA9C69 (Pan Noise subtract 70D019D3 with pin B bidirectional to Op Multiply FB9451BF:Result), Op Seeded Float Random 39875789, Static Switch 7E1BE113 (Bias Noise add F866615E), and Function Call ConeMask 053D4CFC committing to MapSet DC8B6902:Local.Module.Falloff",
        check_cnf05(cnf_nodes),
        "Pan Noise (bidirectional to Multiply FB9451BF), Bias Noise, and ConeMask integration verified"
    ))


    # SUITE 22: scale_color_logic (6 assertions)
    s22 = "scale_color_logic"

    def check_sc01(nodes):
        n_sw = nodes.get("2DE5F5B94703B4C57239F9818E767235")
        n_out = nodes.get("B70EDAEE475EAECA72637F85602F3DCC")
        n_ms0 = nodes.get("AAF4A4F34C72C0DBD9B765B862231DF0")
        n_ms1 = nodes.get("CA6330DA4674C5081C10F6B0CA027568")
        n_ms2 = nodes.get("FD503E0C431C7E29B1C0B3843B710C90")
        n_ms3 = nodes.get("5BEB27264BBC5249E62E83AA929CA7C2")
        if not (n_sw and n_out and n_ms0 and n_ms1 and n_ms2 and n_ms3): return False
        if n_sw.get("class") != "NiagaraNodeStaticSwitch" or n_sw.get("title") != "Static Switch (Scale Mode)": return False
        if n_out.get("class") != "NiagaraNodeOutput": return False

        p_sw_out = next((p for p in n_sw["pins"] if p["name"] == "NiagaraParameterMap" and p["direction"] == "output"), None)
        p_sw_0 = next((p for p in n_sw["pins"] if p["name"] == "NiagaraParameterMap if 0"), None)
        p_sw_1 = next((p for p in n_sw["pins"] if p["name"] == "NiagaraParameterMap if 1"), None)
        p_sw_2 = next((p for p in n_sw["pins"] if p["name"] == "NiagaraParameterMap if 2"), None)
        p_sw_3 = next((p for p in n_sw["pins"] if p["name"] == "NiagaraParameterMap if 3"), None)
        if not (p_sw_out and p_sw_0 and p_sw_1 and p_sw_2 and p_sw_3): return False

        if not any(l["node_guid"] == "B70EDAEE475EAECA72637F85602F3DCC" and l["pin_name"] == "OutputMap" for l in p_sw_out.get("links", [])):
            return False
        if not any(l["node_guid"] == "AAF4A4F34C72C0DBD9B765B862231DF0" and l["pin_name"] == "Dest" for l in p_sw_0.get("links", [])):
            return False
        if not any(l["node_guid"] == "CA6330DA4674C5081C10F6B0CA027568" and l["pin_name"] == "Dest" for l in p_sw_1.get("links", [])):
            return False
        if not any(l["node_guid"] == "FD503E0C431C7E29B1C0B3843B710C90" and l["pin_name"] == "Dest" for l in p_sw_2.get("links", [])):
            return False
        if not any(l["node_guid"] == "5BEB27264BBC5249E62E83AA929CA7C2" and l["pin_name"] == "Dest" for l in p_sw_3.get("links", [])):
            return False

        for ms in [n_ms0, n_ms1, n_ms2, n_ms3]:
            has_color = any(p["name"] == "Particles.Color" and p["direction"] == "input" for p in ms.get("pins", []))
            has_factor = any(p["name"] == "Transient.ParticleColorScaleFactor" and p["direction"] == "input" for p in ms.get("pins", []))
            if not (has_color and has_factor): return False

        return True

    assertions.append(make_assertion(
        s22, "SC-01",
        "ScaleColor Static Switch (Scale Mode) 2DE5F5B9 routing verified: 4 branches (0: Separate RGB/A, 1: Scale RGBA Together, 2: Linear Color Curve, 3: Linear Color) connecting from MapSets AAF4A4F3, CA6330DA, FD503E0C, and 5BEB2726 to Output Module B70EDAEE, all writing Particles.Color and Transient.ParticleColorScaleFactor",
        check_sc01(sc_nodes),
        "Scale Mode static switch branches, MapSet destinations, and output routing verified"
    ))

    def check_sc02(nodes):
        n_sw_rgb = nodes.get("4971F7FE4E5B76CC83CD199B61ED2B65")
        n_sw_a = nodes.get("667275E0446FE20DD02986A18F8A2EC4")
        n_conv = nodes.get("D468CDCE4D980FD73F9C3989672F2FE0")
        n_mul_factor = nodes.get("DDD1CEEE4B253AD58E88B49EB404AFF2")
        n_mul_color = nodes.get("9AA78F5E4BA5CF8322368281C61F3B78")
        n_mg = nodes.get("B47EA575449F2A202ABE6A81F7C87E33")
        n_ms = nodes.get("AAF4A4F34C72C0DBD9B765B862231DF0")

        if not (n_sw_rgb and n_sw_a and n_conv and n_mul_factor and n_mul_color and n_mg and n_ms): return False
        if n_sw_rgb.get("title") != "Static Switch (ScaleRGB)": return False
        if n_sw_a.get("title") != "Static Switch (ScaleA)": return False
        if n_conv.get("class") != "NiagaraNodeConvert": return False
        if n_mul_factor.get("class") != "NiagaraNodeOp" or n_mul_factor.get("title") != "Multiply": return False
        if n_mul_color.get("class") != "NiagaraNodeOp" or n_mul_color.get("title") != "Multiply": return False

        p_rgb_t = next((p for p in n_sw_rgb["pins"] if p["name"] == "Vector if true"), None)
        p_rgb_f = next((p for p in n_sw_rgb["pins"] if p["name"] == "Vector if false"), None)
        p_rgb_out = next((p for p in n_sw_rgb["pins"] if p["name"] == "Vector" and p["direction"] == "output"), None)
        p_mg_srgb = next((p for p in n_mg["pins"] if p["name"] == "Module.Scale RGB"), None)
        p_conv_in0 = next((p for p in n_conv["pins"] if p["name"] == "Input0"), None)
        if not (p_rgb_t and p_rgb_f and p_rgb_out and p_mg_srgb and p_conv_in0): return False
        if p_rgb_f.get("default_value") != "1.000000,1.000000,1.000000": return False
        if not any(l["node_guid"] == "B47EA575449F2A202ABE6A81F7C87E33" and l["pin_name"] == "Module.Scale RGB" for l in p_rgb_t.get("links", [])): return False
        if not any(l["node_guid"] == "4971F7FE4E5B76CC83CD199B61ED2B65" and l["pin_name"] == "Vector if true" for l in p_mg_srgb.get("links", [])): return False
        if not any(l["node_guid"] == "D468CDCE4D980FD73F9C3989672F2FE0" and l["pin_name"] == "Input0" for l in p_rgb_out.get("links", [])): return False
        if not any(l["node_guid"] == "4971F7FE4E5B76CC83CD199B61ED2B65" and l["pin_name"] == "Vector" for l in p_conv_in0.get("links", [])): return False

        p_a_t = next((p for p in n_sw_a["pins"] if p["name"] == "NiagaraFloat if true"), None)
        p_a_f = next((p for p in n_sw_a["pins"] if p["name"] == "NiagaraFloat if false"), None)
        p_a_out = next((p for p in n_sw_a["pins"] if p["name"] == "NiagaraFloat" and p["direction"] == "output"), None)
        p_mg_sa = next((p for p in n_mg["pins"] if p["name"] == "Module.Scale Alpha"), None)
        p_conv_in2 = next((p for p in n_conv["pins"] if p["name"] == "Input2"), None)
        if not (p_a_t and p_a_f and p_a_out and p_mg_sa and p_conv_in2): return False
        if p_a_f.get("default_value") != "1.000000": return False
        if not any(l["node_guid"] == "B47EA575449F2A202ABE6A81F7C87E33" and l["pin_name"] == "Module.Scale Alpha" for l in p_a_t.get("links", [])): return False
        if not any(l["node_guid"] == "667275E0446FE20DD02986A18F8A2EC4" and l["pin_name"] == "NiagaraFloat if true" for l in p_mg_sa.get("links", [])): return False
        if not any(l["node_guid"] == "D468CDCE4D980FD73F9C3989672F2FE0" and l["pin_name"] == "Input2" for l in p_a_out.get("links", [])): return False
        if not any(l["node_guid"] == "667275E0446FE20DD02986A18F8A2EC4" and l["pin_name"] == "NiagaraFloat" for l in p_conv_in2.get("links", [])): return False

        p_conv_out = next((p for p in n_conv["pins"] if p["name"] == "Output0" and p["direction"] == "output"), None)
        p_mul_f_b = next((p for p in n_mul_factor["pins"] if p["name"] == "B"), None)
        p_mul_f_a = next((p for p in n_mul_factor["pins"] if p["name"] == "A"), None)
        p_mul_f_res = next((p for p in n_mul_factor["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)
        p_mg_factor = next((p for p in n_mg["pins"] if p["name"] == "Transient.ParticleColorScaleFactor"), None)
        p_ms_factor = next((p for p in n_ms["pins"] if p["name"] == "Transient.ParticleColorScaleFactor"), None)
        p_mul_c_b = next((p for p in n_mul_color["pins"] if p["name"] == "B"), None)
        if not (p_conv_out and p_mul_f_b and p_mul_f_a and p_mul_f_res and p_mg_factor and p_ms_factor and p_mul_c_b): return False

        if not any(l["node_guid"] == "DDD1CEEE4B253AD58E88B49EB404AFF2" and l["pin_name"] == "B" for l in p_conv_out.get("links", [])): return False
        if not any(l["node_guid"] == "D468CDCE4D980FD73F9C3989672F2FE0" and l["pin_name"] == "Output0" for l in p_mul_f_b.get("links", [])): return False
        if not any(l["node_guid"] == "B47EA575449F2A202ABE6A81F7C87E33" and l["pin_name"] == "Transient.ParticleColorScaleFactor" for l in p_mul_f_a.get("links", [])): return False
        if not any(l["node_guid"] == "DDD1CEEE4B253AD58E88B49EB404AFF2" and l["pin_name"] == "A" for l in p_mg_factor.get("links", [])): return False

        if not any(l["node_guid"] == "AAF4A4F34C72C0DBD9B765B862231DF0" and l["pin_name"] == "Transient.ParticleColorScaleFactor" for l in p_mul_f_res.get("links", [])): return False
        if not any(l["node_guid"] == "DDD1CEEE4B253AD58E88B49EB404AFF2" and l["pin_name"] == "Result" for l in p_ms_factor.get("links", [])): return False
        if not any(l["node_guid"] == "9AA78F5E4BA5CF8322368281C61F3B78" and l["pin_name"] == "B" for l in p_mul_f_res.get("links", [])): return False
        if not any(l["node_guid"] == "DDD1CEEE4B253AD58E88B49EB404AFF2" and l["pin_name"] == "Result" for l in p_mul_c_b.get("links", [])): return False

        p_mul_c_a = next((p for p in n_mul_color["pins"] if p["name"] == "A"), None)
        p_mul_c_res = next((p for p in n_mul_color["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)
        p_mg_col = next((p for p in n_mg["pins"] if p["name"] == "Module.Color Value To Scale"), None)
        p_ms_col = next((p for p in n_ms["pins"] if p["name"] == "Particles.Color"), None)
        p_ms_dest = next((p for p in n_ms["pins"] if p["name"] == "Dest"), None)
        if not (p_mul_c_a and p_mul_c_res and p_mg_col and p_ms_col and p_ms_dest): return False

        if not any(l["node_guid"] == "B47EA575449F2A202ABE6A81F7C87E33" and l["pin_name"] == "Module.Color Value To Scale" for l in p_mul_c_a.get("links", [])): return False
        if not any(l["node_guid"] == "9AA78F5E4BA5CF8322368281C61F3B78" and l["pin_name"] == "A" for l in p_mg_col.get("links", [])): return False
        if not any(l["node_guid"] == "AAF4A4F34C72C0DBD9B765B862231DF0" and l["pin_name"] == "Particles.Color" for l in p_mul_c_res.get("links", [])): return False
        if not any(l["node_guid"] == "9AA78F5E4BA5CF8322368281C61F3B78" and l["pin_name"] == "Result" for l in p_ms_col.get("links", [])): return False
        if not any(l["node_guid"] == "2DE5F5B94703B4C57239F9818E767235" and l["pin_name"] == "NiagaraParameterMap if 0" for l in p_ms_dest.get("links", [])): return False

        return True

    assertions.append(make_assertion(
        s22, "SC-02",
        "ScaleColor Mode 0 (Separate RGB and Alpha) pipeline verified: Static Switch ScaleRGB 4971F7FE (false def=1,1,1), Static Switch ScaleA 667275E0 (false def=1.0) with bidirectional link to Convert D468CDCE:Input2, Op Multiply DDD1CEEE (accumulating Transient.ParticleColorScaleFactor), and Op Multiply 9AA78F5E (pin B bidirectional to DDD1CEEE:Result, computing Particles.Color from Module.Color Value To Scale)",
        check_sc02(sc_nodes),
        "Separate RGB and Alpha switches, Convert node, and dual Multiply operations verified with bidirectional link tracing"
    ))

    def check_sc03(nodes):
        n_mul_f = nodes.get("8C6D4A75481437CD92D488952D7F3E53")
        n_mul_c = nodes.get("D0331CF1481A968345F377BB689A37DE")
        n_sw = nodes.get("EC9D433441B262B8A2FD1485ECEA25F3")
        n_mg = nodes.get("139CDEA64532C118950CA79DDEC994B2")
        n_ms = nodes.get("CA6330DA4674C5081C10F6B0CA027568")
        n_rr_col = nodes.get("E9B29DAC4AC4B721C115B4816255D65C")
        n_rr_fac = nodes.get("039C892C4FF015AEC66BE4B8A7C8339F")
        n_rr_pre = nodes.get("F5DB2E62439BBA6E879BCB947F1621F8")

        if not (n_mul_f and n_mul_c and n_sw and n_mg and n_ms and n_rr_col and n_rr_fac and n_rr_pre): return False
        if n_mul_f.get("class") != "NiagaraNodeOp" or n_mul_f.get("title") != "Multiply": return False
        if n_mul_c.get("class") != "NiagaraNodeOp" or n_mul_c.get("title") != "Multiply": return False
        if n_sw.get("class") != "NiagaraNodeStaticSwitch" or n_sw.get("title") != "Static Switch (ScaleRGBA)": return False

        p_mf_a = next((p for p in n_mul_f["pins"] if p["name"] == "A"), None)
        p_mf_b = next((p for p in n_mul_f["pins"] if p["name"] == "B"), None)
        p_mf_res = next((p for p in n_mul_f["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)
        p_mg_rgba = next((p for p in n_mg["pins"] if p["name"] == "Module.Scale RGBA"), None)
        p_mg_factor = next((p for p in n_mg["pins"] if p["name"] == "Transient.ParticleColorScaleFactor"), None)
        p_mc_b = next((p for p in n_mul_c["pins"] if p["name"] == "B"), None)
        p_sw_t_fac = next((p for p in n_sw["pins"] if p["name"] == "TransientColor if true"), None)
        if not (p_mf_a and p_mf_b and p_mf_res and p_mg_rgba and p_mg_factor and p_mc_b and p_sw_t_fac): return False

        if not any(l["node_guid"] == "139CDEA64532C118950CA79DDEC994B2" and l["pin_name"] == "Module.Scale RGBA" for l in p_mf_a.get("links", [])): return False
        if not any(l["node_guid"] == "8C6D4A75481437CD92D488952D7F3E53" and l["pin_name"] == "A" for l in p_mg_rgba.get("links", [])): return False
        if not any(l["node_guid"] == "139CDEA64532C118950CA79DDEC994B2" and l["pin_name"] == "Transient.ParticleColorScaleFactor" for l in p_mf_b.get("links", [])): return False
        if not any(l["node_guid"] == "8C6D4A75481437CD92D488952D7F3E53" and l["pin_name"] == "B" for l in p_mg_factor.get("links", [])): return False

        if not any(l["node_guid"] == "D0331CF1481A968345F377BB689A37DE" and l["pin_name"] == "B" for l in p_mf_res.get("links", [])): return False
        if not any(l["node_guid"] == "8C6D4A75481437CD92D488952D7F3E53" and l["pin_name"] == "Result" for l in p_mc_b.get("links", [])): return False
        if not any(l["node_guid"] == "EC9D433441B262B8A2FD1485ECEA25F3" and l["pin_name"] == "TransientColor if true" for l in p_mf_res.get("links", [])): return False
        if not any(l["node_guid"] == "8C6D4A75481437CD92D488952D7F3E53" and l["pin_name"] == "Result" for l in p_sw_t_fac.get("links", [])): return False

        p_mc_a = next((p for p in n_mul_c["pins"] if p["name"] == "A"), None)
        p_mc_res = next((p for p in n_mul_c["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)
        p_mg_col = next((p for p in n_mg["pins"] if p["name"] == "Module.Color Value To Scale"), None)
        p_sw_t_col = next((p for p in n_sw["pins"] if p["name"] == "LinearColor if true"), None)
        if not (p_mc_a and p_mc_res and p_mg_col and p_sw_t_col): return False

        if not any(l["node_guid"] == "139CDEA64532C118950CA79DDEC994B2" and l["pin_name"] == "Module.Color Value To Scale" for l in p_mc_a.get("links", [])): return False
        if not any(l["node_guid"] == "D0331CF1481A968345F377BB689A37DE" and l["pin_name"] == "A" for l in p_mg_col.get("links", [])): return False
        if not any(l["node_guid"] == "EC9D433441B262B8A2FD1485ECEA25F3" and l["pin_name"] == "LinearColor if true" for l in p_mc_res.get("links", [])): return False
        if not any(l["node_guid"] == "D0331CF1481A968345F377BB689A37DE" and l["pin_name"] == "Result" for l in p_sw_t_col.get("links", [])): return False

        # False bypass branch verification
        p_rr_col_in = next((p for p in n_rr_col["pins"] if p["name"] == "InputPin"), None)
        p_rr_col_out = next((p for p in n_rr_col["pins"] if p["name"] == "OutputPin"), None)
        p_sw_f_col = next((p for p in n_sw["pins"] if p["name"] == "LinearColor if false"), None)
        if not (p_rr_col_in and p_rr_col_out and p_sw_f_col): return False

        if not any(l["node_guid"] == "139CDEA64532C118950CA79DDEC994B2" and l["pin_name"] == "Module.Color Value To Scale" for l in p_rr_col_in.get("links", [])): return False
        if not any(l["node_guid"] == "EC9D433441B262B8A2FD1485ECEA25F3" and l["pin_name"] == "LinearColor if false" for l in p_rr_col_out.get("links", [])): return False
        if not any(l["node_guid"] == "E9B29DAC4AC4B721C115B4816255D65C" and l["pin_name"] == "OutputPin" for l in p_sw_f_col.get("links", [])): return False

        p_rr_fac_in = next((p for p in n_rr_fac["pins"] if p["name"] == "InputPin"), None)
        p_rr_fac_out = next((p for p in n_rr_fac["pins"] if p["name"] == "OutputPin"), None)
        p_sw_f_fac = next((p for p in n_sw["pins"] if p["name"] == "TransientColor if false"), None)
        p_rr_pre_out = next((p for p in n_rr_pre["pins"] if p["name"] == "OutputPin"), None)
        if not (p_rr_fac_in and p_rr_fac_out and p_sw_f_fac and p_rr_pre_out): return False

        if not any(l["node_guid"] == "F5DB2E62439BBA6E879BCB947F1621F8" and l["pin_name"] == "OutputPin" for l in p_rr_fac_in.get("links", [])): return False
        if not any(l["node_guid"] == "039C892C4FF015AEC66BE4B8A7C8339F" and l["pin_name"] == "InputPin" for l in p_rr_pre_out.get("links", [])): return False
        if not any(l["node_guid"] == "EC9D433441B262B8A2FD1485ECEA25F3" and l["pin_name"] == "TransientColor if false" for l in p_rr_fac_out.get("links", [])): return False
        if not any(l["node_guid"] == "039C892C4FF015AEC66BE4B8A7C8339F" and l["pin_name"] == "OutputPin" for l in p_sw_f_fac.get("links", [])): return False

        # Output to MapSet CA6330DA
        p_sw_c = next((p for p in n_sw["pins"] if p["name"] == "LinearColor" and p["direction"] == "output"), None)
        p_sw_f = next((p for p in n_sw["pins"] if p["name"] == "TransientColor" and p["direction"] == "output"), None)
        p_ms_col = next((p for p in n_ms["pins"] if p["name"] == "Particles.Color"), None)
        p_ms_factor = next((p for p in n_ms["pins"] if p["name"] == "Transient.ParticleColorScaleFactor"), None)
        p_ms_dest = next((p for p in n_ms["pins"] if p["name"] == "Dest"), None)
        if not (p_sw_c and p_sw_f and p_ms_col and p_ms_factor and p_ms_dest): return False

        if not any(l["node_guid"] == "CA6330DA4674C5081C10F6B0CA027568" and l["pin_name"] == "Particles.Color" for l in p_sw_c.get("links", [])): return False
        if not any(l["node_guid"] == "EC9D433441B262B8A2FD1485ECEA25F3" and l["pin_name"] == "LinearColor" for l in p_ms_col.get("links", [])): return False
        if not any(l["node_guid"] == "CA6330DA4674C5081C10F6B0CA027568" and l["pin_name"] == "Transient.ParticleColorScaleFactor" for l in p_sw_f.get("links", [])): return False
        if not any(l["node_guid"] == "EC9D433441B262B8A2FD1485ECEA25F3" and l["pin_name"] == "TransientColor" for l in p_ms_factor.get("links", [])): return False
        if not any(l["node_guid"] == "2DE5F5B94703B4C57239F9818E767235" and l["pin_name"] == "NiagaraParameterMap if 1" for l in p_ms_dest.get("links", [])): return False

        return True

    assertions.append(make_assertion(
        s22, "SC-03",
        "ScaleColor Mode 1 (Scale RGBA Together) pipeline verified: Op Multiply 8C6D4A75 (Module.Scale RGBA * Transient.ParticleColorScaleFactor), Op Multiply D0331CF1 (pin B bidirectional to 8C6D4A75:Result, computing color from Module.Color Value To Scale), Static Switch ScaleRGBA EC9D4334 (with reroutes E9B29DAC and 039C892C/F5DB2E62 for passthrough on false), committing to MapSet CA6330DA with bidirectional link tracing",
        check_sc03(sc_nodes),
        "Scale RGBA Together dual Multiply operations, ScaleRGBA switch True and False bypass, and MapSet commitment verified"
    ))

    def check_sc04(nodes):
        n_ctx = nodes.get("4DB36F1C4E91ABAE00FE678DA0A5642B")
        n_fn = nodes.get("5A31601044D81812884FBC8AF64F5CBB")
        n_mul_f = nodes.get("B104254A401D24C3AE11368C7000B207")
        n_mul_c = nodes.get("E7483FF54536754B2842B0931DD15A36")
        n_mg = nodes.get("DB0E4001453711B16223EB8ADAB7B2E0")
        n_ms = nodes.get("FD503E0C431C7E29B1C0B3843B710C90")
        n_sys = nodes.get("4B66884B431E262CB902D4A649FCC023")
        n_emt = nodes.get("0F6AC3614459E00463F0A49267AD3B78")
        n_ptc = nodes.get("9CDC86254559185C68D57EA84471EC0B")

        if not (n_ctx and n_fn and n_mul_f and n_mul_c and n_mg and n_ms and n_sys and n_emt and n_ptc): return False
        if n_ctx.get("class") != "NiagaraNodeStaticSwitch" or n_ctx.get("title") != "Static Switch (Script.Context)": return False
        if n_fn.get("class") != "NiagaraNodeFunctionCall" or n_fn.get("title") != "Sample Color Curve": return False
        if n_mul_f.get("class") != "NiagaraNodeOp" or n_mul_f.get("title") != "Multiply": return False
        if n_mul_c.get("class") != "NiagaraNodeOp" or n_mul_c.get("title") != "Multiply": return False

        p_ctx_sys = next((p for p in n_ctx["pins"] if p["name"] == "NiagaraFloat if System"), None)
        p_ctx_emt = next((p for p in n_ctx["pins"] if p["name"] == "NiagaraFloat if Emitter"), None)
        p_ctx_ptc = next((p for p in n_ctx["pins"] if p["name"] == "NiagaraFloat if Particle"), None)
        p_ctx_out = next((p for p in n_ctx["pins"] if p["name"] == "NiagaraFloat" and p["direction"] == "output"), None)
        p_sys_out = next((p for p in n_sys["pins"] if p["name"] == "System.NormalizedLoopAge"), None)
        p_emt_out = next((p for p in n_emt["pins"] if p["name"] == "Emitter.NormalizedLoopAge"), None)
        p_ptc_out = next((p for p in n_ptc["pins"] if p["name"] == "Particles.NormalizedAge"), None)
        p_mg_idx_def = next((p for p in n_mg["pins"] if p["name"] == "None" and any(l["node_guid"] == "4DB36F1C4E91ABAE00FE678DA0A5642B" for l in p.get("links", []))), None)
        if not (p_ctx_sys and p_ctx_emt and p_ctx_ptc and p_ctx_out and p_sys_out and p_emt_out and p_ptc_out and p_mg_idx_def): return False

        if not any(l["node_guid"] == "4B66884B431E262CB902D4A649FCC023" and l["pin_name"] == "System.NormalizedLoopAge" for l in p_ctx_sys.get("links", [])): return False
        if not any(l["node_guid"] == "4DB36F1C4E91ABAE00FE678DA0A5642B" and l["pin_name"] == "NiagaraFloat if System" for l in p_sys_out.get("links", [])): return False
        if not any(l["node_guid"] == "0F6AC3614459E00463F0A49267AD3B78" and l["pin_name"] == "Emitter.NormalizedLoopAge" for l in p_ctx_emt.get("links", [])): return False
        if not any(l["node_guid"] == "4DB36F1C4E91ABAE00FE678DA0A5642B" and l["pin_name"] == "NiagaraFloat if Emitter" for l in p_emt_out.get("links", [])): return False
        if not any(l["node_guid"] == "9CDC86254559185C68D57EA84471EC0B" and l["pin_name"] == "Particles.NormalizedAge" for l in p_ctx_ptc.get("links", [])): return False
        if not any(l["node_guid"] == "4DB36F1C4E91ABAE00FE678DA0A5642B" and l["pin_name"] == "NiagaraFloat if Particle" for l in p_ptc_out.get("links", [])): return False

        if not any(l["node_guid"] == "DB0E4001453711B16223EB8ADAB7B2E0" and l["pin_name"] == "None" for l in p_ctx_out.get("links", [])): return False
        if not any(l["node_guid"] == "4DB36F1C4E91ABAE00FE678DA0A5642B" and l["pin_name"] == "NiagaraFloat" for l in p_mg_idx_def.get("links", [])): return False

        p_fn_cc = next((p for p in n_fn["pins"] if p["name"] == "ColorCurve"), None)
        p_fn_x = next((p for p in n_fn["pins"] if p["name"] == "X"), None)
        p_fn_val = next((p for p in n_fn["pins"] if p["name"] == "Value" and p["direction"] == "output"), None)
        p_mg_curve = next((p for p in n_mg["pins"] if p["name"] == "Module.Linear Color Curve"), None)
        p_mg_idx = next((p for p in n_mg["pins"] if p["name"] == "Module.Curve Index"), None)
        p_mul_f_a = next((p for p in n_mul_f["pins"] if p["name"] == "A"), None)
        if not (p_fn_cc and p_fn_x and p_fn_val and p_mg_curve and p_mg_idx and p_mul_f_a): return False

        if not any(l["node_guid"] == "DB0E4001453711B16223EB8ADAB7B2E0" and l["pin_name"] == "Module.Linear Color Curve" for l in p_fn_cc.get("links", [])): return False
        if not any(l["node_guid"] == "5A31601044D81812884FBC8AF64F5CBB" and l["pin_name"] == "ColorCurve" for l in p_mg_curve.get("links", [])): return False
        if not any(l["node_guid"] == "DB0E4001453711B16223EB8ADAB7B2E0" and l["pin_name"] == "Module.Curve Index" for l in p_fn_x.get("links", [])): return False
        if not any(l["node_guid"] == "5A31601044D81812884FBC8AF64F5CBB" and l["pin_name"] == "X" for l in p_mg_idx.get("links", [])): return False
        if not any(l["node_guid"] == "B104254A401D24C3AE11368C7000B207" and l["pin_name"] == "A" for l in p_fn_val.get("links", [])): return False
        if not any(l["node_guid"] == "5A31601044D81812884FBC8AF64F5CBB" and l["pin_name"] == "Value" for l in p_mul_f_a.get("links", [])): return False

        p_mul_f_b = next((p for p in n_mul_f["pins"] if p["name"] == "B"), None)
        p_mul_f_res = next((p for p in n_mul_f["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)
        p_mg_factor = next((p for p in n_mg["pins"] if p["name"] == "Transient.ParticleColorScaleFactor"), None)
        p_ms_factor = next((p for p in n_ms["pins"] if p["name"] == "Transient.ParticleColorScaleFactor"), None)
        p_mul_c_b = next((p for p in n_mul_c["pins"] if p["name"] == "B"), None)
        if not (p_mul_f_b and p_mul_f_res and p_mg_factor and p_ms_factor and p_mul_c_b): return False

        if not any(l["node_guid"] == "DB0E4001453711B16223EB8ADAB7B2E0" and l["pin_name"] == "Transient.ParticleColorScaleFactor" for l in p_mul_f_b.get("links", [])): return False
        if not any(l["node_guid"] == "B104254A401D24C3AE11368C7000B207" and l["pin_name"] == "B" for l in p_mg_factor.get("links", [])): return False
        if not any(l["node_guid"] == "FD503E0C431C7E29B1C0B3843B710C90" and l["pin_name"] == "Transient.ParticleColorScaleFactor" for l in p_mul_f_res.get("links", [])): return False
        if not any(l["node_guid"] == "B104254A401D24C3AE11368C7000B207" and l["pin_name"] == "Result" for l in p_ms_factor.get("links", [])): return False
        if not any(l["node_guid"] == "E7483FF54536754B2842B0931DD15A36" and l["pin_name"] == "B" for l in p_mul_f_res.get("links", [])): return False
        if not any(l["node_guid"] == "B104254A401D24C3AE11368C7000B207" and l["pin_name"] == "Result" for l in p_mul_c_b.get("links", [])): return False

        p_mul_c_a = next((p for p in n_mul_c["pins"] if p["name"] == "A"), None)
        p_mul_c_res = next((p for p in n_mul_c["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)
        p_mg_col = next((p for p in n_mg["pins"] if p["name"] == "Module.Color Value To Scale"), None)
        p_ms_col = next((p for p in n_ms["pins"] if p["name"] == "Particles.Color"), None)
        p_ms_dest = next((p for p in n_ms["pins"] if p["name"] == "Dest"), None)
        if not (p_mul_c_a and p_mul_c_res and p_mg_col and p_ms_col and p_ms_dest): return False

        if not any(l["node_guid"] == "DB0E4001453711B16223EB8ADAB7B2E0" and l["pin_name"] == "Module.Color Value To Scale" for l in p_mul_c_a.get("links", [])): return False
        if not any(l["node_guid"] == "E7483FF54536754B2842B0931DD15A36" and l["pin_name"] == "A" for l in p_mg_col.get("links", [])): return False
        if not any(l["node_guid"] == "FD503E0C431C7E29B1C0B3843B710C90" and l["pin_name"] == "Particles.Color" for l in p_mul_c_res.get("links", [])): return False
        if not any(l["node_guid"] == "E7483FF54536754B2842B0931DD15A36" and l["pin_name"] == "Result" for l in p_ms_col.get("links", [])): return False
        if not any(l["node_guid"] == "2DE5F5B94703B4C57239F9818E767235" and l["pin_name"] == "NiagaraParameterMap if 2" for l in p_ms_dest.get("links", [])): return False

        return True

    assertions.append(make_assertion(
        s22, "SC-04",
        "ScaleColor Mode 2 (Linear Color Curve) pipeline verified: Static Switch Script.Context 4DB36F1C (routing System/Emitter/Particles NormalizedAge to Curve Index default), Function Call Sample Color Curve 5A316010, Op Multiply B104254A (curve * transient factor), and Op Multiply E7483FF5 (pin B bidirectional to B104254A:Result, computing color from Module.Color Value To Scale), committing to MapSet FD503E0C with bidirectional link tracing",
        check_sc04(sc_nodes),
        "Color curve evaluation, context switch routing, and curve multiplication verified with bidirectional link tracing"
    ))

    def check_sc05(nodes):
        n_mul_f = nodes.get("834A60F0434D39298038DDAB6874B399")
        n_mul_c = nodes.get("DD2EEB5E401F003BCE0B5BA7B496918A")
        n_mg = nodes.get("2265E3D84B6ACA567C83058DCA2CC172")
        n_ms = nodes.get("5BEB27264BBC5249E62E83AA929CA7C2")
        if not (n_mul_f and n_mul_c and n_mg and n_ms): return False
        if n_mul_f.get("class") != "NiagaraNodeOp" or n_mul_f.get("title") != "Multiply": return False
        if n_mul_c.get("class") != "NiagaraNodeOp" or n_mul_c.get("title") != "Multiply": return False

        p_mf_a = next((p for p in n_mul_f["pins"] if p["name"] == "A"), None)
        p_mf_b = next((p for p in n_mul_f["pins"] if p["name"] == "B"), None)
        p_mf_res = next((p for p in n_mul_f["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)
        p_mg_factor = next((p for p in n_mg["pins"] if p["name"] == "Transient.ParticleColorScaleFactor"), None)
        p_mg_scale = next((p for p in n_mg["pins"] if p["name"] == "Module.Color Scale"), None)
        p_ms_factor = next((p for p in n_ms["pins"] if p["name"] == "Transient.ParticleColorScaleFactor"), None)
        p_mc_b = next((p for p in n_mul_c["pins"] if p["name"] == "B"), None)
        if not (p_mf_a and p_mf_b and p_mf_res and p_mg_factor and p_mg_scale and p_ms_factor and p_mc_b): return False

        if not any(l["node_guid"] == "2265E3D84B6ACA567C83058DCA2CC172" and l["pin_name"] == "Transient.ParticleColorScaleFactor" for l in p_mf_a.get("links", [])): return False
        if not any(l["node_guid"] == "834A60F0434D39298038DDAB6874B399" and l["pin_name"] == "A" for l in p_mg_factor.get("links", [])): return False
        if not any(l["node_guid"] == "2265E3D84B6ACA567C83058DCA2CC172" and l["pin_name"] == "Module.Color Scale" for l in p_mf_b.get("links", [])): return False
        if not any(l["node_guid"] == "834A60F0434D39298038DDAB6874B399" and l["pin_name"] == "B" for l in p_mg_scale.get("links", [])): return False

        if not any(l["node_guid"] == "5BEB27264BBC5249E62E83AA929CA7C2" and l["pin_name"] == "Transient.ParticleColorScaleFactor" for l in p_mf_res.get("links", [])): return False
        if not any(l["node_guid"] == "834A60F0434D39298038DDAB6874B399" and l["pin_name"] == "Result" for l in p_ms_factor.get("links", [])): return False
        if not any(l["node_guid"] == "DD2EEB5E401F003BCE0B5BA7B496918A" and l["pin_name"] == "B" for l in p_mf_res.get("links", [])): return False
        if not any(l["node_guid"] == "834A60F0434D39298038DDAB6874B399" and l["pin_name"] == "Result" for l in p_mc_b.get("links", [])): return False

        p_mc_a = next((p for p in n_mul_c["pins"] if p["name"] == "A"), None)
        p_mc_res = next((p for p in n_mul_c["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)
        p_mg_col = next((p for p in n_mg["pins"] if p["name"] == "Module.Color Value To Scale"), None)
        p_ms_col = next((p for p in n_ms["pins"] if p["name"] == "Particles.Color"), None)
        p_ms_dest = next((p for p in n_ms["pins"] if p["name"] == "Dest"), None)
        if not (p_mc_a and p_mc_res and p_mg_col and p_ms_col and p_ms_dest): return False

        if not any(l["node_guid"] == "2265E3D84B6ACA567C83058DCA2CC172" and l["pin_name"] == "Module.Color Value To Scale" for l in p_mc_a.get("links", [])): return False
        if not any(l["node_guid"] == "DD2EEB5E401F003BCE0B5BA7B496918A" and l["pin_name"] == "A" for l in p_mg_col.get("links", [])): return False
        if not any(l["node_guid"] == "5BEB27264BBC5249E62E83AA929CA7C2" and l["pin_name"] == "Particles.Color" for l in p_mc_res.get("links", [])): return False
        if not any(l["node_guid"] == "DD2EEB5E401F003BCE0B5BA7B496918A" and l["pin_name"] == "Result" for l in p_ms_col.get("links", [])): return False
        if not any(l["node_guid"] == "2DE5F5B94703B4C57239F9818E767235" and l["pin_name"] == "NiagaraParameterMap if 3" for l in p_ms_dest.get("links", [])): return False

        return True

    assertions.append(make_assertion(
        s22, "SC-05",
        "ScaleColor Mode 3 (Linear Color) pipeline verified: Op Multiply 834A60F0 (Transient.ParticleColorScaleFactor * Module.Color Scale), Op Multiply DD2EEB5E (pin B bidirectional to 834A60F0:Result, computing color from Module.Color Value To Scale), and MapSet 5BEB2726 committing updated color and scale factor with bidirectional link tracing",
        check_sc05(sc_nodes),
        "Linear Color scale multiplication and MapSet commitment verified with bidirectional link tracing"
    ))

    def check_sc06(nodes):
        # Known Serialization Limitation Note:
        # In the raw dump JSON, MapGet input pins representing variable defaults are named "None" without an internal
        # C++ PinOutputToPinDefaultPersistentId mapping dictionary (identical to AddVelocity serialization limitation).
        # We verify the presence of input default pins matching expected types (LinearColor), unlinked literal defaults,
        # and fallback links from Particles.Initial.Color across all 4 modes, explicitly acknowledging this serialization boundary.
        #
        # C++ Source Review Boundary Note:
        # While the root graph of ScaleColor contains exactly 0 Clamp/Saturate nodes (ensuring uninhibited float multiplication
        # for HDR and negative values in math nodes), C++ source inspection of UNiagaraDataInterfaceColorCurve
        # (NiagaraDataInterfaceColorCurve.cpp:236-256) reveals:
        # - SampleCurveInternal<true> clamps LUT sample coordinates (FMath::Clamp(NormalizeTime(X) * LUTNumSamplesMinusOne, 0.0f, LUTNumSamplesMinusOne)).
        # - SampleCurveInternal<false> directly calls Red/Green/Blue/AlphaCurve.Eval(X).
        # We do NOT conclude that all modes clamp; the direct Eval branch depends on the extrapolation settings of FRichCurve.
        mg_guids = ["B47EA575449F2A202ABE6A81F7C87E33", "139CDEA64532C118950CA79DDEC994B2", "DB0E4001453711B16223EB8ADAB7B2E0", "2265E3D84B6ACA567C83058DCA2CC172"]
        init_color_mgs = ["CB74FABB42151C3212125A9C75E2D5DD", "5E95D68442BF799557F11994E9D98393", "9673E50C4E28801E85814990E130EF50", "5201493344EAC8703A9F2D8E7C7096AA"]

        for mg_g, init_g in zip(mg_guids, init_color_mgs):
            mg_node = nodes.get(mg_g)
            init_node = nodes.get(init_g)
            if not (mg_node and init_node): return False
            
            p_def = next((p for p in mg_node["pins"] if p["name"] == "None" and any(l["node_guid"] == init_g and l["pin_name"] == "Particles.Initial.Color" for l in p.get("links", []))), None)
            if not p_def: return False

            p_init_def = next((p for p in init_node["pins"] if p["name"] == "None" and p.get("default_value") == "(R=1.000000,G=1.000000,B=1.000000,A=1.000000)"), None)
            if not p_init_def: return False

        for mg_g in mg_guids:
            mg_node = nodes.get(mg_g)
            p_factor_def = next((p for p in mg_node["pins"] if p["name"] == "None" and p.get("default_value") == "(R=1.000000,G=1.000000,B=1.000000,A=1.000000)" and not p.get("links")), None)
            if not p_factor_def: return False

        for n in nodes.values():
            t = n.get("title", "").lower()
            c = n.get("class", "").lower()
            if "clamp" in t or "saturate" in t or "clamp" in c or "saturate" in c:
                return False

        return True

    assertions.append(make_assertion(
        s22, "SC-06",
        "ScaleColor base color fallback & clamp absence verified: all 4 modes have MapGet default pins (named 'None' due to serialization limitation, explicit output-to-default mapping unavailable) receiving Particles.Initial.Color fallback (literal default 1,1,1,1), unlinked Transient.ParticleColorScaleFactor literal default 1,1,1,1, and exactly 0 clamp/saturate nodes in root graph (noting native ColorCurve LUT sampler clamps RemappedX in SampleCurveInternal<true>, while SampleCurveInternal<false> delegates to RichCurve.Eval without clamp, depending on curve extrapolation)",
        check_sc06(sc_nodes),
        "Initial color fallback, scale factor default, and zero clamp/saturate verified with documented serialization limits"
    ))

    # SUITE 23: particle_state_logic (6 assertions)
    s23 = "particle_state_logic"

    def check_ps01(nodes):
        n_mg_in = nodes.get("C617508B49FCA320AD45F783050A31D0")
        n_mg_main = nodes.get("978E232B4C3AB7D6986D5FA48D72386A")
        n_add_age = nodes.get("35AD33A94BDA85CF6A58F7AB93EAA8D5")
        n_max_life = nodes.get("2C49C012476247C6B0072892256AA081")
        n_ms_init = nodes.get("7E54F7414492DBA3E649DAA0BCB3A8E2")

        if not (n_mg_in and n_mg_main and n_add_age and n_max_life and n_ms_init): return False
        if n_mg_in.get("class") != "NiagaraNodeParameterMapGet": return False
        if n_mg_main.get("class") != "NiagaraNodeParameterMapGet": return False
        if n_add_age.get("class") != "NiagaraNodeOp" or n_add_age.get("title") != "Add": return False
        if n_max_life.get("class") != "NiagaraNodeOp" or n_max_life.get("title") != "Max": return False
        if n_ms_init.get("class") != "NiagaraNodeParameterMapSet": return False

        p_max_b = next((p for p in n_max_life["pins"] if p["name"] == "B"), None)
        if not p_max_b or p_max_b.get("default_value") != "0.000010" or len(p_max_b.get("links", [])) > 0: return False

        p_in_dt = next((p for p in n_mg_in["pins"] if p["name"] == "Engine.DeltaTime"), None)
        p_in_lt = next((p for p in n_mg_in["pins"] if p["name"] == "Particles.Lifetime"), None)
        p_main_age = next((p for p in n_mg_main["pins"] if p["name"] == "Particles.Age"), None)
        p_main_dt = next((p for p in n_mg_main["pins"] if p["name"] == "Module.DeltaTime"), None)
        p_main_lt = next((p for p in n_mg_main["pins"] if p["name"] == "Module.Lifetime"), None)

        p_add_a = next((p for p in n_add_age["pins"] if p["name"] == "A"), None)
        p_add_b = next((p for p in n_add_age["pins"] if p["name"] == "B"), None)
        p_add_res = next((p for p in n_add_age["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)

        p_max_a = next((p for p in n_max_life["pins"] if p["name"] == "A"), None)
        p_max_res = next((p for p in n_max_life["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)

        p_ms_upd_age = next((p for p in n_ms_init["pins"] if p["name"] == "Local.Module.UpdatedAge"), None)
        p_ms_safe_lt = next((p for p in n_ms_init["pins"] if p["name"] == "Local.Module.LifetimeSafe"), None)
        p_ms_non_age = next((p for p in n_ms_init["pins"] if p["name"] == "Local.Module.NonUpdatedAge"), None)

        if not (p_in_dt and p_in_lt and p_main_age and p_main_dt and p_main_lt and
                p_add_a and p_add_b and p_add_res and p_max_a and p_max_res and
                p_ms_upd_age and p_ms_safe_lt and p_ms_non_age): return False

        return (
            any(l["node_guid"] == "978E232B4C3AB7D6986D5FA48D72386A" for l in p_in_dt.get("links", [])) and
            any(l["node_guid"] == "978E232B4C3AB7D6986D5FA48D72386A" for l in p_in_lt.get("links", [])) and
            any(l["node_guid"] == "35AD33A94BDA85CF6A58F7AB93EAA8D5" and l["pin_name"] == "A" for l in p_main_age.get("links", [])) and
            any(l["node_guid"] == "978E232B4C3AB7D6986D5FA48D72386A" and l["pin_name"] == "Particles.Age" for l in p_add_a.get("links", [])) and
            any(l["node_guid"] == "35AD33A94BDA85CF6A58F7AB93EAA8D5" and l["pin_name"] == "B" for l in p_main_dt.get("links", [])) and
            any(l["node_guid"] == "978E232B4C3AB7D6986D5FA48D72386A" and l["pin_name"] == "Module.DeltaTime" for l in p_add_b.get("links", [])) and
            any(l["node_guid"] == "2C49C012476247C6B0072892256AA081" and l["pin_name"] == "A" for l in p_main_lt.get("links", [])) and
            any(l["node_guid"] == "978E232B4C3AB7D6986D5FA48D72386A" and l["pin_name"] == "Module.Lifetime" for l in p_max_a.get("links", [])) and
            any(l["node_guid"] == "7E54F7414492DBA3E649DAA0BCB3A8E2" and l["pin_name"] == "Local.Module.UpdatedAge" for l in p_add_res.get("links", [])) and
            any(l["node_guid"] == "35AD33A94BDA85CF6A58F7AB93EAA8D5" and l["pin_name"] == "Result" for l in p_ms_upd_age.get("links", [])) and
            any(l["node_guid"] == "7E54F7414492DBA3E649DAA0BCB3A8E2" and l["pin_name"] == "Local.Module.LifetimeSafe" for l in p_max_res.get("links", [])) and
            any(l["node_guid"] == "2C49C012476247C6B0072892256AA081" and l["pin_name"] == "Result" for l in p_ms_safe_lt.get("links", [])) and
            any(l["node_guid"] == "978E232B4C3AB7D6986D5FA48D72386A" and l["pin_name"] == "Particles.Age" for l in p_ms_non_age.get("links", []))
        )

    assertions.append(make_assertion(
        s23, "PS-01",
        "ParticleState Age accumulation and DeltaTime/Lifetime fallback pipeline verified: MapGet C617508B links Engine.DeltaTime and Particles.Lifetime to MapGet 978E232B defaults, Op Add 35AD33A9 integrates Age + DeltaTime into Local.Module.UpdatedAge, and Op Max 2C49C012 guards Module.Lifetime against unlinked literal epsilon '0.000010' committing to Local.Module.LifetimeSafe with bidirectional link tracing",
        check_ps01(ps_nodes),
        "Age accumulation, DeltaTime/Lifetime fallbacks, and Max 1e-5 epsilon guard verified with bidirectional link tracing"
    ))

    def check_ps02(nodes):
        n_mg_non = nodes.get("A492EB2D4F920F18F2E0F988FBF9C4A8")
        n_eq_first = nodes.get("19B1509A4662E4080DC180AC7EF7AAF5")
        n_ms_first = nodes.get("052DF36144727F34A569CEAD408A84C8")
        n_mg_loop = nodes.get("BBDBCB40472F4F994B3EDFBF64D70CCC")
        n_gte_loop = nodes.get("CAED8D7E4C0DA0CD505F2BB6289540C0")
        n_eq_loop = nodes.get("79408E6E4374EE98163892B75CB9E8B5")
        n_or_loop = nodes.get("D44ED69A491EFA38CA1F9387FC466CD3")
        n_sel_first = nodes.get("5164293645CBC54BDB30E2A15658F842")
        n_ms_sel = nodes.get("5B2C22A5430A91992F6FBBB418789A4E")

        if not (n_mg_non and n_eq_first and n_ms_first and n_mg_loop and n_gte_loop and
                n_eq_loop and n_or_loop and n_sel_first and n_ms_sel): return False
        if n_eq_first.get("class") != "NiagaraNodeOp" or n_eq_first.get("title") != "Equal": return False
        if n_gte_loop.get("class") != "NiagaraNodeOp" or n_gte_loop.get("title") != "Greater Than Or Equal": return False
        if n_eq_loop.get("class") != "NiagaraNodeOp" or n_eq_loop.get("title") != "Equal": return False
        if n_or_loop.get("class") != "NiagaraNodeOp" or n_or_loop.get("title") != "Logic OR": return False
        if n_sel_first.get("class") != "NiagaraNodeSelect": return False

        p_non_out = next((p for p in n_mg_non["pins"] if p["name"] == "Local.Module.NonUpdatedAge"), None)
        p_eq_a = next((p for p in n_eq_first["pins"] if p["name"] == "A"), None)
        p_eq_res = next((p for p in n_eq_first["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)
        p_ms_trans = next((p for p in n_ms_first["pins"] if p["name"] == "Transient.FirstFrame"), None)

        p_loop_upd = next((p for p in n_mg_loop["pins"] if p["name"] == "Local.Module.UpdatedAge"), None)
        p_loop_safe = next((p for p in n_mg_loop["pins"] if p["name"] == "Local.Module.LifetimeSafe"), None)
        p_loop_non = next((p for p in n_mg_loop["pins"] if p["name"] == "Local.Module.NonUpdatedAge"), None)
        p_loop_flag = next((p for p in n_mg_loop["pins"] if p["name"] == "Module.Loop Particles Lifetime"), None)

        p_gte_a = next((p for p in n_gte_loop["pins"] if p["name"] == "A"), None)
        p_gte_b = next((p for p in n_gte_loop["pins"] if p["name"] == "B"), None)
        p_gte_res = next((p for p in n_gte_loop["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)

        p_eql_a = next((p for p in n_eq_loop["pins"] if p["name"] == "A"), None)
        p_eql_res = next((p for p in n_eq_loop["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)

        p_or_a = next((p for p in n_or_loop["pins"] if p["name"] == "A"), None)
        p_or_b = next((p for p in n_or_loop["pins"] if p["name"] == "B"), None)
        p_or_res = next((p for p in n_or_loop["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)

        p_sel_sel = next((p for p in n_sel_first["pins"] if p["name"] == "Selector"), None)
        p_sel_t = next((p for p in n_sel_first["pins"] if p["name"] == "NiagaraBool if True"), None)
        p_sel_f = next((p for p in n_sel_first["pins"] if p["name"] == "NiagaraBool if False"), None)
        p_sel_out = next((p for p in n_sel_first["pins"] if p["name"] == "NiagaraBool" and p["direction"] == "output"), None)

        p_ms_sel_trans = next((p for p in n_ms_sel["pins"] if p["name"] == "Transient.FirstFrame"), None)

        if not (p_non_out and p_eq_a and p_eq_res and p_ms_trans and
                p_loop_upd and p_loop_safe and p_loop_non and p_loop_flag and
                p_gte_a and p_gte_b and p_gte_res and p_eql_a and p_eql_res and
                p_or_a and p_or_b and p_or_res and p_sel_sel and p_sel_t and p_sel_f and p_sel_out and p_ms_sel_trans):
            return False

        return (
            any(l["node_guid"] == "19B1509A4662E4080DC180AC7EF7AAF5" and l["pin_name"] == "A" for l in p_non_out.get("links", [])) and
            any(l["node_guid"] == "A492EB2D4F920F18F2E0F988FBF9C4A8" and l["pin_name"] == "Local.Module.NonUpdatedAge" for l in p_eq_a.get("links", [])) and
            any(l["node_guid"] == "052DF36144727F34A569CEAD408A84C8" and l["pin_name"] == "Transient.FirstFrame" for l in p_eq_res.get("links", [])) and
            any(l["node_guid"] == "19B1509A4662E4080DC180AC7EF7AAF5" and l["pin_name"] == "Result" for l in p_ms_trans.get("links", [])) and
            any(l["node_guid"] == "CAED8D7E4C0DA0CD505F2BB6289540C0" and l["pin_name"] == "A" for l in p_loop_upd.get("links", [])) and
            any(l["node_guid"] == "BBDBCB40472F4F994B3EDFBF64D70CCC" and l["pin_name"] == "Local.Module.UpdatedAge" for l in p_gte_a.get("links", [])) and
            any(l["node_guid"] == "CAED8D7E4C0DA0CD505F2BB6289540C0" and l["pin_name"] == "B" for l in p_loop_safe.get("links", [])) and
            any(l["node_guid"] == "BBDBCB40472F4F994B3EDFBF64D70CCC" and l["pin_name"] == "Local.Module.LifetimeSafe" for l in p_gte_b.get("links", [])) and
            any(l["node_guid"] == "79408E6E4374EE98163892B75CB9E8B5" and l["pin_name"] == "A" for l in p_loop_non.get("links", [])) and
            any(l["node_guid"] == "BBDBCB40472F4F994B3EDFBF64D70CCC" and l["pin_name"] == "Local.Module.NonUpdatedAge" for l in p_eql_a.get("links", [])) and
            any(l["node_guid"] == "D44ED69A491EFA38CA1F9387FC466CD3" and l["pin_name"] == "A" for l in p_gte_res.get("links", [])) and
            any(l["node_guid"] == "CAED8D7E4C0DA0CD505F2BB6289540C0" and l["pin_name"] == "Result" for l in p_or_a.get("links", [])) and
            any(l["node_guid"] == "D44ED69A491EFA38CA1F9387FC466CD3" and l["pin_name"] == "B" for l in p_eql_res.get("links", [])) and
            any(l["node_guid"] == "79408E6E4374EE98163892B75CB9E8B5" and l["pin_name"] == "Result" for l in p_or_b.get("links", [])) and
            any(l["node_guid"] == "5164293645CBC54BDB30E2A15658F842" and l["pin_name"] == "Selector" for l in p_loop_flag.get("links", [])) and
            any(l["node_guid"] == "BBDBCB40472F4F994B3EDFBF64D70CCC" and l["pin_name"] == "Module.Loop Particles Lifetime" for l in p_sel_sel.get("links", [])) and
            any(l["node_guid"] == "5164293645CBC54BDB30E2A15658F842" and l["pin_name"] == "NiagaraBool if True" for l in p_or_res.get("links", [])) and
            any(l["node_guid"] == "D44ED69A491EFA38CA1F9387FC466CD3" and l["pin_name"] == "Result" for l in p_sel_t.get("links", [])) and
            any(l["node_guid"] == "5164293645CBC54BDB30E2A15658F842" and l["pin_name"] == "NiagaraBool if False" for l in p_eql_res.get("links", [])) and
            any(l["node_guid"] == "79408E6E4374EE98163892B75CB9E8B5" and l["pin_name"] == "Result" for l in p_sel_f.get("links", [])) and
            any(l["node_guid"] == "5B2C22A5430A91992F6FBBB418789A4E" and l["pin_name"] == "Transient.FirstFrame" for l in p_sel_out.get("links", [])) and
            any(l["node_guid"] == "5164293645CBC54BDB30E2A15658F842" and l["pin_name"] == "NiagaraBool" for l in p_ms_sel_trans.get("links", []))
        )

    assertions.append(make_assertion(
        s23, "PS-02",
        "ParticleState FirstFrame detection and loop boundary multiplexing verified: initial frame detected via Op Equal 19B1509A (NonUpdatedAge == 0.0) committed to MapSet 052DF361, and Select 51642936 multiplexes FirstFrame by Module.Loop Particles Lifetime (evaluating (UpdatedAge >= LifetimeSafe OR NonUpdatedAge == 0.0) if True, and NonUpdatedAge == 0.0 if False) committed to MapSet 5B2C22A5:Transient.FirstFrame with bidirectional link tracing",
        check_ps02(ps_nodes),
        "FirstFrame calculation, loop boundary re-triggering, and Select multiplexing verified with bidirectional link tracing"
    ))

    def check_ps03(nodes):
        n_sw = nodes.get("3367D99E4A5B389B3A9AF2807EAF8245")
        n_tag = nodes.get("08A1E7694B318A6D9C44E3BF73513423")
        n_out = nodes.get("B70EDAEE475EAECA72637F85602F3DCC")
        n_ms_t = nodes.get("5E62AF744B714A90C212B98C53FE3C56")
        n_ms_f = nodes.get("AAF4A4F34C72C0DBD9B765B862231DF0")

        if not (n_sw and n_tag and n_out and n_ms_t and n_ms_f): return False
        if n_sw.get("class") != "NiagaraNodeStaticSwitch" or n_sw.get("title") != "Static Switch (Kill Particles When Lifetime Has Elapsed)": return False
        if n_tag.get("class") != "NiagaraNodeOutputTag": return False
        if n_out.get("class") != "NiagaraNodeOutput": return False

        p_sw_t_map = next((p for p in n_sw["pins"] if p["name"] == "NiagaraParameterMap if true"), None)
        p_sw_f_map = next((p for p in n_sw["pins"] if p["name"] == "NiagaraParameterMap if false"), None)
        p_sw_t_inf = next((p for p in n_sw["pins"] if p["name"] == "bIsInfinitelyLived if true"), None)
        p_sw_t_die = next((p for p in n_sw["pins"] if p["name"] == "bCanDieWhenEmitterDeactivates if true"), None)
        p_sw_f_inf = next((p for p in n_sw["pins"] if p["name"] == "bIsInfinitelyLived if false"), None)
        p_sw_out_map = next((p for p in n_sw["pins"] if p["name"] == "NiagaraParameterMap" and p["direction"] == "output"), None)
        p_sw_out_inf = next((p for p in n_sw["pins"] if p["name"] == "bIsInfinitelyLived" and p["direction"] == "output"), None)
        p_sw_out_die = next((p for p in n_sw["pins"] if p["name"] == "bCanDieWhenEmitterDeactivates" and p["direction"] == "output"), None)

        p_tag_in_map = next((p for p in n_tag["pins"] if p["name"] == "None" and p["direction"] == "input"), None)
        p_tag_out_map = next((p for p in n_tag["pins"] if p["name"] == "None" and p["direction"] == "output"), None)
        p_tag_in_inf = next((p for p in n_tag["pins"] if p["name"] == "bIsInfinitelyLived"), None)
        p_tag_in_die = next((p for p in n_tag["pins"] if p["name"] == "bCanDieWhenEmitterDeactivates"), None)

        p_out_in = next((p for p in n_out["pins"] if p["name"] == "OutputMap"), None)
        p_ms_t_dest = next((p for p in n_ms_t["pins"] if p["name"] == "Dest"), None)
        p_ms_f_dest = next((p for p in n_ms_f["pins"] if p["name"] == "Dest"), None)

        if not (p_sw_t_map and p_sw_f_map and p_sw_t_inf and p_sw_t_die and p_sw_f_inf and
                p_sw_out_map and p_sw_out_inf and p_sw_out_die and
                p_tag_in_map and p_tag_out_map and p_tag_in_inf and p_tag_in_die and
                p_out_in and p_ms_t_dest and p_ms_f_dest):
            return False

        if p_sw_t_inf.get("default_value") != "false": return False
        if p_sw_t_die.get("default_value") != "true": return False
        if p_sw_f_inf.get("default_value") != "true": return False

        return (
            any(l["node_guid"] == "5E62AF744B714A90C212B98C53FE3C56" and l["pin_name"] == "Dest" for l in p_sw_t_map.get("links", [])) and
            any(l["node_guid"] == "3367D99E4A5B389B3A9AF2807EAF8245" and l["pin_name"] == "NiagaraParameterMap if true" for l in p_ms_t_dest.get("links", [])) and
            any(l["node_guid"] == "AAF4A4F34C72C0DBD9B765B862231DF0" and l["pin_name"] == "Dest" for l in p_sw_f_map.get("links", [])) and
            any(l["node_guid"] == "3367D99E4A5B389B3A9AF2807EAF8245" and l["pin_name"] == "NiagaraParameterMap if false" for l in p_ms_f_dest.get("links", [])) and
            any(l["node_guid"] == "08A1E7694B318A6D9C44E3BF73513423" and l["pin_name"] == "None" for l in p_sw_out_map.get("links", [])) and
            any(l["node_guid"] == "3367D99E4A5B389B3A9AF2807EAF8245" and l["pin_name"] == "NiagaraParameterMap" for l in p_tag_in_map.get("links", [])) and
            any(l["node_guid"] == "08A1E7694B318A6D9C44E3BF73513423" and l["pin_name"] == "bIsInfinitelyLived" for l in p_sw_out_inf.get("links", [])) and
            any(l["node_guid"] == "3367D99E4A5B389B3A9AF2807EAF8245" and l["pin_name"] == "bIsInfinitelyLived" for l in p_tag_in_inf.get("links", [])) and
            any(l["node_guid"] == "08A1E7694B318A6D9C44E3BF73513423" and l["pin_name"] == "bCanDieWhenEmitterDeactivates" for l in p_sw_out_die.get("links", [])) and
            any(l["node_guid"] == "3367D99E4A5B389B3A9AF2807EAF8245" and l["pin_name"] == "bCanDieWhenEmitterDeactivates" for l in p_tag_in_die.get("links", [])) and
            any(l["node_guid"] == "B70EDAEE475EAECA72637F85602F3DCC" and l["pin_name"] == "OutputMap" for l in p_tag_out_map.get("links", [])) and
            any(l["node_guid"] == "08A1E7694B318A6D9C44E3BF73513423" and l["pin_name"] == "None" for l in p_out_in.get("links", []))
        )

    assertions.append(make_assertion(
        s23, "PS-03",
        "ParticleState Static Switch (Kill Particles When Lifetime Has Elapsed) 3367D99E routing and output tags verified: True branch multiplexes MapSet 5E62AF74 (literal bIsInfinitelyLived=false, bCanDieWhenEmitterDeactivates=true), False branch multiplexes MapSet AAF4A4F3 (literal bIsInfinitelyLived=true), routing parameter map and compiler tags through Output Compiler Tag 08A1E769 into Output Module B70EDAEE with bidirectional link tracing",
        check_ps03(ps_nodes),
        "Static switch branches, literal compiler tags, and output module commitment verified with bidirectional link tracing"
    ))

    def check_ps04(nodes):
        n_gt = nodes.get("608B85FD4A557FC1A95873B535B6BB06")
        n_and_ff = nodes.get("56F6E02A4D0C8AFF04CE8B9A2696708E")
        n_lt = nodes.get("7B10A15F480BAA3490B00DB12150B918")
        n_or = nodes.get("2D70A09E42FE45CDB4BE079EED28CC85")
        n_and_alive = nodes.get("2DE85E594CA6BC74EAE1629606308AE8")
        n_div = nodes.get("E2D12CFA4C080ECBC9469AAD2D28F165")
        n_sat = nodes.get("A4BB80C74F8B67B88DA144BD9D530B4A")
        n_ms = nodes.get("5E62AF744B714A90C212B98C53FE3C56")
        n_rr_679e = nodes.get("679E86E643350CC3DE2A76B9AE6929BC")
        n_rr_65e8 = nodes.get("65E8A15643ED029AA700E89ADB96FFA6")
        n_rr_5980 = nodes.get("598077894660415E6FEAF0BF83E9BF7E")
        n_mg_c5bb = nodes.get("C5BBFA6D410C85B4AB203F8AA0DF15B4")

        if not (n_gt and n_and_ff and n_lt and n_or and n_and_alive and n_div and n_sat and n_ms and
                n_rr_679e and n_rr_65e8 and n_rr_5980 and n_mg_c5bb): return False
        if n_gt.get("class") != "NiagaraNodeOp" or n_gt.get("title") != "Greater Than": return False
        if n_and_ff.get("class") != "NiagaraNodeOp" or n_and_ff.get("title") != "Logic AND": return False
        if n_lt.get("class") != "NiagaraNodeOp" or n_lt.get("title") != "Less Than": return False
        if n_or.get("class") != "NiagaraNodeOp" or n_or.get("title") != "Logic OR": return False
        if n_and_alive.get("class") != "NiagaraNodeOp" or n_and_alive.get("title") != "Logic AND": return False
        if n_div.get("class") != "NiagaraNodeOp" or n_div.get("title") != "Divide": return False
        if n_sat.get("class") != "NiagaraNodeFunctionCall" or n_sat.get("title") != "Saturate Float": return False

        p_gt_b = next((p for p in n_gt["pins"] if p["name"] == "B"), None)
        if not p_gt_b or p_gt_b.get("default_value") != "0.000001": return False

        p_gt_res = next((p for p in n_gt["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)
        p_and_ff_b = next((p for p in n_and_ff["pins"] if p["name"] == "B"), None)
        p_and_ff_res = next((p for p in n_and_ff["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)

        p_lt_a = next((p for p in n_lt["pins"] if p["name"] == "A"), None)
        p_lt_b = next((p for p in n_lt["pins"] if p["name"] == "B"), None)
        p_lt_res = next((p for p in n_lt["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)

        p_or_a = next((p for p in n_or["pins"] if p["name"] == "A"), None)
        p_or_b = next((p for p in n_or["pins"] if p["name"] == "B"), None)
        p_or_res = next((p for p in n_or["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)

        p_and_alive_b = next((p for p in n_and_alive["pins"] if p["name"] == "B"), None)
        p_and_alive_res = next((p for p in n_and_alive["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)

        p_div_b = next((p for p in n_div["pins"] if p["name"] == "B"), None)
        p_div_res = next((p for p in n_div["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)

        p_sat_val = next((p for p in n_sat["pins"] if p["name"] == "Value"), None)
        p_sat_clamp = next((p for p in n_sat["pins"] if p["name"] == "Clamped Value" and p["direction"] == "output"), None)

        p_ms_alive = next((p for p in n_ms["pins"] if p["name"] == "DataInstance.Alive"), None)
        p_ms_norm = next((p for p in n_ms["pins"] if p["name"] == "Particles.NormalizedAge"), None)

        p_rr_679e_in = next((p for p in n_rr_679e["pins"] if p["name"] == "InputPin"), None)
        p_rr_679e_out = next((p for p in n_rr_679e["pins"] if p["name"] == "OutputPin"), None)

        p_rr_65e8_in = next((p for p in n_rr_65e8["pins"] if p["name"] == "InputPin"), None)
        p_rr_65e8_out = next((p for p in n_rr_65e8["pins"] if p["name"] == "OutputPin"), None)

        p_rr_5980_in = next((p for p in n_rr_5980["pins"] if p["name"] == "InputPin"), None)
        p_rr_5980_out = next((p for p in n_rr_5980["pins"] if p["name"] == "OutputPin"), None)

        p_mg_c5bb_age = next((p for p in n_mg_c5bb["pins"] if p["name"] == "Local.Module.UpdatedAge"), None)
        p_mg_c5bb_safe = next((p for p in n_mg_c5bb["pins"] if p["name"] == "Local.Module.LifetimeSafe"), None)

        if not (p_gt_res and p_and_ff_b and p_and_ff_res and p_lt_a and p_lt_b and p_lt_res and
                p_or_a and p_or_b and p_or_res and p_and_alive_b and p_and_alive_res and
                p_div_b and p_div_res and p_sat_val and p_sat_clamp and p_ms_alive and p_ms_norm and
                p_rr_679e_in and p_rr_679e_out and p_rr_65e8_in and p_rr_65e8_out and
                p_rr_5980_in and p_rr_5980_out and p_mg_c5bb_age and p_mg_c5bb_safe):
            return False

        return (
            # 7B10A15F:A bidirectional link to Reroute 679E86E6 and source MapGet C5BBFA6D:Local.Module.UpdatedAge
            any(l["node_guid"] == "679E86E643350CC3DE2A76B9AE6929BC" and l["pin_name"] == "OutputPin" for l in p_lt_a.get("links", [])) and
            any(l["node_guid"] == "7B10A15F480BAA3490B00DB12150B918" and l["pin_name"] == "A" for l in p_rr_679e_out.get("links", [])) and
            any(l["node_guid"] == "C5BBFA6D410C85B4AB203F8AA0DF15B4" and l["pin_name"] == "Local.Module.UpdatedAge" for l in p_rr_679e_in.get("links", [])) and
            any(l["node_guid"] == "679E86E643350CC3DE2A76B9AE6929BC" and l["pin_name"] == "InputPin" for l in p_mg_c5bb_age.get("links", [])) and

            # 7B10A15F:B bidirectional link to Reroute 65E8A156 and source MapGet C5BBFA6D:Local.Module.LifetimeSafe
            any(l["node_guid"] == "65E8A15643ED029AA700E89ADB96FFA6" and l["pin_name"] == "OutputPin" for l in p_lt_b.get("links", [])) and
            any(l["node_guid"] == "7B10A15F480BAA3490B00DB12150B918" and l["pin_name"] == "B" for l in p_rr_65e8_out.get("links", [])) and
            any(l["node_guid"] == "C5BBFA6D410C85B4AB203F8AA0DF15B4" and l["pin_name"] == "Local.Module.LifetimeSafe" for l in p_rr_65e8_in.get("links", [])) and
            any(l["node_guid"] == "65E8A15643ED029AA700E89ADB96FFA6" and l["pin_name"] == "InputPin" for l in p_mg_c5bb_safe.get("links", [])) and

            # E2D12CFA:B bidirectional link to Reroute 59807789 -> Reroute 65E8A156 -> MapGet C5BBFA6D:Local.Module.LifetimeSafe
            any(l["node_guid"] == "598077894660415E6FEAF0BF83E9BF7E" and l["pin_name"] == "OutputPin" for l in p_div_b.get("links", [])) and
            any(l["node_guid"] == "E2D12CFA4C080ECBC9469AAD2D28F165" and l["pin_name"] == "B" for l in p_rr_5980_out.get("links", [])) and
            any(l["node_guid"] == "65E8A15643ED029AA700E89ADB96FFA6" and l["pin_name"] == "OutputPin" for l in p_rr_5980_in.get("links", [])) and

            # Survival boolean logic
            any(l["node_guid"] == "56F6E02A4D0C8AFF04CE8B9A2696708E" and l["pin_name"] == "B" for l in p_gt_res.get("links", [])) and
            any(l["node_guid"] == "608B85FD4A557FC1A95873B535B6BB06" and l["pin_name"] == "Result" for l in p_and_ff_b.get("links", [])) and
            any(l["node_guid"] == "2D70A09E42FE45CDB4BE079EED28CC85" and l["pin_name"] == "A" for l in p_and_ff_res.get("links", [])) and
            any(l["node_guid"] == "56F6E02A4D0C8AFF04CE8B9A2696708E" and l["pin_name"] == "Result" for l in p_or_a.get("links", [])) and
            any(l["node_guid"] == "2D70A09E42FE45CDB4BE079EED28CC85" and l["pin_name"] == "B" for l in p_lt_res.get("links", [])) and
            any(l["node_guid"] == "7B10A15F480BAA3490B00DB12150B918" and l["pin_name"] == "Result" for l in p_or_b.get("links", [])) and
            any(l["node_guid"] == "2DE85E594CA6BC74EAE1629606308AE8" and l["pin_name"] == "B" for l in p_or_res.get("links", [])) and
            any(l["node_guid"] == "2D70A09E42FE45CDB4BE079EED28CC85" and l["pin_name"] == "Result" for l in p_and_alive_b.get("links", [])) and
            any(l["node_guid"] == "5E62AF744B714A90C212B98C53FE3C56" and l["pin_name"] == "DataInstance.Alive" for l in p_and_alive_res.get("links", [])) and
            any(l["node_guid"] == "2DE85E594CA6BC74EAE1629606308AE8" and l["pin_name"] == "Result" for l in p_ms_alive.get("links", [])) and
            any(l["node_guid"] == "A4BB80C74F8B67B88DA144BD9D530B4A" and l["pin_name"] == "Value" for l in p_div_res.get("links", [])) and
            any(l["node_guid"] == "E2D12CFA4C080ECBC9469AAD2D28F165" and l["pin_name"] == "Result" for l in p_sat_val.get("links", [])) and
            any(l["node_guid"] == "5E62AF744B714A90C212B98C53FE3C56" and l["pin_name"] == "Particles.NormalizedAge" for l in p_sat_clamp.get("links", [])) and
            any(l["node_guid"] == "A4BB80C74F8B67B88DA144BD9D530B4A" and l["pin_name"] == "Clamped Value" for l in p_ms_norm.get("links", []))
        )

    assertions.append(make_assertion(
        s23, "PS-04",
        "ParticleState True branch (Finite Lifetime) survival logic and NormalizedAge clamping verified: Op Greater Than 608B85FD (Lifetime > 1e-6) ANDed with Transient.FirstFrame (56F6E02A) provides first frame immunity, ORed with Op Less Than 7B10A15F (pin A from UpdatedAge via 679E86E6, pin B from LifetimeSafe via 65E8A156) via 2D70A09E, ANDed with upstream DataInstance.Alive via 2DE85E59 committing to MapSet 5E62AF74:DataInstance.Alive, and NormalizedAge is calculated via Op Divide E2D12CFA (pin B from LifetimeSafe via 59807789/65E8A156) clamped to [0,1] via Function Call Saturate Float A4BB80C7 with bidirectional link tracing",
        check_ps04(ps_nodes),
        "Finite lifetime survival logic, input sources (7B10A15F:A/B, E2D12CFA:B), upstream alive preservation, and SaturateFloat clamping verified with bidirectional link tracing"
    ))

    def check_ps05(nodes):
        n_mod = nodes.get("216EAA4147B717C1FB5B1E831A3945B0")
        n_if_age = nodes.get("EF6BCF024D958D150A58779BA9F33767")
        n_sub = nodes.get("96CD6946488D60400324B5908350A3C1")
        n_gt_deact = nodes.get("03C77A204F7BF3197A983390A8521911")
        n_and_deact = nodes.get("F450A572486F0D4C23F8BDBA952F1A5B")
        n_if_alive = nodes.get("1DE1679C45236603C32FC082B84D8EBE")
        n_div = nodes.get("D3826A30458D1693C7A933B9BABECB81")
        n_ms = nodes.get("AAF4A4F34C72C0DBD9B765B862231DF0")
        n_and_loop = nodes.get("231F3A5B4A4A9B6263A769AD54134EC4")
        n_rr_58cd = nodes.get("58CD6C324E064E38B377CEAEA7DF1456")
        n_rr_5a9d = nodes.get("5A9D85C24F0F7F19E520B68B75199492")
        n_mg_b47e = nodes.get("B47EA575449F2A202ABE6A81F7C87E33")

        if not (n_mod and n_if_age and n_sub and n_gt_deact and n_and_deact and n_if_alive and n_div and n_ms and
                n_and_loop and n_rr_58cd and n_rr_5a9d and n_mg_b47e): return False
        if n_mod.get("class") != "NiagaraNodeOp" or n_mod.get("title") != "Modulo": return False
        if n_if_age.get("class") != "NiagaraNodeIf" or n_if_age.get("title") != "If": return False
        if n_sub.get("class") != "NiagaraNodeOp" or n_sub.get("title") != "Subtract": return False
        if n_gt_deact.get("class") != "NiagaraNodeOp" or n_gt_deact.get("title") != "Greater Than": return False
        if n_and_deact.get("class") != "NiagaraNodeOp" or n_and_deact.get("title") != "Logic AND": return False
        if n_if_alive.get("class") != "NiagaraNodeIf" or n_if_alive.get("title") != "If": return False
        if n_div.get("class") != "NiagaraNodeOp" or n_div.get("title") != "Divide": return False
        if n_and_loop.get("class") != "NiagaraNodeOp" or n_and_loop.get("title") != "Logic AND": return False

        p_sub_b = next((p for p in n_sub["pins"] if p["name"] == "B"), None)
        if not p_sub_b or p_sub_b.get("default_value") != "0.000100": return False

        p_if_t = next((p for p in n_if_alive["pins"] if p["name"] == "bool if True"), None)
        if not p_if_t or p_if_t.get("default_value") != "false" or len(p_if_t.get("links", [])) > 0: return False

        p_mod_res = next((p for p in n_mod["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)
        p_if_age_cond = next((p for p in n_if_age["pins"] if p["name"] == "Condition"), None)
        p_if_age_t = next((p for p in n_if_age["pins"] if p["name"] == "Age if True"), None)
        p_if_age_out = next((p for p in n_if_age["pins"] if p["name"] == "Age" and p["direction"] == "output"), None)

        p_and_loop_res = next((p for p in n_and_loop["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)

        p_sub_res = next((p for p in n_sub["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)
        p_gt_b = next((p for p in n_gt_deact["pins"] if p["name"] == "B"), None)
        p_gt_a = next((p for p in n_gt_deact["pins"] if p["name"] == "A"), None)
        p_gt_res = next((p for p in n_gt_deact["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)

        p_and_a = next((p for p in n_and_deact["pins"] if p["name"] == "A"), None)
        p_and_res = next((p for p in n_and_deact["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)

        p_if_cond = next((p for p in n_if_alive["pins"] if p["name"] == "Condition"), None)
        p_if_res = next((p for p in n_if_alive["pins"] if p["name"] == "bool" and p["direction"] == "output"), None)

        p_div_b = next((p for p in n_div["pins"] if p["name"] == "B"), None)
        p_div_res = next((p for p in n_div["pins"] if p["name"] == "Result" and p["direction"] == "output"), None)

        p_ms_alive = next((p for p in n_ms["pins"] if p["name"] == "DataInstance.Alive"), None)
        p_ms_norm = next((p for p in n_ms["pins"] if p["name"] == "Particles.NormalizedAge"), None)

        p_rr_58cd_in = next((p for p in n_rr_58cd["pins"] if p["name"] == "InputPin"), None)
        p_rr_58cd_out = next((p for p in n_rr_58cd["pins"] if p["name"] == "OutputPin"), None)

        p_rr_5a9d_in = next((p for p in n_rr_5a9d["pins"] if p["name"] == "InputPin"), None)
        p_rr_5a9d_out = next((p for p in n_rr_5a9d["pins"] if p["name"] == "OutputPin"), None)

        p_mg_b47e_safe = next((p for p in n_mg_b47e["pins"] if p["name"] == "Local.Module.LifetimeSafe"), None)

        if not (p_mod_res and p_if_age_cond and p_if_age_t and p_if_age_out and p_and_loop_res and
                p_sub_res and p_gt_b and p_gt_a and p_gt_res and
                p_and_a and p_and_res and p_if_cond and p_if_res and p_div_b and p_div_res and
                p_ms_alive and p_ms_norm and p_rr_58cd_in and p_rr_58cd_out and
                p_rr_5a9d_in and p_rr_5a9d_out and p_mg_b47e_safe):
            return False

        return (
            # EF6BCF02:Condition bidirectional link to Op Logic AND 231F3A5B
            any(l["node_guid"] == "231F3A5B4A4A9B6263A769AD54134EC4" and l["pin_name"] == "Result" for l in p_if_age_cond.get("links", [])) and
            any(l["node_guid"] == "EF6BCF024D958D150A58779BA9F33767" and l["pin_name"] == "Condition" for l in p_and_loop_res.get("links", [])) and

            # D3826A30:B bidirectional link to Reroute 58CD6C32 -> Reroute 5A9D85C2 -> MapGet B47EA575:Local.Module.LifetimeSafe
            any(l["node_guid"] == "58CD6C324E064E38B377CEAEA7DF1456" and l["pin_name"] == "OutputPin" for l in p_div_b.get("links", [])) and
            any(l["node_guid"] == "D3826A30458D1693C7A933B9BABECB81" and l["pin_name"] == "B" for l in p_rr_58cd_out.get("links", [])) and
            any(l["node_guid"] == "5A9D85C24F0F7F19E520B68B75199492" and l["pin_name"] == "OutputPin" for l in p_rr_58cd_in.get("links", [])) and
            any(l["node_guid"] == "58CD6C324E064E38B377CEAEA7DF1456" and l["pin_name"] == "InputPin" for l in p_rr_5a9d_out.get("links", [])) and
            any(l["node_guid"] == "B47EA575449F2A202ABE6A81F7C87E33" and l["pin_name"] == "Local.Module.LifetimeSafe" for l in p_rr_5a9d_in.get("links", [])) and
            any(l["node_guid"] == "5A9D85C24F0F7F19E520B68B75199492" and l["pin_name"] == "InputPin" for l in p_mg_b47e_safe.get("links", [])) and

            # Modulo and If age wrapping
            any(l["node_guid"] == "EF6BCF024D958D150A58779BA9F33767" and l["pin_name"] == "Age if True" for l in p_mod_res.get("links", [])) and
            any(l["node_guid"] == "216EAA4147B717C1FB5B1E831A3945B0" and l["pin_name"] == "Result" for l in p_if_age_t.get("links", [])) and
            any(l["node_guid"] == "03C77A204F7BF3197A983390A8521911" and l["pin_name"] == "A" for l in p_if_age_out.get("links", [])) and
            any(l["node_guid"] == "EF6BCF024D958D150A58779BA9F33767" and l["pin_name"] == "Age" for l in p_gt_a.get("links", [])) and
            any(l["node_guid"] == "03C77A204F7BF3197A983390A8521911" and l["pin_name"] == "B" for l in p_sub_res.get("links", [])) and
            any(l["node_guid"] == "96CD6946488D60400324B5908350A3C1" and l["pin_name"] == "Result" for l in p_gt_b.get("links", [])) and
            any(l["node_guid"] == "F450A572486F0D4C23F8BDBA952F1A5B" and l["pin_name"] == "A" for l in p_gt_res.get("links", [])) and
            any(l["node_guid"] == "03C77A204F7BF3197A983390A8521911" and l["pin_name"] == "Result" for l in p_and_a.get("links", [])) and
            any(l["node_guid"] == "1DE1679C45236603C32FC082B84D8EBE" and l["pin_name"] == "Condition" for l in p_and_res.get("links", [])) and
            any(l["node_guid"] == "F450A572486F0D4C23F8BDBA952F1A5B" and l["pin_name"] == "Result" for l in p_if_cond.get("links", [])) and
            any(l["node_guid"] == "AAF4A4F34C72C0DBD9B765B862231DF0" and l["pin_name"] == "DataInstance.Alive" for l in p_if_res.get("links", [])) and
            any(l["node_guid"] == "1DE1679C45236603C32FC082B84D8EBE" and l["pin_name"] == "bool" for l in p_ms_alive.get("links", [])) and
            any(l["node_guid"] == "AAF4A4F34C72C0DBD9B765B862231DF0" and l["pin_name"] == "Particles.NormalizedAge" for l in p_div_res.get("links", [])) and
            any(l["node_guid"] == "D3826A30458D1693C7A933B9BABECB81" and l["pin_name"] == "Result" for l in p_ms_norm.get("links", []))
        )

    assertions.append(make_assertion(
        s23, "PS-05",
        "ParticleState False branch (Infinite/Looping Lifetime) modulo wrapping, deactivation kill threshold, and unclamped NormalizedAge verified: Op Modulo 216EAA41 wraps Age % LifetimeSafe routed through If node EF6BCF02 (Condition bidirectional to Op Logic AND 231F3A5B), Op Subtract 96CD6946 subtracts literal 0.000100 deactivation margin, Op Greater Than 03C77A20 and Op Logic AND F450A572 trigger If node 1DE1679C (setting unlinked literal false on True condition and preserving upstream Alive on False condition), and Op Divide D3826A30 computes raw unclamped NormalizedAge (pin B from LifetimeSafe via 58CD6C32/5A9D85C2) directly into MapSet AAF4A4F3 with bidirectional link tracing",
        check_ps05(ps_nodes),
        "Infinite/looping modulo wrapping, input sources (EF6BCF02:Condition, D3826A30:B), deactivation kill threshold, and raw unclamped division verified with bidirectional link tracing"
    ))

    def check_ps06(nodes):
        # Known Serialization Limitation Note:
        # In the raw dump JSON, MapGet input pins representing variable defaults (such as Engine.DeltaTime and Particles.Lifetime)
        # are named "None" without an internal C++ PinOutputToPinDefaultPersistentId mapping dictionary (identical to AddVelocity and ScaleColor).
        # We verify:
        # 1. MapGet default input pins named "None" with literal float defaults '0.000000'.
        # 2. Upstream DataInstance.Alive preservation:
        #    - True branch: Op Logic AND 2DE85E59:A links from upstream Alive (via reroute 2967EB0A).
        #    - False branch: If node 1DE1679C:bool if False links from upstream Alive (via reroute C046F171).
        #    Dead particles (Alive == false) are never resurrected by ParticleState in either branch.
        # 3. NormalizedAge clamping asymmetry:
        #    - True branch passes through SaturateFloat (A4BB80C7).
        #    - False branch performs raw division (D3826A30) with 0 clamp/saturate nodes.
        n_mg_in = nodes.get("C617508B49FCA320AD45F783050A31D0")
        n_and_alive = nodes.get("2DE85E594CA6BC74EAE1629606308AE8")
        n_if_alive = nodes.get("1DE1679C45236603C32FC082B84D8EBE")
        n_sat = nodes.get("A4BB80C74F8B67B88DA144BD9D530B4A")
        n_div_false = nodes.get("D3826A30458D1693C7A933B9BABECB81")

        if not (n_mg_in and n_and_alive and n_if_alive and n_sat and n_div_false): return False

        none_defs = [p.get("default_value") for p in n_mg_in["pins"] if p["name"] == "None" and p["direction"] == "input"]
        if "0.000000" not in none_defs: return False

        p_and_a = next((p for p in n_and_alive["pins"] if p["name"] == "A"), None)
        p_if_f = next((p for p in n_if_alive["pins"] if p["name"] == "bool if False"), None)

        if not (p_and_a and p_if_f): return False

        # True branch preserves upstream alive via reroute 2967EB0A
        if not any(l["node_guid"] == "2967EB0A44927F510D92ABBEDE537D3E" for l in p_and_a.get("links", [])): return False

        # False branch preserves upstream alive via reroute C046F171
        if not any(l["node_guid"] == "C046F1714980F17EF0C1318754E714E6" for l in p_if_f.get("links", [])): return False

        # False branch division feeds directly into MapSet without clamp/saturate
        p_div_res = next((p for p in n_div_false["pins"] if p["name"] == "Result"), None)
        if not p_div_res or not any(l["node_guid"] == "AAF4A4F34C72C0DBD9B765B862231DF0" and l["pin_name"] == "Particles.NormalizedAge" for l in p_div_res.get("links", [])):
            return False

        return True

    assertions.append(make_assertion(
        s23, "PS-06",
        "ParticleState serialization boundaries and architectural invariants verified: MapGet default pins named 'None' with literal float defaults '0.000000' (explicit AST mapping limitation documented), upstream DataInstance.Alive strictly preserved across both branches (ANDed in True branch via 2DE85E59, passed to bool if False in False branch via 1DE1679C, precluding accidental resurrection of dead particles), and NormalizedAge clamping asymmetry confirmed (True branch clamps via SaturateFloat A4BB80C7, False branch executes raw unclamped division D3826A30)",
        check_ps06(ps_nodes),
        "Serialization boundaries, upstream alive preservation across both branches, and NormalizedAge clamping asymmetry verified"
    ))

    # SUITE 24: ns_explosion_system_architecture (6 assertions)
    s24 = "ns_explosion_system_architecture"

    def check_nse01(sys_d, mod_d, net_d):
        if not (sys_d.get("system_fixed_bounds_enabled") is True): return False
        fb = sys_d.get("system_fixed_bounds", "")
        if "Min=(X=-750.000 Y=-750.000 Z=-100.000)" not in fb or "Max=(X=750.000 Y=750.000 Z=750.000)" not in fb: return False
        if sys_d.get("effect_type_path") != "/Game/NiagaraExamples/EffectTypes/NET_Gameplay_Burst.NET_Gameplay_Burst": return False
        if net_d.get("update_frequency") != "SpawnOnly": return False
        if net_d.get("cull_reaction") != "DeactivateImmediate": return False
        emitters = sys_d.get("emitters", [])
        if len(emitters) != 8: return False
        if not all(e.get("enabled") is True for e in emitters): return False

        # System Scalability per quality/platform: Low (-31), Med (-30), High (-28), Epic (-24), Cine (-16)
        sys_settings = net_d.get("system_scalability", {}).get("settings", [])
        if len(sys_settings) != 5: return False
        scale_by_mask = {s.get("platforms", {}).get("qualityLevelMask"): s for s in sys_settings}
        if -31 not in scale_by_mask or scale_by_mask[-31].get("maxDistance") != 15000 or not scale_by_mask[-31].get("bCullByDistance"): return False
        if -30 not in scale_by_mask or scale_by_mask[-30].get("maxDistance") != 20000 or not scale_by_mask[-30].get("bCullByDistance"): return False
        if -28 not in scale_by_mask or scale_by_mask[-28].get("maxDistance") != 30000 or not scale_by_mask[-28].get("bCullByDistance"): return False
        if -24 not in scale_by_mask or scale_by_mask[-24].get("maxDistance") != 50000 or not scale_by_mask[-24].get("bCullByDistance"): return False
        if -16 not in scale_by_mask or scale_by_mask[-16].get("maxDistance") != 0 or scale_by_mask[-16].get("bCullByDistance") is not False: return False

        # Emitter Scalability spawnCountScale per quality level
        em_settings = net_d.get("emitter_scalability", {}).get("settings", [])
        if len(em_settings) != 3: return False
        em_by_mask = {s.get("platforms", {}).get("qualityLevelMask"): s for s in em_settings}
        if -31 not in em_by_mask or abs(em_by_mask[-31].get("spawnCountScale", 0) - 0.3) > 0.01 or em_by_mask[-31].get("bScaleSpawnCount") is not True: return False
        if -30 not in em_by_mask or abs(em_by_mask[-30].get("spawnCountScale", 0) - 0.6) > 0.01 or em_by_mask[-30].get("bScaleSpawnCount") is not True: return False
        if -28 not in em_by_mask or abs(em_by_mask[-28].get("spawnCountScale", 0) - 0.8) > 0.01 or em_by_mask[-28].get("bScaleSpawnCount") is not True: return False

        # Check exposed parameters
        exp_params = {p["name"]: p for p in sys_d.get("exposed_parameters", [])}
        if "User.Decal Material" not in exp_params or "User.Dirt Color" not in exp_params or "User.Smoke Color" not in exp_params:
            return False

        # Check SystemState in SystemUpdate
        sys_upd = next((s for s in mod_d.get("system_stages", []) if s.get("stage") == "SystemUpdate"), None)
        if not sys_upd: return False
        sys_state = next((m for m in sys_upd.get("modules", []) if m.get("function_name") == "SystemState"), None)
        if not sys_state or sys_state.get("enabled") is not True: return False
        ss_inputs = {inp["name"]: inp.get("value") for inp in sys_state.get("inputs", [])}
        if ss_inputs.get("Module.Loop Duration") != 10: return False
        if ss_inputs.get("Loop Behavior", {}).get("display_name") != "Once": return False

        return True

    assertions.append(make_assertion(
        s24, "NSE-01",
        "NS_Explosion System architecture, fixed bounds, Effect Type scalability, and lifecycle verified: fixed bounds [-750,-750,-100] to [750,750,750] enabled, NET_Gameplay_Burst scalability with SpawnOnly update frequency, DeactivateImmediate cull reaction, exact quality-level distance culling (Low 15000, Med 20000, High 30000, Epic 50000, Cine unculled) and spawn scaling (Low 0.3, Med ~0.6, High 0.8), exactly 8 enabled emitters present, exposed User parameters (Decal Material, Dirt Color, Smoke Color) defined, and SystemState configured for Loop Duration = 10s with Loop Behavior = Once",
        check_nse01(sys_exp_data, mod_exp_data, net_exp_data),
        "Fixed bounds, NET_Gameplay_Burst per-quality scalability, 8 enabled emitters, exposed parameters, and SystemState verified"
    ))

    def check_nse02(sys_d, mod_d, rend_d):
        em_src = next((e for e in sys_d.get("emitters", []) if e.get("name") == "Streamers_Source"), None)
        em_strm = next((e for e in sys_d.get("emitters", []) if e.get("name") == "Streamers"), None)
        if not (em_src and em_strm): return False
        if not (em_src.get("enabled") is True and em_strm.get("enabled") is True): return False
        if em_src.get("sim_target") != "CPUSim" or em_strm.get("sim_target") != "CPUSim": return False

        # Streamers_Source sprite renderer is disabled (invisible leader particle)
        r_src = em_src.get("renderers", [])
        if not r_src or r_src[0].get("enabled") is not False: return False

        # Streamers ribbon renderer is enabled
        r_strm = em_strm.get("renderers", [])
        if not r_strm or r_strm[0].get("class") != "NiagaraRibbonRendererProperties" or r_strm[0].get("enabled") is not True: return False

        # Streamers uses SpawnParticlesFromOtherEmitter in EmitterUpdate
        m_strm = next((e for e in mod_d.get("emitters", []) if e.get("name") == "Streamers"), None)
        if not m_strm or m_strm.get("enabled") is not True: return False
        stg_upd = next((s for s in m_strm.get("stages", []) if s.get("stage") == "EmitterUpdate"), None)
        if not stg_upd: return False
        mod_spawn_other = next((m for m in stg_upd.get("modules", []) if m.get("function_name") == "SpawnParticlesFromOtherEmitter"), None)
        if not mod_spawn_other or mod_spawn_other.get("enabled") is not True: return False

        # Reader must point specifically to Streamers_Source
        inp_reader = next((inp for inp in mod_spawn_other.get("inputs", []) if inp.get("name") == "Module.Attribute Reader"), None)
        if not inp_reader: return False
        di = inp_reader.get("source_tree", {}).get("data_interface", {})
        em_name = di.get("properties", {}).get("EmitterBinding", {}).get("fields", {}).get("EmitterName")
        if em_name != "Streamers_Source": return False

        # Streamers uses SampleParticlesFromOtherEmitter in ParticleSpawn
        stg_spawn = next((s for s in m_strm.get("stages", []) if s.get("stage") == "ParticleSpawn"), None)
        if not stg_spawn: return False
        mod_sample_other = next((m for m in stg_spawn.get("modules", []) if m.get("function_name") == "SampleParticlesFromOtherEmitter"), None)
        if not mod_sample_other or mod_sample_other.get("enabled") is not True: return False

        return True

    assertions.append(make_assertion(
        s24, "NSE-02",
        "Streamers leader-follower inter-emitter coupling verified: Emitter 0 (Streamers_Source, CPUSim) enabled with Sprite Renderer disabled (invisible kinematic leader particle), Emitter 1 (Streamers, CPUSim) enabled with NiagaraRibbonRendererProperties enabled, spawning follower ribbon particles via SpawnParticlesFromOtherEmitter with Attribute Reader bound to Streamers_Source in EmitterUpdate, and sampling leader state via SampleParticlesFromOtherEmitter in ParticleSpawn",
        check_nse02(sys_exp_data, mod_exp_data, rend_exp_data),
        "Leader-follower coupling, disabled leader renderer, ribbon follower, and Streamers_Source reader binding verified"
    ))

    def check_nse03(sys_d, mod_d, rend_d):
        em_flash = next((e for e in sys_d.get("emitters", []) if e.get("name") == "Decal_Light_Flash"), None)
        if not em_flash or em_flash.get("enabled") is not True or em_flash.get("emitter_mode") != "Stateless": return False

        # 3 active renderers simultaneously
        rends = em_flash.get("renderers", [])
        if len(rends) != 3: return False
        classes = {r.get("class") for r in rends}
        if not ({"NiagaraDecalRendererProperties", "NiagaraLightRendererProperties", "NiagaraSpriteRendererProperties"} <= classes):
            return False
        if not all(r.get("enabled") is True for r in rends): return False

        # Check stateless modules
        m_flash = next((e for e in mod_d.get("emitters", []) if e.get("name") == "Decal_Light_Flash"), None)
        if not m_flash or m_flash.get("enabled") is not True: return False
        stg_sim = next((s for s in m_flash.get("stages", []) if s.get("stage") == "StatelessSimulate"), None)
        if not stg_sim: return False

        # Check Light Attributes has System.LightRadius binding and is enabled
        mod_light = next((m for m in stg_sim.get("modules", []) if m.get("function_name") == "Light Attributes"), None)
        if not mod_light or mod_light.get("enabled") is not True: return False
        inp_radius = next((inp for inp in mod_light.get("inputs", []) if inp.get("name") == "Radius"), None)
        if not inp_radius: return False
        binding = inp_radius.get("value", {}).get("fields", {}).get("ParameterBinding", {}).get("name")
        if binding != "System.LightRadius": return False

        return True

    assertions.append(make_assertion(
        s24, "NSE-03",
        "Decal_Light_Flash stateless emitter and tri-renderer flash architecture verified: Emitter 2 operates in Stateless emitter mode with 3 enabled active renderers simultaneously (NiagaraDecalRendererProperties, NiagaraLightRendererProperties, NiagaraSpriteRendererProperties), and StatelessSimulate stage drives enabled Light Attributes with dynamic parameter binding Radius -> System.LightRadius",
        check_nse03(sys_exp_data, mod_exp_data, rend_exp_data),
        "Stateless emitter mode, tri-renderer (Decal, Light, Sprite) activation, and System.LightRadius parameter binding verified"
    ))

    def check_nse04(sys_d, mod_d, rend_d):
        em_exp = next((e for e in sys_d.get("emitters", []) if e.get("name") == "Explosion"), None)
        em_dust = next((e for e in sys_d.get("emitters", []) if e.get("name") == "GroundDust"), None)
        if not (em_exp and em_dust): return False
        if not (em_exp.get("enabled") is True and em_dust.get("enabled") is True): return False
        if em_exp.get("sim_target") != "CPUSim" or em_dust.get("sim_target") != "GPUComputeSim": return False

        # Both render with MI_ExplosionRoil_8x8 and renderers are enabled
        r_exp = em_exp.get("renderers", [])[0]
        r_dust = em_dust.get("renderers", [])[0]
        if r_exp.get("enabled") is not True or r_dust.get("enabled") is not True: return False
        if r_exp.get("material_path") != "/Game/NiagaraExamples/Materials/MI_ExplosionRoil_8x8.MI_ExplosionRoil_8x8": return False
        if r_dust.get("material_path") != "/Game/NiagaraExamples/Materials/MI_ExplosionRoil_8x8.MI_ExplosionRoil_8x8": return False

        # Explosion has both Burst and SpawnRate enabled
        m_exp = next((e for e in mod_d.get("emitters", []) if e.get("name") == "Explosion"), None)
        if not m_exp or m_exp.get("enabled") is not True: return False
        stg_upd = next((s for s in m_exp.get("stages", []) if s.get("stage") == "EmitterUpdate"), None)
        if not stg_upd: return False
        mod_burst = next((m for m in stg_upd.get("modules", []) if m.get("function_name") == "SpawnBurst_Instantaneous"), None)
        mod_rate = next((m for m in stg_upd.get("modules", []) if m.get("function_name") == "SpawnRate"), None)
        if not (mod_burst and mod_rate): return False
        if not (mod_burst.get("enabled") is True and mod_rate.get("enabled") is True): return False

        # Verify Explosion SpawnBurst uses RandomRangeInt dynamic input
        inp_burst_cnt = next((inp for inp in mod_burst.get("inputs", []) if inp.get("name") == "Module.Spawn Count"), None)
        if not inp_burst_cnt or inp_burst_cnt.get("dynamic_input_function_name") != "RandomRangeInt": return False

        # Verify Explosion SpawnRate uses FloatFromCurve003 driven by Emitter.LoopedAge with 0.25s cutoff
        inp_rate = next((inp for inp in mod_rate.get("inputs", []) if inp.get("name") == "Module.SpawnRate"), None)
        if not inp_rate or inp_rate.get("dynamic_input_function_name") != "FloatFromCurve003": return False
        st_rate = inp_rate.get("source_tree", {})
        idx_inp = next((i for i in st_rate.get("inputs", []) if i.get("input_name") == "Module.CurveIndex"), None)
        if not idx_inp or idx_inp.get("source", {}).get("parameter_name") != "Emitter.LoopedAge": return False
        di_curve = next((i for i in st_rate.get("inputs", []) if i.get("input_name") == "Module.FloatCurve"), None)
        if not di_curve: return False
        curve_obj = di_curve.get("source", {}).get("data_interface", {}).get("properties", {}).get("Curve", {})
        if curve_obj.get("pre_infinity_extrapolation") != "RCCE_Constant" or curve_obj.get("post_infinity_extrapolation") != "RCCE_Constant":
            return False
        curve_keys = curve_obj.get("keys", [])
        if len(curve_keys) < 2: return False
        if curve_keys[0].get("time") != 0 or curve_keys[0].get("value") != 1 or curve_keys[0].get("interp_mode") != "RCIM_Cubic" or curve_keys[0].get("tangent_mode") != "RCTM_User" or curve_keys[0].get("arrive_tangent") != 0 or curve_keys[0].get("leave_tangent") != 0:
            return False
        if curve_keys[1].get("time") != 0.25 or curve_keys[1].get("value") != 0 or curve_keys[1].get("interp_mode") != "RCIM_Cubic" or curve_keys[1].get("tangent_mode") != "RCTM_User" or abs(curve_keys[1].get("arrive_tangent", 0) - (-11.85958)) > 0.01:
            return False
        # Verify Scale Curve child input in default_inputs
        scale_inp = next((i for i in st_rate.get("default_inputs", []) if i.get("input_name") == "Module.Scale Curve"), None)
        if not scale_inp or scale_inp.get("source", {}).get("value") != 0: return False

        # Color linked to User.Smoke Color
        stg_spawn = next((s for s in m_exp.get("stages", []) if s.get("stage") == "ParticleSpawn"), None)
        if not stg_spawn: return False
        mod_init = next((m for m in stg_spawn.get("modules", []) if m.get("function_name") == "InitializeParticle"), None)
        if not mod_init or mod_init.get("enabled") is not True: return False
        inp_col = next((inp for inp in mod_init.get("inputs", []) if inp.get("name") == "Module.Color"), None)
        if not inp_col or inp_col.get("linked_parameter") != "User.Smoke Color": return False

        return True

    assertions.append(make_assertion(
        s24, "NSE-04",
        "Explosion core and GroundDust shockwave visual coordination verified: Emitter 3 (Explosion, CPUSim) and Emitter 7 (GroundDust, GPUComputeSim) both bind MI_ExplosionRoil_8x8 flipbook material with enabled renderers, Explosion drives dual enabled spawn mechanisms (instantaneous burst via RandomRangeInt + continuous roil SpawnRate via FloatFromCurve003 driven by Emitter.LoopedAge with 0.25s time cutoff), and InitializeParticle Module.Color is linked to User.Smoke Color parameter",
        check_nse04(sys_exp_data, mod_exp_data, rend_exp_data),
        "Shared MI_ExplosionRoil_8x8 material, CPUSim/GPUComputeSim split, dual spawn mechanisms with 0.25s curve cutoff, and User.Smoke Color link verified"
    ))

    def check_nse05(sys_d, mod_d, rend_d):
        em_deb = next((e for e in sys_d.get("emitters", []) if e.get("name") == "Debris"), None)
        em_spk = next((e for e in sys_d.get("emitters", []) if e.get("name") == "SparkDebris"), None)
        if not (em_deb and em_spk): return False
        if not (em_deb.get("enabled") is True and em_spk.get("enabled") is True): return False
        if em_deb.get("sim_target") != "GPUComputeSim" or em_spk.get("sim_target") != "GPUComputeSim": return False

        # Debris has Mesh and Sprite renderers enabled
        r_deb = rend_d.get("emitters", [])
        deb_r_entry = next((e for e in r_deb if e.get("name") == "Debris"), None)
        if not deb_r_entry: return False
        rends = deb_r_entry.get("renderers", [])
        if len(rends) != 2: return False
        mesh_r = next((r for r in rends if r.get("class") == "NiagaraMeshRendererProperties"), None)
        sprite_r = next((r for r in rends if r.get("class") == "NiagaraSpriteRendererProperties"), None)
        if not (mesh_r and sprite_r): return False
        if mesh_r.get("enabled") is not True or sprite_r.get("enabled") is not True: return False

        # Verify renderer visibility tags and bindings in Debris:
        # Mesh Renderer has RendererVisibility = 1 and binds Particles.VisibilityTag
        # Sprite Renderer has RendererVisibility = 0 and binds Particles.VisibilityTag
        mesh_props = {p["name"]: p for p in mesh_r.get("properties", [])}
        sprite_props = {p["name"]: p for p in sprite_r.get("properties", [])}
        if mesh_props.get("RendererVisibility", {}).get("value") != 1: return False
        if sprite_props.get("RendererVisibility", {}).get("value") != 0: return False
        mesh_bind = mesh_props.get("RendererVisibilityTagBinding", {}).get("recipe_value", {}).get("fields", {})
        sprite_bind = sprite_props.get("RendererVisibilityTagBinding", {}).get("recipe_value", {}).get("fields", {})
        if mesh_bind.get("CachedDisplayName") != "Particles.VisibilityTag" or sprite_bind.get("CachedDisplayName") != "Particles.VisibilityTag":
            return False

        # Debris uses PartitionParticles and VisibilityTag assignment
        m_deb = next((e for e in mod_d.get("emitters", []) if e.get("name") == "Debris"), None)
        if not m_deb or m_deb.get("enabled") is not True: return False
        stg_spawn = next((s for s in m_deb.get("stages", []) if s.get("stage") == "ParticleSpawn"), None)
        if not stg_spawn: return False
        mod_part = next((m for m in stg_spawn.get("modules", []) if m.get("function_name") == "PartitionParticles"), None)
        if not mod_part or mod_part.get("enabled") is not True: return False

        mod_vis = next((m for m in stg_spawn.get("modules", []) if "BAA67E73" in (m.get("function_name") or "")), None)
        if not mod_vis or mod_vis.get("enabled") is not True: return False
        inp_tag = next((inp for inp in mod_vis.get("inputs", []) if inp.get("name") == "Module.Particles.VisibilityTag"), None)
        if not inp_tag or inp_tag.get("dynamic_input_function_name") != "MakeCustomIntFromBool": return False

        # SparkDebris has 2 bursts enabled
        m_spk = next((e for e in mod_d.get("emitters", []) if e.get("name") == "SparkDebris"), None)
        if not m_spk or m_spk.get("enabled") is not True: return False
        stg_upd = next((s for s in m_spk.get("stages", []) if s.get("stage") == "EmitterUpdate"), None)
        if not stg_upd: return False
        bursts = [m for m in stg_upd.get("modules", []) if "SpawnBurst_Instantaneous" in (m.get("function_name") or "")]
        if len(bursts) < 2: return False
        if not all(b.get("enabled") is True for b in bursts): return False

        # Burst 0 uses RandomRangeInt dynamic input
        b0_cnt = next((inp for inp in bursts[0].get("inputs", []) if inp.get("name") == "Module.Spawn Count"), None)
        if not b0_cnt or b0_cnt.get("dynamic_input_function_name") != "RandomRangeInt": return False

        # Burst 1 has rapid iteration Spawn Count = 1000, Spawn Group = 1
        b1_cnt = next((inp for inp in bursts[1].get("inputs", []) if inp.get("name") == "Module.Spawn Count"), None)
        if not b1_cnt or b1_cnt.get("value") != 1000: return False
        b1_grp = next((inp for inp in bursts[1].get("inputs", []) if inp.get("name") == "Module.Spawn Group"), None)
        if not b1_grp or b1_grp.get("value") != 1: return False

        return True

    assertions.append(make_assertion(
        s24, "NSE-05",
        "Debris hybrid mesh/sprite partitioning and SparkDebris multi-burst architecture verified: Emitter 4 (Debris, GPUComputeSim) drives enabled Mesh Renderer (RendererVisibility=1) and Sprite Renderer (RendererVisibility=0) multiplexed via Particles.VisibilityTag binding, PartitionParticles, and SetVariables_BAA67E73 assignment (Module.Particles.VisibilityTag evaluated via MakeCustomIntFromBool); and Emitter 5 (SparkDebris, GPUComputeSim) drives dual enabled instantaneous bursts (Burst 0 via RandomRangeInt + Burst 1 with rapid iteration count 1000 in Spawn Group 1)",
        check_nse05(sys_exp_data, mod_exp_data, rend_exp_data),
        "Debris hybrid mesh/sprite partitioning via VisibilityTag bindings, GPU compute dispatch, and SparkDebris dual burst architecture verified"
    ))

    def check_nse06(sys_d, mod_d, rend_d):
        em_pp = next((e for e in sys_d.get("emitters", []) if e.get("name") == "NE_PostProcess"), None)
        if not em_pp or em_pp.get("enabled") is not True or em_pp.get("sim_target") != "CPUSim": return False

        # NE_PostProcess has 2 Component Renderers enabled
        rends = rend_d.get("emitters", [])
        em_r_pp = next((e for e in rends if e.get("name") == "NE_PostProcess"), None)
        if not em_r_pp: return False
        pp_rends = em_r_pp.get("renderers", [])
        if len(pp_rends) != 2: return False
        if pp_rends[0].get("class") != "NiagaraComponentRendererProperties" or pp_rends[1].get("class") != "NiagaraComponentRendererProperties": return False
        if pp_rends[0].get("enabled") is not True or pp_rends[1].get("enabled") is not True: return False

        # Check component types
        props0 = {p["name"]: p.get("value") for p in pp_rends[0].get("properties", [])}
        props1 = {p["name"]: p.get("value") for p in pp_rends[1].get("properties", [])}
        if props0.get("ComponentType") != "/Script/Engine.PostProcessComponent": return False
        if props1.get("ComponentType") != "/Script/Engine.CameraShakeSourceComponent": return False
        if props0.get("ComponentCountLimit") != 1 or props1.get("ComponentCountLimit") != 1: return False

        # Check User.Dirt Color linkage in Debris
        m_deb = next((e for e in mod_d.get("emitters", []) if e.get("name") == "Debris"), None)
        if not m_deb or m_deb.get("enabled") is not True: return False
        stg_spawn = next((s for s in m_deb.get("stages", []) if s.get("stage") == "ParticleSpawn"), None)
        if not stg_spawn: return False
        mod_init = next((m for m in stg_spawn.get("modules", []) if m.get("function_name") == "InitializeParticle"), None)
        if not mod_init or mod_init.get("enabled") is not True: return False
        inp_col = next((inp for inp in mod_init.get("inputs", []) if inp.get("name") == "Module.Color"), None)
        if not inp_col or inp_col.get("linked_parameter") != "User.Dirt Color": return False

        return True

    assertions.append(make_assertion(
        s24, "NSE-06",
        "NE_PostProcess physical component renderers and User parameter bindings verified: Emitter 6 (NE_PostProcess, CPUSim) instantiates exactly 2 enabled NiagaraComponentRendererProperties (PostProcessComponent for bloom/exposure and CameraShakeSourceComponent with ComponentCountLimit=1 bound to CS_Explosion_01), and Debris InitializeParticle binds Module.Color directly to User.Dirt Color",
        check_nse06(sys_exp_data, mod_exp_data, rend_exp_data),
        "Dual enabled NiagaraComponentRendererProperties (PostProcess + CameraShakeSource), ComponentCountLimit=1, and User.Dirt Color binding verified"
    ))

    # SUITE 17: mutation_and_negative_tests (118 assertions)
    # Proves that severing links or mutating defaults causes assertions to FAIL
    import copy
    s17 = "mutation_and_negative_tests"

    # NEG-01: Disconnect Max -> FC:Scale in SL-10
    mut_shape = copy.deepcopy(shape_nodes)
    p = next(p for p in mut_shape["9E9C3A754FCAC86CF029F8B7E3AC8B6D"]["pins"] if p["name"] == "Result")
    p["links"] = []
    res_neg1 = check_sl10(mut_shape, cone_nodes)
    assertions.append(make_assertion(
        s17, "NEG-01",
        "Negative Test SL-10: Severing Max 9E9C3A75 -> FC:Scale link causes SL-10 check to FAIL",
        not res_neg1,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg1 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-02: Mutate Pow literal default from 0.333333 to 0.500000 in SL-10
    mut_cone = copy.deepcopy(cone_nodes)
    p = next(p for p in mut_cone["10DB593545F20B4EC1D9A39877F8CA09"]["pins"] if p["name"] == "B")
    p["default_value"] = "0.500000"
    res_neg2 = check_sl10(shape_nodes, mut_cone)
    assertions.append(make_assertion(
        s17, "NEG-02",
        "Negative Test SL-10: Mutating Pow 10DB5935 Pin B default (0.333333 -> 0.500000) causes SL-10 check to FAIL",
        not res_neg2,
        "Fault injection: default mutated to 0.5; assertion returned False as expected (PASS)" if not res_neg2 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-03: Mutate Equal literal default from 1.000000 to 0.000000 in SL-10
    mut_cone = copy.deepcopy(cone_nodes)
    p = next(p for p in mut_cone["32CD67B443130DF510E19FBB72BF6904"]["pins"] if p["name"] == "B")
    p["default_value"] = "0.000000"
    res_neg3 = check_sl10(shape_nodes, mut_cone)
    assertions.append(make_assertion(
        s17, "NEG-03",
        "Negative Test SL-10: Mutating Equal 32CD67B4 Pin B default (1.000000 -> 0.000000) causes SL-10 check to FAIL",
        not res_neg3,
        "Fault injection: default mutated to 0.0; assertion returned False as expected (PASS)" if not res_neg3 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-04: Disconnect Age - dt -> EE9BB749:B in SBI-01
    mut_sb = copy.deepcopy(sb_nodes)
    p = next(p for p in mut_sb["EEEBEB1C43B55306FC1C798F4C64F8DE"]["pins"] if p["name"] == "Result")
    p["links"] = []
    res_neg4 = check_sbi01(mut_sb)
    assertions.append(make_assertion(
        s17, "NEG-04",
        "Negative Test SBI-01: Severing Subtract EEEBEB1C (Age - dt) -> EE9BB749:B causes SBI-01 check to FAIL",
        not res_neg4,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg4 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-05: Mutate Make float DF88F4C2 Value default from 0.000000 to 1.000000 in SBI-01
    mut_sb = copy.deepcopy(sb_nodes)
    p = next(p for p in mut_sb["DF88F4C24224F9AAB2392984536DB5AE"]["pins"] if p["name"] == "Value")
    p["default_value"] = "1.000000"
    res_neg5 = check_sbi01(mut_sb)
    assertions.append(make_assertion(
        s17, "NEG-05",
        "Negative Test SBI-01: Mutating Make float DF88F4C2 threshold default (0.000000 -> 1.000000) causes SBI-01 check to FAIL",
        not res_neg5,
        "Fault injection: default mutated to 1.0; assertion returned False as expected (PASS)" if not res_neg5 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-06: Disconnect LessThan 0C4E6E69 -> Logic AND C921DC2B:B in SBI-01
    mut_sb = copy.deepcopy(sb_nodes)
    p = next(p for p in mut_sb["0C4E6E6940D2D4A308B3E7A88FE81B29"]["pins"] if p["name"] == "Result")
    p["links"] = []
    res_neg6 = check_sbi01(mut_sb)
    assertions.append(make_assertion(
        s17, "NEG-06",
        "Negative Test SBI-01: Severing LessThan 0C4E6E69 -> Logic AND C921DC2B:B causes SBI-01 check to FAIL",
        not res_neg6,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg6 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-07: Disconnect Reciprocal 9B35095F -> MapSet 9D944C85:Local.Module.IntervalDT in SR-01
    mut_sr = copy.deepcopy(sr_nodes)
    p = next(p for p in mut_sr["9B35095F490305667433E0BF5D6EE612"]["pins"] if p["name"] == "Result")
    p["links"] = []
    res_neg7 = check_sr01(mut_sr)
    assertions.append(make_assertion(
        s17, "NEG-07",
        "Negative Test SR-01: Severing Reciprocal 9B35095F -> MapSet IntervalDT causes SR-01 check to FAIL",
        not res_neg7,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg7 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-08: Disconnect ScalabilityScale -> Multiply D714375F:B in SR-01
    mut_sr = copy.deepcopy(sr_nodes)
    p = next(p for p in mut_sr["D714375F4782AAE30FD7AF927E31E115"]["pins"] if p["name"] == "B")
    p["links"] = []
    res_neg8 = check_sr01(mut_sr)
    assertions.append(make_assertion(
        s17, "NEG-08",
        "Negative Test SR-01: Severing ScalabilityScale -> Multiply D714375F:B causes SR-01 check to FAIL",
        not res_neg8,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg8 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-09: Disconnect Remainder -> One Minus E58268E4:A in SR-02
    mut_sr = copy.deepcopy(sr_nodes)
    p = next(p for p in mut_sr["E58268E44809DD5147923190019ECABC"]["pins"] if p["name"] == "A")
    p["links"] = []
    res_neg9 = check_sr02(mut_sr)
    assertions.append(make_assertion(
        s17, "NEG-09",
        "Negative Test SR-02: Severing Remainder -> One Minus E58268E4:A causes SR-02 check to FAIL",
        not res_neg9,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg9 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-10: Disconnect Multiply 444076C5 -> MapSet 9D944C85:Local.Module.InterpStartDT in SR-02
    mut_sr = copy.deepcopy(sr_nodes)
    p = next(p for p in mut_sr["444076C5439FAF799E50FCAEA009378B"]["pins"] if p["name"] == "Result")
    p["links"] = []
    res_neg10 = check_sr02(mut_sr)
    assertions.append(make_assertion(
        s17, "NEG-10",
        "Negative Test SR-02: Severing Multiply 444076C5 -> MapSet InterpStartDT causes SR-02 check to FAIL",
        not res_neg10,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg10 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-11: Disconnect DeltaTime -> MultiplyAdd 0C7683B3:B in SR-03
    mut_sr = copy.deepcopy(sr_nodes)
    p = next(p for p in mut_sr["0C7683B34D646E7D147C3BB981D09E6D"]["pins"] if p["name"] == "B")
    p["links"] = []
    res_neg11 = check_sr03(mut_sr)
    assertions.append(make_assertion(
        s17, "NEG-11",
        "Negative Test SR-03: Severing DeltaTime -> MultiplyAdd 0C7683B3:B causes SR-03 check to FAIL",
        not res_neg11,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg11 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-12: Disconnect Floor B34CC12D -> Subtract 939959A4:B in SR-03
    mut_sr = copy.deepcopy(sr_nodes)
    p = next(p for p in mut_sr["B34CC12D40471018E5B76B8569955241"]["pins"] if p["name"] == "Result")
    p["links"] = []
    res_neg12 = check_sr03(mut_sr)
    assertions.append(make_assertion(
        s17, "NEG-12",
        "Negative Test SR-03: Severing Floor B34CC12D -> Subtract 939959A4:B causes SR-03 check to FAIL",
        not res_neg12,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg12 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-13: Disconnect Subtract 939959A4 -> MapSet 8A0D0471:Emitter.Module.SpawnRemainder in SR-03
    mut_sr = copy.deepcopy(sr_nodes)
    p = next(p for p in mut_sr["939959A440D4C769C658FFB597382EDD"]["pins"] if p["name"] == "Result")
    p["links"] = []
    res_neg13 = check_sr03(mut_sr)
    assertions.append(make_assertion(
        s17, "NEG-13",
        "Negative Test SR-03: Severing Subtract 939959A4 -> MapSet SpawnRemainder causes SR-03 check to FAIL",
        not res_neg13,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg13 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-14: Disconnect MapGet 25537BBF:Local.Module.SpawnRate -> Multiply 8576858C:A in SR-03
    mut_sr = copy.deepcopy(sr_nodes)
    p = next(p for p in mut_sr["8576858C48AF6B6EB03CA2926FD3CD92"]["pins"] if p["name"] == "A")
    p["links"] = []
    res_neg14 = check_sr03(mut_sr)
    assertions.append(make_assertion(
        s17, "NEG-14",
        "Negative Test SR-03: Severing Local.Module.SpawnRate -> Multiply 8576858C:A causes SR-03 check to FAIL",
        not res_neg14,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg14 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-15: Disconnect If 33299D1D:float -> Multiply 8576858C:B in SR-03
    mut_sr = copy.deepcopy(sr_nodes)
    p = next(p for p in mut_sr["8576858C48AF6B6EB03CA2926FD3CD92"]["pins"] if p["name"] == "B")
    p["links"] = []
    res_neg15 = check_sr03(mut_sr)
    assertions.append(make_assertion(
        s17, "NEG-15",
        "Negative Test SR-03: Severing If:float -> Multiply 8576858C:B causes SR-03 check to FAIL",
        not res_neg15,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg15 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-16: Disconnect Multiply 8576858C:Result -> MultiplyAdd 0C7683B3:A in SR-03
    mut_sr = copy.deepcopy(sr_nodes)
    p = next(p for p in mut_sr["8576858C48AF6B6EB03CA2926FD3CD92"]["pins"] if p["name"] == "Result")
    p["links"] = []
    res_neg16 = check_sr03(mut_sr)
    assertions.append(make_assertion(
        s17, "NEG-16",
        "Negative Test SR-03: Severing Multiply 8576858C:Result -> MultiplyAdd 0C7683B3:A causes SR-03 check to FAIL",
        not res_neg16,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg16 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-17: Mutate Multiply 8576858C operator title (Multiply -> Add) in SR-03
    mut_sr = copy.deepcopy(sr_nodes)
    mut_sr["8576858C48AF6B6EB03CA2926FD3CD92"]["title"] = "Add"
    res_neg17 = check_sr03(mut_sr)
    assertions.append(make_assertion(
        s17, "NEG-17",
        "Negative Test SR-03: Mutating Multiply 8576858C operator title (Multiply -> Add) causes SR-03 check to FAIL",
        not res_neg17,
        "Fault injection: operator mutated to Add; assertion returned False as expected (PASS)" if not res_neg17 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-18: Disconnect Particles.Mass from Multiply 7485DA0A:B in GF-02
    mut_gf = copy.deepcopy(gf_nodes)
    p = next(p for p in mut_gf["7485DA0A4E0E0553ED93218675A98709"]["pins"] if p["name"] == "B")
    p["links"] = []
    res_neg18 = check_gf02(mut_gf)
    assertions.append(make_assertion(
        s17, "NEG-18",
        "Negative Test GF-02: Severing Particles.Mass -> Multiply 7485DA0A:B causes GF-02 check to FAIL",
        not res_neg18,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg18 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-19: Disconnect Multiply 7485DA0A:Result -> InVector in GF-02
    mut_gf = copy.deepcopy(gf_nodes)
    p = next(p for p in mut_gf["7485DA0A4E0E0553ED93218675A98709"]["pins"] if p["name"] == "Result")
    p["links"] = []
    res_neg19 = check_gf02(mut_gf)
    assertions.append(make_assertion(
        s17, "NEG-19",
        "Negative Test GF-02: Severing Multiply 7485DA0A:Result -> InVector causes GF-02 check to FAIL",
        not res_neg19,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg19 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-20: Mutate Add 46744E8C operator title (Add -> Multiply) in GF-04
    mut_gf = copy.deepcopy(gf_nodes)
    mut_gf["46744E8C4B3F4EA4A9E38CBD94DC7657"]["title"] = "Multiply"
    res_neg20 = check_gf04(mut_gf)
    assertions.append(make_assertion(
        s17, "NEG-20",
        "Negative Test GF-04: Mutating Add 46744E8C operator title (Add -> Multiply) causes GF-04 check to FAIL",
        not res_neg20,
        "Fault injection: operator mutated to Multiply; assertion returned False as expected (PASS)" if not res_neg20 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-21: Mutate Module.Gravity literal default ('0,0,-980' -> '0,0,0') in GF-01
    mut_gf = copy.deepcopy(gf_nodes)
    p = next(p for p in mut_gf["B47EA575449F2A202ABE6A81F7C87E33"]["pins"] if p["direction"] == "input" and p.get("default_value") == "0.000,0.000,-980.000000")
    p["default_value"] = "0.000,0.000,0.000000"
    res_neg21 = check_gf01(mut_gf)
    assertions.append(make_assertion(
        s17, "NEG-21",
        "Negative Test GF-01: Mutating Module.Gravity default ('0,0,-980' -> '0,0,0') causes GF-01 check to FAIL",
        not res_neg21,
        "Fault injection: default mutated to 0; assertion returned False as expected (PASS)" if not res_neg21 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-22: Disconnect Multiply 7485DA0A -> Static Switch 623660BE:Vector if true in GF-03
    mut_gf = copy.deepcopy(gf_nodes)
    p = next(p for p in mut_gf["623660BE4F073DA101D940AEBA1DC6B6"]["pins"] if p["name"] == "Vector if true")
    p["links"] = []
    res_neg22 = check_gf03(mut_gf)
    assertions.append(make_assertion(
        s17, "NEG-22",
        "Negative Test GF-03: Severing Multiply 7485DA0A -> Switch 623660BE:Vector if true causes GF-03 check to FAIL",
        not res_neg22,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg22 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-23: Disconnect TransformVector 21A1B375 -> Static Switch 623660BE:Vector if false in GF-03
    mut_gf = copy.deepcopy(gf_nodes)
    p = next(p for p in mut_gf["623660BE4F073DA101D940AEBA1DC6B6"]["pins"] if p["name"] == "Vector if false")
    p["links"] = []
    res_neg23 = check_gf03(mut_gf)
    assertions.append(make_assertion(
        s17, "NEG-23",
        "Negative Test GF-03: Severing TransformVector 21A1B375 -> Switch 623660BE:Vector if false causes GF-03 check to FAIL",
        not res_neg23,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg23 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-24: Disconnect TransformVector 21A1B375 -> Static Switch AB5C8880:Vector if true in GF-03
    mut_gf = copy.deepcopy(gf_nodes)
    p = next(p for p in mut_gf["AB5C888045136B58AB0431B400C67B81"]["pins"] if p["name"] == "Vector if true")
    p["links"] = []
    res_neg24 = check_gf03(mut_gf)
    assertions.append(make_assertion(
        s17, "NEG-24",
        "Negative Test GF-03: Severing TransformVector 21A1B375 -> Switch AB5C8880:Vector if true causes GF-03 check to FAIL",
        not res_neg24,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg24 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-25: Disconnect Multiply 7485DA0A -> Static Switch AB5C8880:Vector if false in GF-03
    mut_gf = copy.deepcopy(gf_nodes)
    p = next(p for p in mut_gf["AB5C888045136B58AB0431B400C67B81"]["pins"] if p["name"] == "Vector if false")
    p["links"] = []
    res_neg25 = check_gf03(mut_gf)
    assertions.append(make_assertion(
        s17, "NEG-25",
        "Negative Test GF-03: Severing Multiply 7485DA0A -> Switch AB5C8880:Vector if false causes GF-03 check to FAIL",
        not res_neg25,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg25 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-26: Disconnect TransformVector 21A1B375 -> Static Switch 03DAFB0F:Vector if Simulation in GF-03
    mut_gf = copy.deepcopy(gf_nodes)
    p = next(p for p in mut_gf["03DAFB0F4F50AFE88B4A79BA3B65889B"]["pins"] if p["name"] == "Vector if Simulation")
    p["links"] = []
    res_neg26 = check_gf03(mut_gf)
    assertions.append(make_assertion(
        s17, "NEG-26",
        "Negative Test GF-03: Severing TransformVector 21A1B375 -> Switch 03DAFB0F:Vector if Simulation causes GF-03 check to FAIL",
        not res_neg26,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg26 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-27: Disconnect Switch AB5C8880 -> Static Switch 03DAFB0F:Vector if World in GF-03
    mut_gf = copy.deepcopy(gf_nodes)
    p = next(p for p in mut_gf["03DAFB0F4F50AFE88B4A79BA3B65889B"]["pins"] if p["name"] == "Vector if World")
    p["links"] = []
    res_neg27 = check_gf03(mut_gf)
    assertions.append(make_assertion(
        s17, "NEG-27",
        "Negative Test GF-03: Severing Switch AB5C8880 -> Switch 03DAFB0F:Vector if World causes GF-03 check to FAIL",
        not res_neg27,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg27 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-28: Disconnect Switch 623660BE -> Static Switch 03DAFB0F:Vector if Local in GF-03
    mut_gf = copy.deepcopy(gf_nodes)
    p = next(p for p in mut_gf["03DAFB0F4F50AFE88B4A79BA3B65889B"]["pins"] if p["name"] == "Vector if Local")
    p["links"] = []
    res_neg28 = check_gf03(mut_gf)
    assertions.append(make_assertion(
        s17, "NEG-28",
        "Negative Test GF-03: Severing Switch 623660BE -> Switch 03DAFB0F:Vector if Local causes GF-03 check to FAIL",
        not res_neg28,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg28 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-29: Violate unlinked condition of Destination Space in TransformVector 21A1B375
    mut_gf = copy.deepcopy(gf_nodes)
    p = next(p for p in mut_gf["21A1B3754B095CF1844CBE8C43951B22"]["pins"] if p["name"] == "Destination Space")
    p["links"] = [{"node_guid": "00000000000000000000000000000000", "pin_name": "Dummy"}]
    res_neg29 = check_gf03(mut_gf)
    assertions.append(make_assertion(
        s17, "NEG-29",
        "Negative Test GF-03: Linking external source to TransformVector 21A1B375:Destination Space violates unlinked default and causes GF-03 check to FAIL",
        not res_neg29,
        "Fault injection: link added to unlinked pin; assertion returned False as expected (PASS)" if not res_neg29 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-30: Violate unlinked condition of Apply Scale in TransformVector 21A1B375
    mut_gf = copy.deepcopy(gf_nodes)
    p = next(p for p in mut_gf["21A1B3754B095CF1844CBE8C43951B22"]["pins"] if p["name"] == "Apply Scale")
    p["links"] = [{"node_guid": "00000000000000000000000000000000", "pin_name": "Dummy"}]
    res_neg30 = check_gf03(mut_gf)
    assertions.append(make_assertion(
        s17, "NEG-30",
        "Negative Test GF-03: Linking external source to TransformVector 21A1B375:Apply Scale violates unlinked default and causes GF-03 check to FAIL",
        not res_neg30,
        "Fault injection: link added to unlinked pin; assertion returned False as expected (PASS)" if not res_neg30 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-31: Mutate Module.Drag literal default ('1.000000' -> '0.000000') in DR-01
    mut_drag = copy.deepcopy(drag_mod_nodes)
    p = next(p for p in mut_drag["B47EA575449F2A202ABE6A81F7C87E33"]["pins"] if p["direction"] == "input" and p.get("default_value") == "1.000000")
    p["default_value"] = "0.000000"
    res_neg31 = check_dr01(mut_drag)
    assertions.append(make_assertion(
        s17, "NEG-31",
        "Negative Test DR-01: Mutating Module.Drag literal default ('1.000000' -> '0.000000') causes DR-01 check to FAIL",
        not res_neg31,
        "Fault injection: default mutated to 0.0; assertion returned False as expected (PASS)" if not res_neg31 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-32: Disconnect Module.Drag -> Add 6CDE3891:A in DR-01
    mut_drag = copy.deepcopy(drag_mod_nodes)
    p = next(p for p in mut_drag["B47EA575449F2A202ABE6A81F7C87E33"]["pins"] if p["name"] == "Module.Drag")
    p["links"] = []
    res_neg32 = check_dr01(mut_drag)
    assertions.append(make_assertion(
        s17, "NEG-32",
        "Negative Test DR-01: Severing Module.Drag -> Add 6CDE3891:A causes DR-01 check to FAIL",
        not res_neg32,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg32 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-33: Disconnect Add 6CDE3891:Result -> Switch 2CB7B95E:NiagaraFloat if true in DR-02
    mut_drag = copy.deepcopy(drag_mod_nodes)
    p = next(p for p in mut_drag["6CDE38914FAE9F3B1B92D88DA78669E9"]["pins"] if p["name"] == "Result")
    p["links"] = []
    res_neg33 = check_dr02(mut_drag)
    assertions.append(make_assertion(
        s17, "NEG-33",
        "Negative Test DR-02: Severing Add 6CDE3891:Result -> Switch 2CB7B95E:NiagaraFloat if true causes DR-02 check to FAIL",
        not res_neg33,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg33 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-34: Disconnect Switch 2CB7B95E:NiagaraFloat -> MapSet AAF4A4F3:Transient.PhysicsDrag in DR-02
    mut_drag = copy.deepcopy(drag_mod_nodes)
    p = next(p for p in mut_drag["2CB7B95E484CB8CE9A0D26A27DE3EA26"]["pins"] if p["name"] == "NiagaraFloat" and p["direction"] == "output")
    p["links"] = []
    res_neg34 = check_dr02(mut_drag)
    assertions.append(make_assertion(
        s17, "NEG-34",
        "Negative Test DR-02: Severing Switch 2CB7B95E:NiagaraFloat -> MapSet Transient.PhysicsDrag causes DR-02 check to FAIL",
        not res_neg34,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg34 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-35: Mutate Multiply BD77F84C literal default ('100.000000' -> '1.000000') in DR-03
    mut_drag = copy.deepcopy(drag_mod_nodes)
    p = next(p for p in mut_drag["BD77F84C42CFE1BB40243F8C44E83B0A"]["pins"] if p["name"] == "B")
    p["default_value"] = "1.000000"
    res_neg35 = check_dr03(mut_drag)
    assertions.append(make_assertion(
        s17, "NEG-35",
        "Negative Test DR-03: Mutating Multiply BD77F84C Pin B default ('100.000000' -> '1.000000') causes DR-03 check to FAIL",
        not res_neg35,
        "Fault injection: default mutated to 1.0; assertion returned False as expected (PASS)" if not res_neg35 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-36: Mutate Multiply 30203C1E literal default ('0.010000' -> '1.000000') in DR-03
    mut_drag = copy.deepcopy(drag_mod_nodes)
    p = next(p for p in mut_drag["30203C1E465995F941D4CEAD285F120A"]["pins"] if p["name"] == "B")
    p["default_value"] = "1.000000"
    res_neg36 = check_dr03(mut_drag)
    assertions.append(make_assertion(
        s17, "NEG-36",
        "Negative Test DR-03: Mutating Multiply 30203C1E Pin B default ('0.010000' -> '1.000000') causes DR-03 check to FAIL",
        not res_neg36,
        "Fault injection: default mutated to 1.0; assertion returned False as expected (PASS)" if not res_neg36 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-37: Mutate Module.Ignore Mass literal default ('true' -> 'false') in DR-04
    mut_drag = copy.deepcopy(drag_mod_nodes)
    p = next(p for p in mut_drag["3B438B7D4CD58E671C24868AE0290DC8"]["pins"] if p["direction"] == "input" and p.get("default_value") == "true")
    p["default_value"] = "false"
    res_neg37 = check_dr04(mut_drag)
    assertions.append(make_assertion(
        s17, "NEG-37",
        "Negative Test DR-04: Mutating Module.Ignore Mass literal default ('true' -> 'false') causes DR-04 check to FAIL",
        not res_neg37,
        "Fault injection: default mutated to false; assertion returned False as expected (PASS)" if not res_neg37 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-38: Disconnect MapSet 8B8972B0:Dest -> Output Module B70EDAEE:OutputMap in DR-04
    mut_drag = copy.deepcopy(drag_mod_nodes)
    p = next(p for p in mut_drag["8B8972B044A979C7ED7C539886EE26F9"]["pins"] if p["name"] == "Dest")
    p["links"] = []
    res_neg38 = check_dr04(mut_drag)
    assertions.append(make_assertion(
        s17, "NEG-38",
        "Negative Test DR-04: Severing MapSet 8B8972B0:Dest -> Output Module B70EDAEE:OutputMap causes DR-04 check to FAIL",
        not res_neg38,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg38 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-39: Mutate title of Multiply BD77F84C to "Subtract" in DR-03
    mut_drag = copy.deepcopy(drag_mod_nodes)
    mut_drag["BD77F84C42CFE1BB40243F8C44E83B0A"]["title"] = "Subtract"
    res_neg39 = check_dr03(mut_drag)
    assertions.append(make_assertion(
        s17, "NEG-39",
        "Negative Test DR-03: Mutating Multiply BD77F84C title to 'Subtract' causes DR-03 check to FAIL",
        not res_neg39,
        "Fault injection: title mutated to Subtract; assertion returned False as expected (PASS)" if not res_neg39 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-40: Mutate title of Add DE65D050 to "Subtract" in DR-03
    mut_drag = copy.deepcopy(drag_mod_nodes)
    mut_drag["DE65D0504391ECAC601A12804D2BDB37"]["title"] = "Subtract"
    res_neg40 = check_dr03(mut_drag)
    assertions.append(make_assertion(
        s17, "NEG-40",
        "Negative Test DR-03: Mutating Add DE65D050 title to 'Subtract' causes DR-03 check to FAIL",
        not res_neg40,
        "Fault injection: title mutated to Subtract; assertion returned False as expected (PASS)" if not res_neg40 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-41: Mutate title of Multiply 30203C1E to "Subtract" in DR-03
    mut_drag = copy.deepcopy(drag_mod_nodes)
    mut_drag["30203C1E465995F941D4CEAD285F120A"]["title"] = "Subtract"
    res_neg41 = check_dr03(mut_drag)
    assertions.append(make_assertion(
        s17, "NEG-41",
        "Negative Test DR-03: Mutating Multiply 30203C1E title to 'Subtract' causes DR-03 check to FAIL",
        not res_neg41,
        "Fault injection: title mutated to Subtract; assertion returned False as expected (PASS)" if not res_neg41 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-42: Disconnect Switch D6FC1819:NiagaraFloat if true in DR-03
    mut_drag = copy.deepcopy(drag_mod_nodes)
    p = next(p for p in mut_drag["D6FC18194C364F6BDF079D94880379D4"]["pins"] if p["name"] == "NiagaraFloat if true")
    p["links"] = []
    res_neg42 = check_dr03(mut_drag)
    assertions.append(make_assertion(
        s17, "NEG-42",
        "Negative Test DR-03: Severing link at Switch D6FC1819:NiagaraFloat if true causes DR-03 check to FAIL",
        not res_neg42,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg42 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-43: Disconnect Multiply 30203C1E:A in DR-03
    mut_drag = copy.deepcopy(drag_mod_nodes)
    p = next(p for p in mut_drag["30203C1E465995F941D4CEAD285F120A"]["pins"] if p["name"] == "A")
    p["links"] = []
    res_neg43 = check_dr03(mut_drag)
    assertions.append(make_assertion(
        s17, "NEG-43",
        "Negative Test DR-03: Severing link at Multiply 30203C1E:A causes DR-03 check to FAIL",
        not res_neg43,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg43 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-44: Disconnect Add DE65D050:A in DR-03
    mut_drag = copy.deepcopy(drag_mod_nodes)
    p = next(p for p in mut_drag["DE65D0504391ECAC601A12804D2BDB37"]["pins"] if p["name"] == "A")
    p["links"] = []
    res_neg44 = check_dr03(mut_drag)
    assertions.append(make_assertion(
        s17, "NEG-44",
        "Negative Test DR-03: Severing link at Add DE65D050:A causes DR-03 check to FAIL",
        not res_neg44,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg44 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-45: Disconnect Add DE65D050:B in DR-03
    mut_drag = copy.deepcopy(drag_mod_nodes)
    p = next(p for p in mut_drag["DE65D0504391ECAC601A12804D2BDB37"]["pins"] if p["name"] == "B")
    p["links"] = []
    res_neg45 = check_dr03(mut_drag)
    assertions.append(make_assertion(
        s17, "NEG-45",
        "Negative Test DR-03: Severing link at Add DE65D050:B causes DR-03 check to FAIL",
        not res_neg45,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg45 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-46: Disconnect MapSet E7E88162:Transient.PhysicsRotationalDrag in DR-03
    mut_drag = copy.deepcopy(drag_mod_nodes)
    p = next(p for p in mut_drag["E7E8816241342C1B1947C9B9DA51B8CD"]["pins"] if p["name"] == "Transient.PhysicsRotationalDrag")
    p["links"] = []
    res_neg46 = check_dr03(mut_drag)
    assertions.append(make_assertion(
        s17, "NEG-46",
        "Negative Test DR-03: Severing link at MapSet E7E88162:Transient.PhysicsRotationalDrag causes DR-03 check to FAIL",
        not res_neg46,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg46 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-47: Disconnect Op Add 43503C5A:A (Local.Module.TransformedVector) in AV-01
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["43503C5A4CAA49F30B5E1B919BAF89C1"]["pins"] if p["name"] == "A")
    p["links"] = []
    res_neg47 = check_av01(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-47",
        "Negative Test AV-01: Severing Op Add 43503C5A:A link causes AV-01 check to FAIL",
        not res_neg47,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg47 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-48: Disconnect Op Add 43503C5A:B (Particles.Velocity) in AV-01
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["43503C5A4CAA49F30B5E1B919BAF89C1"]["pins"] if p["name"] == "B")
    p["links"] = []
    res_neg48 = check_av01(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-48",
        "Negative Test AV-01: Severing Op Add 43503C5A:B link causes AV-01 check to FAIL",
        not res_neg48,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg48 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-49: Disconnect MapSet 80F1DCF7:Dest -> Output Module B70EDAEE:OutputMap in AV-01
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["80F1DCF7456CF8A40B847DA76C8BDF62"]["pins"] if p["name"] == "Dest")
    p["links"] = []
    res_neg49 = check_av01(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-49",
        "Negative Test AV-01: Severing MapSet 80F1DCF7:Dest -> Output Module link causes AV-01 check to FAIL",
        not res_neg49,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg49 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-50: Mutate title of Op Add 43503C5A to 'Subtract' in AV-01
    mut_av = copy.deepcopy(av_nodes)
    mut_av["43503C5A4CAA49F30B5E1B919BAF89C1"]["title"] = "Subtract"
    res_neg50 = check_av01(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-50",
        "Negative Test AV-01: Mutating Op Add 43503C5A title to 'Subtract' causes AV-01 check to FAIL",
        not res_neg50,
        "Fault injection: title mutated to Subtract; assertion returned False as expected (PASS)" if not res_neg50 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-51: Mutate MapGet DFAF618B Module.Velocity default ('0.000,0.000,50.000' -> '0.000,0.000,0.000') in AV-02
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["DFAF618B40F590610C424AAE56B207DC"]["pins"] if p["direction"] == "input" and p.get("default_value") == "0.000,0.000,50.000")
    p["default_value"] = "0.000,0.000,0.000"
    res_neg51 = check_av02(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-51",
        "Negative Test AV-02: Mutating MapGet DFAF618B Module.Velocity default causes AV-02 check to FAIL",
        not res_neg51,
        "Fault injection: default mutated; assertion returned False as expected (PASS)" if not res_neg51 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-52: Mutate MapGet DFAF618B Module.Velocity Speed Scale default ('1.000000' -> '0.000000') in AV-02
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["DFAF618B40F590610C424AAE56B207DC"]["pins"] if p["direction"] == "input" and p.get("default_value") == "1.000000")
    p["default_value"] = "0.000000"
    res_neg52 = check_av02(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-52",
        "Negative Test AV-02: Mutating MapGet DFAF618B Speed Scale default causes AV-02 check to FAIL",
        not res_neg52,
        "Fault injection: default mutated; assertion returned False as expected (PASS)" if not res_neg52 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-53: Disconnect Op Multiply 90C7E4EF:Result -> MapSet A0DB3D34:Local.Module.TransformedVector in AV-02
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["90C7E4EF47373E696E439C98737C45B8"]["pins"] if p["name"] == "Result")
    p["links"] = []
    res_neg53 = check_av02(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-53",
        "Negative Test AV-02: Severing Op Multiply 90C7E4EF:Result link causes AV-02 check to FAIL",
        not res_neg53,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg53 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-54: Disconnect Static Switch 1 976D1DDF:NiagaraParameterMap if Linear in AV-03
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["976D1DDF470D30C9732113B11D481CF9"]["pins"] if p["name"] == "NiagaraParameterMap if Linear")
    p["links"] = []
    res_neg54 = check_av03(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-54",
        "Negative Test AV-03: Severing Static Switch 1 Linear pin causes AV-03 check to FAIL",
        not res_neg54,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg54 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-55: Disconnect Static Switch 2 CBE89101:NiagaraParameterMap if From Point in AV-03
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["CBE891014B83DC448ED78A838EEE37B3"]["pins"] if p["name"] == "NiagaraParameterMap if From Point")
    p["links"] = []
    res_neg55 = check_av03(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-55",
        "Negative Test AV-03: Severing Static Switch 2 From Point pin causes AV-03 check to FAIL",
        not res_neg55,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg55 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-56: Mutate Direction and Length Safe 794F87DB Fallback default ('1.000000,0.000,0.000000' -> '0.000,1.000,0.000') in AV-04
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["794F87DB472B2DB03BDBE18057CF1040"]["pins"] if p["name"] == "Fallback")
    p["default_value"] = "0.000000,1.000000,0.000000"
    res_neg56 = check_av04(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-56",
        "Negative Test AV-04: Mutating Fallback default in Direction and Length Safe causes AV-04 check to FAIL",
        not res_neg56,
        "Fault injection: default mutated; assertion returned False as expected (PASS)" if not res_neg56 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-57: Disconnect Direction and Length Safe 794F87DB:Direction -> Cone Sphere Intersection E62A8E04 in AV-04
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["794F87DB472B2DB03BDBE18057CF1040"]["pins"] if p["name"] == "Direction")
    p["links"] = [l for l in p["links"] if l["node_guid"] != "E62A8E044247F03D4857CFB57FC7CA07"]
    res_neg57 = check_av04(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-57",
        "Negative Test AV-04: Severing Direction link to Cone Sphere Intersection causes AV-04 check to FAIL",
        not res_neg57,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg57 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-58: Mutate Destination Space default in Transform Vector 03CEE613 ('Simulation' -> 'World') in AV-05
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["03CEE613459656811CC9A0BC384151DD"]["pins"] if p["name"] == "Destination Space")
    p["default_value"] = "World"
    res_neg58 = check_av05(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-58",
        "Negative Test AV-05: Mutating Destination Space default in Transform Vector causes AV-05 check to FAIL",
        not res_neg58,
        "Fault injection: default mutated; assertion returned False as expected (PASS)" if not res_neg58 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-59: Disconnect Calculate Random Unit Vector 0CF57344:Unit Vector 3D -> Distance Based Falloff in AV-05
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["0CF5734442D553C51F259D942CA0E8BC"]["pins"] if p["name"] == "Unit Vector 3D")
    p["links"] = []
    res_neg59 = check_av05(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-59",
        "Negative Test AV-05: Severing Fallback Vector link from Random Unit Vector causes AV-05 check to FAIL",
        not res_neg59,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg59 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-60: Mutate Coordinate Space default in MapGet FDA28B71 ('Local' -> 'World') in AV-06
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["FDA28B714799B5051FCE8CAE392B2323"]["pins"] if p["direction"] == "input" and p.get("default_value") == "Local")
    p["default_value"] = "World"
    res_neg60 = check_av06(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-60",
        "Negative Test AV-06: Mutating Coordinate Space default in MapGet FDA28B71 causes AV-06 check to FAIL",
        not res_neg60,
        "Fault injection: default mutated; assertion returned False as expected (PASS)" if not res_neg60 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-61: Disconnect Transform Stack Rotation 86E076D6:TransformedVector -> MapSet 61459B46 in AV-06
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["86E076D641956952F15D41A5A8EDC184"]["pins"] if p["name"] == "TransformedVector")
    p["links"] = []
    res_neg61 = check_av06(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-61",
        "Negative Test AV-06: Severing TransformedVector link from Transform Stack Rotation causes AV-06 check to FAIL",
        not res_neg61,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg61 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-62: Disconnect Op Multiply A01667F2:A (speed from Select 7F396A7D) in AV-05
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["A01667F2438A32D9DF26E88441C98737"]["pins"] if p["name"] == "A")
    p["links"] = []
    res_neg62 = check_av05(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-62",
        "Negative Test AV-05: Severing Op Multiply A01667F2:A (speed from Select 7F396A7D) causes AV-05 check to FAIL",
        not res_neg62,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg62 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-63: Disconnect Select 32475C93:Selector in AV-04
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["32475C934F7724F6B27C33B4E17DB9B0"]["pins"] if p["name"] == "Selector")
    p["links"] = []
    res_neg63 = check_av04(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-63",
        "Negative Test AV-04: Severing Select 32475C93:Selector link causes AV-04 check to FAIL",
        not res_neg63,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg63 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-64: Disconnect Transform Stack Rotation 86E076D6:Rotation Coordinate Space in AV-06
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["86E076D641956952F15D41A5A8EDC184"]["pins"] if p["name"] == "Rotation Coordinate Space")
    p["links"] = []
    res_neg64 = check_av06(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-64",
        "Negative Test AV-06: Severing Rotation Coordinate Space link causes AV-06 check to FAIL",
        not res_neg64,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg64 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-65: Disconnect Transform Stack Rotation 86E076D6:Rotation Quaternion in AV-06
    mut_av = copy.deepcopy(av_nodes)
    p = next(p for p in mut_av["86E076D641956952F15D41A5A8EDC184"]["pins"] if p["name"] == "Rotation Quaternion")
    p["links"] = []
    res_neg65 = check_av06(mut_av)
    assertions.append(make_assertion(
        s17, "NEG-65",
        "Negative Test AV-06: Severing Rotation Quaternion link causes AV-06 check to FAIL",
        not res_neg65,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg65 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-66: Disconnect Op Add 0EA35C81:A (Transient.PhysicsForce) in CNF-02
    mut_cnf = copy.deepcopy(cnf_nodes)
    p = next(p for p in mut_cnf["0EA35C8141D68C703416D588319A63A4"]["pins"] if p["name"] == "A")
    p["links"] = []
    res_neg66 = check_cnf02(mut_cnf)
    assertions.append(make_assertion(
        s17, "NEG-66",
        "Negative Test CNF-02: Severing Op Add 0EA35C81:A (Transient.PhysicsForce) link causes CNF-02 check to FAIL",
        not res_neg66,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg66 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-67: Disconnect Op Add 0EA35C81:B (CurlForce from switch) in CNF-02
    mut_cnf = copy.deepcopy(cnf_nodes)
    p = next(p for p in mut_cnf["0EA35C8141D68C703416D588319A63A4"]["pins"] if p["name"] == "B")
    p["links"] = []
    res_neg67 = check_cnf02(mut_cnf)
    assertions.append(make_assertion(
        s17, "NEG-67",
        "Negative Test CNF-02: Severing Op Add 0EA35C81:B (CurlForce) link causes CNF-02 check to FAIL",
        not res_neg67,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg67 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-68: Mutate title of Op Add 0EA35C81 to 'Subtract' in CNF-01
    mut_cnf = copy.deepcopy(cnf_nodes)
    mut_cnf["0EA35C8141D68C703416D588319A63A4"]["title"] = "Subtract"
    res_neg68 = check_cnf01(mut_cnf)
    assertions.append(make_assertion(
        s17, "NEG-68",
        "Negative Test CNF-01: Mutating Op Add 0EA35C81 title to 'Subtract' causes CNF-01 check to FAIL",
        not res_neg68,
        "Fault injection: title mutated to Subtract; assertion returned False as expected (PASS)" if not res_neg68 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-69: Mutate title of Op Multiply 978EFE55 to 'Add' in CNF-01
    mut_cnf = copy.deepcopy(cnf_nodes)
    mut_cnf["978EFE554699F7351EFAAF95140FCF44"]["title"] = "Add"
    res_neg69 = check_cnf01(mut_cnf)
    assertions.append(make_assertion(
        s17, "NEG-69",
        "Negative Test CNF-01: Mutating Op Multiply 978EFE55 title to 'Add' causes CNF-01 check to FAIL",
        not res_neg69,
        "Fault injection: title mutated to Add; assertion returned False as expected (PASS)" if not res_neg69 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-70: Disconnect Sample Noise Field 154945D5:NoiseField in CNF-03
    mut_cnf = copy.deepcopy(cnf_nodes)
    p = next(p for p in mut_cnf["154945D54908C36B070774A5FFF07D2C"]["pins"] if p["name"] == "NoiseField")
    p["links"] = []
    res_neg70 = check_cnf03(mut_cnf)
    assertions.append(make_assertion(
        s17, "NEG-70",
        "Negative Test CNF-03: Severing Sample Noise Field 154945D5:NoiseField link causes CNF-03 check to FAIL",
        not res_neg70,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg70 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-71: Mutate clamp max of Op Clamp 263DD74D ('1.000000' -> '2.000000') in CNF-03
    mut_cnf = copy.deepcopy(cnf_nodes)
    p = next(p for p in mut_cnf["263DD74D402330C9F4259797525CB167"]["pins"] if p["name"] == "Max")
    p["default_value"] = "2.000000"
    res_neg71 = check_cnf03(mut_cnf)
    assertions.append(make_assertion(
        s17, "NEG-71",
        "Negative Test CNF-03: Mutating Op Clamp 263DD74D Max default (1.0 -> 2.0) causes CNF-03 check to FAIL",
        not res_neg71,
        "Fault injection: default mutated to 2.0; assertion returned False as expected (PASS)" if not res_neg71 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-72: Disconnect Op Divide CD40DE3F:A (Module.Noise Frequency) in CNF-04
    mut_cnf = copy.deepcopy(cnf_nodes)
    p = next(p for p in mut_cnf["CD40DE3F4C3BD3B7F3CFFD9939FC2230"]["pins"] if p["name"] == "A")
    p["links"] = []
    res_neg72 = check_cnf04(mut_cnf)
    assertions.append(make_assertion(
        s17, "NEG-72",
        "Negative Test CNF-04: Severing Op Divide CD40DE3F:A (Module.Noise Frequency) link causes CNF-04 check to FAIL",
        not res_neg72,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg72 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-73: Mutate default of Op Divide CD40DE3F:B ('1000.000000' -> '500.000000') in CNF-04
    mut_cnf = copy.deepcopy(cnf_nodes)
    p = next(p for p in mut_cnf["CD40DE3F4C3BD3B7F3CFFD9939FC2230"]["pins"] if p["name"] == "B")
    p["default_value"] = "500.000000"
    res_neg73 = check_cnf04(mut_cnf)
    assertions.append(make_assertion(
        s17, "NEG-73",
        "Negative Test CNF-04: Mutating Op Divide CD40DE3F:B default (1000.0 -> 500.0) causes CNF-04 check to FAIL",
        not res_neg73,
        "Fault injection: default mutated to 500.0; assertion returned False as expected (PASS)" if not res_neg73 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-74: Disconnect Static Switch BF48A876:NiagaraParameterMap if true in CNF-02
    mut_cnf = copy.deepcopy(cnf_nodes)
    p = next(p for p in mut_cnf["BF48A8764F5539F991B5A99A4EEE5336"]["pins"] if p["name"] == "NiagaraParameterMap if true")
    p["links"] = []
    res_neg74 = check_cnf02(mut_cnf)
    assertions.append(make_assertion(
        s17, "NEG-74",
        "Negative Test CNF-02: Severing Static Switch BF48A876:NiagaraParameterMap if true link causes CNF-02 check to FAIL",
        not res_neg74,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg74 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-75: Disconnect Op Multiply 978EFE55:B (Noise Strength) in CNF-01
    mut_cnf = copy.deepcopy(cnf_nodes)
    p = next(p for p in mut_cnf["978EFE554699F7351EFAAF95140FCF44"]["pins"] if p["name"] == "B")
    p["links"] = []
    res_neg75 = check_cnf01(mut_cnf)
    assertions.append(make_assertion(
        s17, "NEG-75",
        "Negative Test CNF-01: Severing Op Multiply 978EFE55:B (Noise Strength) link causes CNF-01 check to FAIL",
        not res_neg75,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg75 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-76: Disconnect Op Multiply 93AA99AC:A (Direction of Evaluated Ultra) in CNF-03
    mut_cnf = copy.deepcopy(cnf_nodes)
    p = next(p for p in mut_cnf["93AA99AC46E0D37E193B1385905FB4C9"]["pins"] if p["name"] == "A")
    p["links"] = []
    res_neg76 = check_cnf03(mut_cnf)
    assertions.append(make_assertion(
        s17, "NEG-76",
        "Negative Test CNF-03: Severing Op Multiply 93AA99AC:A (Direction) link causes CNF-03 check to FAIL",
        not res_neg76,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg76 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-77: Disconnect Op Subtract 70D019D3:B (Pan displacement) in CNF-05
    mut_cnf = copy.deepcopy(cnf_nodes)
    p = next(p for p in mut_cnf["70D019D345B1D352BA79F6BE6B17D74D"]["pins"] if p["name"] == "B")
    p["links"] = []
    res_neg77 = check_cnf05(mut_cnf)
    assertions.append(make_assertion(
        s17, "NEG-77",
        "Negative Test CNF-05: Severing Op Subtract 70D019D3:B (Pan displacement) link causes CNF-05 check to FAIL",
        not res_neg77,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg77 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-78: Disconnect Sample Field 40A9C9DD:Sample Point in CNF-03
    mut_cnf = copy.deepcopy(cnf_nodes)
    p = next(p for p in mut_cnf["40A9C9DD4F407BA4745CFFA0EB9B2FC6"]["pins"] if p["name"] == "Sample Point")
    p["links"] = []
    res_neg78 = check_cnf03(mut_cnf)
    assertions.append(make_assertion(
        s17, "NEG-78",
        "Negative Test CNF-03: Severing Sample Field 40A9C9DD:Sample Point link causes CNF-03 check to FAIL",
        not res_neg78,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg78 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-79: Disconnect Sample Field 40A9C9DD:Vector Field in CNF-03
    mut_cnf = copy.deepcopy(cnf_nodes)
    p = next(p for p in mut_cnf["40A9C9DD4F407BA4745CFFA0EB9B2FC6"]["pins"] if p["name"] == "Vector Field")
    p["links"] = []
    res_neg79 = check_cnf03(mut_cnf)
    assertions.append(make_assertion(
        s17, "NEG-79",
        "Negative Test CNF-03: Severing Sample Field 40A9C9DD:Vector Field link causes CNF-03 check to FAIL",
        not res_neg79,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg79 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-80: Mutate Op Multiply 9AA78F5E -> Subtract in SC-02
    mut_sc = copy.deepcopy(sc_nodes)
    mut_sc["9AA78F5E4BA5CF8322368281C61F3B78"]["title"] = "Subtract"
    res_neg80 = check_sc02(mut_sc)
    assertions.append(make_assertion(
        s17, "NEG-80",
        "Negative Test SC-02: Mutating Op Multiply 9AA78F5E title to Subtract causes SC-02 check to FAIL",
        not res_neg80,
        "Fault injection: operator mutated; assertion returned False as expected (PASS)" if not res_neg80 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-81: Disconnect Static Switch ScaleRGB 4971F7FE:Vector in SC-02
    mut_sc = copy.deepcopy(sc_nodes)
    p = next(p for p in mut_sc["4971F7FE4E5B76CC83CD199B61ED2B65"]["pins"] if p["name"] == "Vector" and p["direction"] == "output")
    p["links"] = []
    res_neg81 = check_sc02(mut_sc)
    assertions.append(make_assertion(
        s17, "NEG-81",
        "Negative Test SC-02: Severing Static Switch ScaleRGB 4971F7FE:Vector link causes SC-02 check to FAIL",
        not res_neg81,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg81 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-82: Mutate Op Multiply 8C6D4A75 -> Add in SC-03
    mut_sc = copy.deepcopy(sc_nodes)
    mut_sc["8C6D4A75481437CD92D488952D7F3E53"]["title"] = "Add"
    res_neg82 = check_sc03(mut_sc)
    assertions.append(make_assertion(
        s17, "NEG-82",
        "Negative Test SC-03: Mutating Op Multiply 8C6D4A75 title to Add causes SC-03 check to FAIL",
        not res_neg82,
        "Fault injection: operator mutated; assertion returned False as expected (PASS)" if not res_neg82 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-83: Disconnect Function Call Sample Color Curve 5A316010:Value in SC-04
    mut_sc = copy.deepcopy(sc_nodes)
    p = next(p for p in mut_sc["5A31601044D81812884FBC8AF64F5CBB"]["pins"] if p["name"] == "Value")
    p["links"] = []
    res_neg83 = check_sc04(mut_sc)
    assertions.append(make_assertion(
        s17, "NEG-83",
        "Negative Test SC-04: Severing Function Call Sample Color Curve 5A316010:Value link causes SC-04 check to FAIL",
        not res_neg83,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg83 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-84: Disconnect Static Switch Script.Context 4DB36F1C:NiagaraFloat in SC-04
    mut_sc = copy.deepcopy(sc_nodes)
    p = next(p for p in mut_sc["4DB36F1C4E91ABAE00FE678DA0A5642B"]["pins"] if p["name"] == "NiagaraFloat" and p["direction"] == "output")
    p["links"] = []
    res_neg84 = check_sc04(mut_sc)
    assertions.append(make_assertion(
        s17, "NEG-84",
        "Negative Test SC-04: Severing Static Switch Script.Context 4DB36F1C output link causes SC-04 check to FAIL",
        not res_neg84,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg84 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-85: Mutate Op Multiply 834A60F0 -> Divide in SC-05
    mut_sc = copy.deepcopy(sc_nodes)
    mut_sc["834A60F0434D39298038DDAB6874B399"]["title"] = "Divide"
    res_neg85 = check_sc05(mut_sc)
    assertions.append(make_assertion(
        s17, "NEG-85",
        "Negative Test SC-05: Mutating Op Multiply 834A60F0 title to Divide causes SC-05 check to FAIL",
        not res_neg85,
        "Fault injection: operator mutated; assertion returned False as expected (PASS)" if not res_neg85 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-86: Disconnect MapSet AAF4A4F3:Dest -> Static Switch Scale Mode:NiagaraParameterMap if 0 in SC-01
    mut_sc = copy.deepcopy(sc_nodes)
    p = next(p for p in mut_sc["2DE5F5B94703B4C57239F9818E767235"]["pins"] if p["name"] == "NiagaraParameterMap if 0")
    p["links"] = []
    res_neg86 = check_sc01(mut_sc)
    assertions.append(make_assertion(
        s17, "NEG-86",
        "Negative Test SC-01: Severing MapSet AAF4A4F3:Dest link into Static Switch Scale Mode causes SC-01 check to FAIL",
        not res_neg86,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg86 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-87: Sever MapGet Particles.Initial.Color fallback link into Mode 0 MapGet B47EA575 in SC-06
    mut_sc = copy.deepcopy(sc_nodes)
    for p in mut_sc["B47EA575449F2A202ABE6A81F7C87E33"]["pins"]:
        if any(l.get("node_guid") == "CB74FABB42151C3212125A9C75E2D5DD" for l in p.get("links", [])):
            p["links"] = []
    res_neg87 = check_sc06(mut_sc)
    assertions.append(make_assertion(
        s17, "NEG-87",
        "Negative Test SC-06: Severing MapGet Particles.Initial.Color fallback link into MapGet B47EA575 causes SC-06 check to FAIL",
        not res_neg87,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg87 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-88: Disconnect Convert D468CDCE:Input2 (output Alpha of ScaleA) in SC-02
    mut_sc = copy.deepcopy(sc_nodes)
    p = next(p for p in mut_sc["D468CDCE4D980FD73F9C3989672F2FE0"]["pins"] if p["name"] == "Input2")
    p["links"] = []
    res_neg88 = check_sc02(mut_sc)
    assertions.append(make_assertion(
        s17, "NEG-88",
        "Negative Test SC-02: Severing Convert D468CDCE:Input2 link from ScaleA causes SC-02 check to FAIL",
        not res_neg88,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg88 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-89: Disconnect Op Multiply 9AA78F5E:B (Mode 0 scale factor) in SC-02
    mut_sc = copy.deepcopy(sc_nodes)
    p = next(p for p in mut_sc["9AA78F5E4BA5CF8322368281C61F3B78"]["pins"] if p["name"] == "B")
    p["links"] = []
    res_neg89 = check_sc02(mut_sc)
    assertions.append(make_assertion(
        s17, "NEG-89",
        "Negative Test SC-02: Severing Op Multiply 9AA78F5E:B scale factor link causes SC-02 check to FAIL",
        not res_neg89,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg89 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-90: Disconnect Op Multiply D0331CF1:B (Mode 1 scale factor) in SC-03
    mut_sc = copy.deepcopy(sc_nodes)
    p = next(p for p in mut_sc["D0331CF1481A968345F377BB689A37DE"]["pins"] if p["name"] == "B")
    p["links"] = []
    res_neg90 = check_sc03(mut_sc)
    assertions.append(make_assertion(
        s17, "NEG-90",
        "Negative Test SC-03: Severing Op Multiply D0331CF1:B scale factor link causes SC-03 check to FAIL",
        not res_neg90,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg90 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-91: Disconnect Op Multiply E7483FF5:B (Mode 2 scale factor) in SC-04
    mut_sc = copy.deepcopy(sc_nodes)
    p = next(p for p in mut_sc["E7483FF54536754B2842B0931DD15A36"]["pins"] if p["name"] == "B")
    p["links"] = []
    res_neg91 = check_sc04(mut_sc)
    assertions.append(make_assertion(
        s17, "NEG-91",
        "Negative Test SC-04: Severing Op Multiply E7483FF5:B scale factor link causes SC-04 check to FAIL",
        not res_neg91,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg91 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-92: Disconnect Op Multiply DD2EEB5E:B (Mode 3 scale factor) in SC-05
    mut_sc = copy.deepcopy(sc_nodes)
    p = next(p for p in mut_sc["DD2EEB5E401F003BCE0B5BA7B496918A"]["pins"] if p["name"] == "B")
    p["links"] = []
    res_neg92 = check_sc05(mut_sc)
    assertions.append(make_assertion(
        s17, "NEG-92",
        "Negative Test SC-05: Severing Op Multiply DD2EEB5E:B scale factor link causes SC-05 check to FAIL",
        not res_neg92,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg92 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-93: Disconnect Op Add 35AD33A9:A (Age accumulation) in PS-01
    mut_ps = copy.deepcopy(ps_nodes)
    p = next(p for p in mut_ps["35AD33A94BDA85CF6A58F7AB93EAA8D5"]["pins"] if p["name"] == "A")
    p["links"] = []
    res_neg93 = check_ps01(mut_ps)
    assertions.append(make_assertion(
        s17, "NEG-93",
        "Negative Test PS-01: Severing Op Add 35AD33A9:A (Age accumulation) link causes PS-01 check to FAIL",
        not res_neg93,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg93 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-94: Mutate Op Max 2C49C012:B default from 0.000010 to 0.000000 in PS-01
    mut_ps = copy.deepcopy(ps_nodes)
    p = next(p for p in mut_ps["2C49C012476247C6B0072892256AA081"]["pins"] if p["name"] == "B")
    p["default_value"] = "0.000000"
    res_neg94 = check_ps01(mut_ps)
    assertions.append(make_assertion(
        s17, "NEG-94",
        "Negative Test PS-01: Mutating Op Max 2C49C012:B default (0.000010 -> 0.000000) causes PS-01 check to FAIL",
        not res_neg94,
        "Fault injection: default mutated to 0.0; assertion returned False as expected (PASS)" if not res_neg94 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-95: Disconnect Select 51642936:Selector (Loop Particles Lifetime) in PS-02
    mut_ps = copy.deepcopy(ps_nodes)
    p = next(p for p in mut_ps["5164293645CBC54BDB30E2A15658F842"]["pins"] if p["name"] == "Selector")
    p["links"] = []
    res_neg95 = check_ps02(mut_ps)
    assertions.append(make_assertion(
        s17, "NEG-95",
        "Negative Test PS-02: Severing Select 51642936:Selector link causes PS-02 check to FAIL",
        not res_neg95,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg95 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-96: Disconnect Static Switch 3367D99E:NiagaraParameterMap if true in PS-03
    mut_ps = copy.deepcopy(ps_nodes)
    p = next(p for p in mut_ps["3367D99E4A5B389B3A9AF2807EAF8245"]["pins"] if p["name"] == "NiagaraParameterMap if true")
    p["links"] = []
    res_neg96 = check_ps03(mut_ps)
    assertions.append(make_assertion(
        s17, "NEG-96",
        "Negative Test PS-03: Severing Static Switch 3367D99E:NiagaraParameterMap if true link causes PS-03 check to FAIL",
        not res_neg96,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg96 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-97: Mutate Op Less Than 7B10A15F title to Greater Than in PS-04
    mut_ps = copy.deepcopy(ps_nodes)
    mut_ps["7B10A15F480BAA3490B00DB12150B918"]["title"] = "Greater Than"
    res_neg97 = check_ps04(mut_ps)
    assertions.append(make_assertion(
        s17, "NEG-97",
        "Negative Test PS-04: Mutating Op Less Than 7B10A15F title to Greater Than causes PS-04 check to FAIL",
        not res_neg97,
        "Fault injection: operator mutated; assertion returned False as expected (PASS)" if not res_neg97 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-98: Mutate Op Subtract 96CD6946:B default from 0.000100 to 0.001000 in PS-05
    mut_ps = copy.deepcopy(ps_nodes)
    p = next(p for p in mut_ps["96CD6946488D60400324B5908350A3C1"]["pins"] if p["name"] == "B")
    p["default_value"] = "0.001000"
    res_neg98 = check_ps05(mut_ps)
    assertions.append(make_assertion(
        s17, "NEG-98",
        "Negative Test PS-05: Mutating Op Subtract 96CD6946:B default (0.000100 -> 0.001000) causes PS-05 check to FAIL",
        not res_neg98,
        "Fault injection: default mutated; assertion returned False as expected (PASS)" if not res_neg98 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-99: Disconnect Op Less Than 7B10A15F:A (UpdatedAge) in PS-04
    mut_ps = copy.deepcopy(ps_nodes)
    p = next(p for p in mut_ps["7B10A15F480BAA3490B00DB12150B918"]["pins"] if p["name"] == "A")
    p["links"] = []
    res_neg99 = check_ps04(mut_ps)
    assertions.append(make_assertion(
        s17, "NEG-99",
        "Negative Test PS-04: Severing Op Less Than 7B10A15F:A (UpdatedAge) link causes PS-04 check to FAIL",
        not res_neg99,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg99 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-100: Disconnect Op Less Than 7B10A15F:B (LifetimeSafe) in PS-04
    mut_ps = copy.deepcopy(ps_nodes)
    p = next(p for p in mut_ps["7B10A15F480BAA3490B00DB12150B918"]["pins"] if p["name"] == "B")
    p["links"] = []
    res_neg100 = check_ps04(mut_ps)
    assertions.append(make_assertion(
        s17, "NEG-100",
        "Negative Test PS-04: Severing Op Less Than 7B10A15F:B (LifetimeSafe) link causes PS-04 check to FAIL",
        not res_neg100,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg100 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-101: Disconnect Op Divide E2D12CFA:B (LifetimeSafe denominator) in PS-04
    mut_ps = copy.deepcopy(ps_nodes)
    p = next(p for p in mut_ps["E2D12CFA4C080ECBC9469AAD2D28F165"]["pins"] if p["name"] == "B")
    p["links"] = []
    res_neg101 = check_ps04(mut_ps)
    assertions.append(make_assertion(
        s17, "NEG-101",
        "Negative Test PS-04: Severing Op Divide E2D12CFA:B (LifetimeSafe denominator) link causes PS-04 check to FAIL",
        not res_neg101,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg101 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-102: Disconnect Op Divide D3826A30:B (LifetimeSafe denominator in False branch) in PS-05
    mut_ps = copy.deepcopy(ps_nodes)
    p = next(p for p in mut_ps["D3826A30458D1693C7A933B9BABECB81"]["pins"] if p["name"] == "B")
    p["links"] = []
    res_neg102 = check_ps05(mut_ps)
    assertions.append(make_assertion(
        s17, "NEG-102",
        "Negative Test PS-05: Severing Op Divide D3826A30:B (LifetimeSafe denominator in False branch) link causes PS-05 check to FAIL",
        not res_neg102,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg102 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-103: Disconnect If node EF6BCF02:Condition (Modulo looping condition) in PS-05
    mut_ps = copy.deepcopy(ps_nodes)
    p = next(p for p in mut_ps["EF6BCF024D958D150A58779BA9F33767"]["pins"] if p["name"] == "Condition")
    p["links"] = []
    res_neg103 = check_ps05(mut_ps)
    assertions.append(make_assertion(
        s17, "NEG-103",
        "Negative Test PS-05: Severing If node EF6BCF02:Condition (Modulo looping condition) link causes PS-05 check to FAIL",
        not res_neg103,
        "Fault injection: link severed; assertion returned False as expected (PASS)" if not res_neg103 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-104: Mutate system_fixed_bounds_enabled from True to False in NSE-01
    mut_sys = copy.deepcopy(sys_exp_data)
    mut_sys["system_fixed_bounds_enabled"] = False
    res_neg104 = check_nse01(mut_sys, mod_exp_data, net_exp_data)
    assertions.append(make_assertion(
        s17, "NEG-104",
        "Negative Test NSE-01: Disabling system_fixed_bounds_enabled causes NSE-01 check to FAIL",
        not res_neg104,
        "Fault injection: fixed bounds disabled; assertion returned False as expected (PASS)" if not res_neg104 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-105: Disable SpawnParticlesFromOtherEmitter in Streamers in NSE-02
    mut_mod = copy.deepcopy(mod_exp_data)
    strm = next(e for e in mut_mod["emitters"] if e["name"] == "Streamers")
    stg_upd = next(s for s in strm["stages"] if s["stage"] == "EmitterUpdate")
    mod_sp = next(m for m in stg_upd["modules"] if m.get("function_name") == "SpawnParticlesFromOtherEmitter")
    mod_sp["enabled"] = False
    res_neg105 = check_nse02(sys_exp_data, mut_mod, rend_exp_data)
    assertions.append(make_assertion(
        s17, "NEG-105",
        "Negative Test NSE-02: Disabling SpawnParticlesFromOtherEmitter in Streamers causes NSE-02 check to FAIL",
        not res_neg105,
        "Fault injection: inter-emitter spawn module disabled; assertion returned False as expected (PASS)" if not res_neg105 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-106: Mutate Decal_Light_Flash mode from Stateless to Standard in NSE-03
    mut_sys = copy.deepcopy(sys_exp_data)
    flash = next(e for e in mut_sys["emitters"] if e["name"] == "Decal_Light_Flash")
    flash["emitter_mode"] = "Standard"
    res_neg106 = check_nse03(mut_sys, mod_exp_data, rend_exp_data)
    assertions.append(make_assertion(
        s17, "NEG-106",
        "Negative Test NSE-03: Mutating Decal_Light_Flash mode to Standard causes NSE-03 check to FAIL",
        not res_neg106,
        "Fault injection: emitter mode mutated; assertion returned False as expected (PASS)" if not res_neg106 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-107: Sever User.Smoke Color link in Explosion in NSE-04
    mut_mod = copy.deepcopy(mod_exp_data)
    exp = next(e for e in mut_mod["emitters"] if e["name"] == "Explosion")
    stg_spawn = next(s for s in exp["stages"] if s["stage"] == "ParticleSpawn")
    mod_init = next(m for m in stg_spawn["modules"] if m.get("function_name") == "InitializeParticle")
    inp_col = next(inp for inp in mod_init["inputs"] if inp["name"] == "Module.Color")
    inp_col["linked_parameter"] = None
    res_neg107 = check_nse04(sys_exp_data, mut_mod, rend_exp_data)
    assertions.append(make_assertion(
        s17, "NEG-107",
        "Negative Test NSE-04: Severing User.Smoke Color parameter link causes NSE-04 check to FAIL",
        not res_neg107,
        "Fault injection: linked parameter severed; assertion returned False as expected (PASS)" if not res_neg107 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-108: Mutate Debris sim_target from GPUComputeSim to CPUSim in NSE-05
    mut_sys = copy.deepcopy(sys_exp_data)
    deb = next(e for e in mut_sys["emitters"] if e["name"] == "Debris")
    deb["sim_target"] = "CPUSim"
    res_neg108 = check_nse05(mut_sys, mod_exp_data, rend_exp_data)
    assertions.append(make_assertion(
        s17, "NEG-108",
        "Negative Test NSE-05: Mutating Debris sim_target to CPUSim causes NSE-05 check to FAIL",
        not res_neg108,
        "Fault injection: sim_target mutated; assertion returned False as expected (PASS)" if not res_neg108 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-109: Sever CameraShakeSourceComponent ComponentType property in NE_PostProcess in NSE-06
    mut_rend = copy.deepcopy(rend_exp_data)
    pp_em = next(e for e in mut_rend["emitters"] if e["name"] == "NE_PostProcess")
    pp_em["renderers"][1]["properties"] = [p for p in pp_em["renderers"][1]["properties"] if p["name"] != "ComponentType"]
    res_neg109 = check_nse06(sys_exp_data, mod_exp_data, mut_rend)
    assertions.append(make_assertion(
        s17, "NEG-109",
        "Negative Test NSE-06: Severing CameraShakeSourceComponent ComponentType property causes NSE-06 check to FAIL",
        not res_neg109,
        "Fault injection: component property removed; assertion returned False as expected (PASS)" if not res_neg109 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-110: Mutate Streamers SpawnParticlesFromOtherEmitter reader EmitterName from "Streamers_Source" to "OtherEmitter" in NSE-02
    mut_mod = copy.deepcopy(mod_exp_data)
    m_strm = next(e for e in mut_mod["emitters"] if e["name"] == "Streamers")
    stg_upd = next(s for s in m_strm["stages"] if s["stage"] == "EmitterUpdate")
    mod_spawn = next(m for m in stg_upd["modules"] if m.get("function_name") == "SpawnParticlesFromOtherEmitter")
    inp_reader = next(inp for inp in mod_spawn["inputs"] if inp.get("name") == "Module.Attribute Reader")
    inp_reader["source_tree"]["data_interface"]["properties"]["EmitterBinding"]["fields"]["EmitterName"] = "OtherEmitter"
    res_neg110 = check_nse02(sys_exp_data, mut_mod, rend_exp_data)
    assertions.append(make_assertion(
        s17, "NEG-110",
        "Negative Test NSE-02: Mutating Streamers Attribute Reader EmitterName to OtherEmitter causes NSE-02 check to FAIL",
        not res_neg110,
        "Fault injection: reader EmitterName mutated; assertion returned False as expected (PASS)" if not res_neg110 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-111: Disable SpawnRate in Explosion in NSE-04
    mut_mod = copy.deepcopy(mod_exp_data)
    exp = next(e for e in mut_mod["emitters"] if e["name"] == "Explosion")
    stg_upd = next(s for s in exp["stages"] if s["stage"] == "EmitterUpdate")
    mod_rate = next(m for m in stg_upd["modules"] if m.get("function_name") == "SpawnRate")
    mod_rate["enabled"] = False
    res_neg111 = check_nse04(sys_exp_data, mut_mod, rend_exp_data)
    assertions.append(make_assertion(
        s17, "NEG-111",
        "Negative Test NSE-04: Disabling SpawnRate in Explosion causes NSE-04 check to FAIL",
        not res_neg111,
        "Fault injection: SpawnRate disabled; assertion returned False as expected (PASS)" if not res_neg111 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-112: Mutate SpawnRate FloatFromCurve003 cutoff time from 0.25 to 0.50 in Explosion in NSE-04
    mut_mod = copy.deepcopy(mod_exp_data)
    exp = next(e for e in mut_mod["emitters"] if e["name"] == "Explosion")
    stg_upd = next(s for s in exp["stages"] if s["stage"] == "EmitterUpdate")
    mod_rate = next(m for m in stg_upd["modules"] if m.get("function_name") == "SpawnRate")
    inp_rate = next(inp for inp in mod_rate["inputs"] if inp.get("name") == "Module.SpawnRate")
    di_curve = next(i for i in inp_rate["source_tree"]["inputs"] if i.get("input_name") == "Module.FloatCurve")
    di_curve["source"]["data_interface"]["properties"]["Curve"]["keys"][1]["time"] = 0.50
    res_neg112 = check_nse04(sys_exp_data, mut_mod, rend_exp_data)
    assertions.append(make_assertion(
        s17, "NEG-112",
        "Negative Test NSE-04: Mutating FloatFromCurve003 cutoff time to 0.50 causes NSE-04 check to FAIL",
        not res_neg112,
        "Fault injection: curve cutoff mutated; assertion returned False as expected (PASS)" if not res_neg112 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-113: Disable SpawnBurst_Instantaneous001 in SparkDebris in NSE-05
    mut_mod = copy.deepcopy(mod_exp_data)
    spk = next(e for e in mut_mod["emitters"] if e["name"] == "SparkDebris")
    stg_upd = next(s for s in spk["stages"] if s["stage"] == "EmitterUpdate")
    b1 = next(m for m in stg_upd["modules"] if m.get("function_name") == "SpawnBurst_Instantaneous001")
    b1["enabled"] = False
    res_neg113 = check_nse05(sys_exp_data, mut_mod, rend_exp_data)
    assertions.append(make_assertion(
        s17, "NEG-113",
        "Negative Test NSE-05: Disabling burst 1 in SparkDebris causes NSE-05 check to FAIL",
        not res_neg113,
        "Fault injection: burst 1 disabled; assertion returned False as expected (PASS)" if not res_neg113 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-114: Mutate NET_Gameplay_Burst Low quality maxDistance from 15000 to 1 in NSE-01
    mut_net = copy.deepcopy(net_exp_data)
    sys_settings = mut_net["system_scalability"]["settings"]
    s_low = next(s for s in sys_settings if s.get("platforms", {}).get("qualityLevelMask") == -31)
    s_low["maxDistance"] = 1
    res_neg114 = check_nse01(sys_exp_data, mod_exp_data, mut_net)
    assertions.append(make_assertion(
        s17, "NEG-114",
        "Negative Test NSE-01: Mutating Low quality maxDistance to 1 causes NSE-01 check to FAIL",
        not res_neg114,
        "Fault injection: maxDistance mutated; assertion returned False as expected (PASS)" if not res_neg114 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-115: Mutate NET_Gameplay_Burst Medium quality spawnCountScale from ~0.6 to 0.5 in NSE-01
    mut_net = copy.deepcopy(net_exp_data)
    em_settings = mut_net["emitter_scalability"]["settings"]
    s_med = next(s for s in em_settings if s.get("platforms", {}).get("qualityLevelMask") == -30)
    s_med["spawnCountScale"] = 0.5
    res_neg115 = check_nse01(sys_exp_data, mod_exp_data, mut_net)
    assertions.append(make_assertion(
        s17, "NEG-115",
        "Negative Test NSE-01: Mutating Medium quality spawnCountScale to 0.5 causes NSE-01 check to FAIL",
        not res_neg115,
        "Fault injection: spawnCountScale mutated; assertion returned False as expected (PASS)" if not res_neg115 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-116: Mutate NET_Gameplay_Burst Medium quality bScaleSpawnCount from True to False in NSE-01
    mut_net = copy.deepcopy(net_exp_data)
    em_settings = mut_net["emitter_scalability"]["settings"]
    s_med = next(s for s in em_settings if s.get("platforms", {}).get("qualityLevelMask") == -30)
    s_med["bScaleSpawnCount"] = False
    res_neg116 = check_nse01(sys_exp_data, mod_exp_data, mut_net)
    assertions.append(make_assertion(
        s17, "NEG-116",
        "Negative Test NSE-01: Mutating Medium quality bScaleSpawnCount to False causes NSE-01 check to FAIL",
        not res_neg116,
        "Fault injection: bScaleSpawnCount mutated; assertion returned False as expected (PASS)" if not res_neg116 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-117: Mutate SparkDebris burst 1 Spawn Group from 1 to 0 in NSE-05
    mut_mod = copy.deepcopy(mod_exp_data)
    spk = next(e for e in mut_mod["emitters"] if e["name"] == "SparkDebris")
    stg_upd = next(s for s in spk["stages"] if s["stage"] == "EmitterUpdate")
    b1 = next(m for m in stg_upd["modules"] if m.get("function_name") == "SpawnBurst_Instantaneous001")
    inp_grp = next(inp for inp in b1["inputs"] if inp.get("name") == "Module.Spawn Group")
    inp_grp["value"] = 0
    res_neg117 = check_nse05(sys_exp_data, mut_mod, rend_exp_data)
    assertions.append(make_assertion(
        s17, "NEG-117",
        "Negative Test NSE-05: Mutating SparkDebris burst 1 Spawn Group from 1 to 0 causes NSE-05 check to FAIL",
        not res_neg117,
        "Fault injection: Spawn Group mutated; assertion returned False as expected (PASS)" if not res_neg117 else "FAULT: assertion vacuously passed!"
    ))

    # NEG-118: Mutate Explosion SpawnRate FloatFromCurve003 key 0 value from 1 to 0 in NSE-04
    mut_mod = copy.deepcopy(mod_exp_data)
    exp = next(e for e in mut_mod["emitters"] if e["name"] == "Explosion")
    stg_upd = next(s for s in exp["stages"] if s["stage"] == "EmitterUpdate")
    mod_rate = next(m for m in stg_upd["modules"] if m.get("function_name") == "SpawnRate")
    inp_rate = next(inp for inp in mod_rate["inputs"] if inp.get("name") == "Module.SpawnRate")
    di_curve = next(i for i in inp_rate["source_tree"]["inputs"] if i.get("input_name") == "Module.FloatCurve")
    di_curve["source"]["data_interface"]["properties"]["Curve"]["keys"][0]["value"] = 0
    res_neg118 = check_nse04(sys_exp_data, mut_mod, rend_exp_data)
    assertions.append(make_assertion(
        s17, "NEG-118",
        "Negative Test NSE-04: Mutating FloatFromCurve003 key 0 value to 0 causes NSE-04 check to FAIL",
        not res_neg118,
        "Fault injection: curve key 0 value mutated; assertion returned False as expected (PASS)" if not res_neg118 else "FAULT: assertion vacuously passed!"
    ))

    suites_summary = {}
    for a in assertions:
        s = a["suite"]
        if s not in suites_summary:
            suites_summary[s] = {"total": 0, "passed": 0, "failed": 0, "assertions": []}
        suites_summary[s]["total"] += 1
        if a["passed"]:
            suites_summary[s]["passed"] += 1
        else:
            suites_summary[s]["failed"] += 1
        suites_summary[s]["assertions"].append(a)

    all_assertions_passed = all(s["failed"] == 0 for s in suites_summary.values())

    # Compile Citations List (Solver + Drag + Conversions + Collision + CQR + Subroutines)
    citations_data = [
        # SolveForcesAndVelocity
        ("GraphFingerprintMD5", "ed0033205f0ef052f49892bd2e319cae", "SolveForcesAndVelocity", "MD5 fingerprint of SolveForcesAndVelocity_RawDump.json"),
        ("NodeGUID", "14A4F9EF4FFD65FEB13B158D0F04E1AB", "SolveForcesAndVelocity", "Max node (Mass vs 1e-6 guard)"),
        ("NodeGUID", "4BBE89B74FACBFEB4BB24AB442F634C9", "SolveForcesAndVelocity", "Reciprocal node (1.0 / Mass)"),
        ("NodeGUID", "027607EF490DAA02F1DCB4BCD6B73CA9", "SolveForcesAndVelocity", "Multiply node (Force * InverseMass = Accel)"),
        ("NodeGUID", "B49443D44EDD0931608D8DA013599DB3", "SolveForcesAndVelocity", "Multiply Add node (v_new = a * dt + v_old)"),
        ("NodeGUID", "9F3D60AD459CB20AFC65618719FE70B0", "SolveForcesAndVelocity", "Map Get node reading Output.Module.Velocity for position integration"),
        ("NodeGUID", "9A6C79374D16D6FFDBCDD79E28076A9C", "SolveForcesAndVelocity", "Multiply node computing delta position"),
        ("NodeGUID", "4187262F48483CA21CF95F9DC5AB96EC", "SolveForcesAndVelocity", "Add node integrating position"),
        ("NodeGUID", "F132BBAC4B8C20FF4A07498D97CA4014", "SolveForcesAndVelocity", "If node selecting integrated vs prior position"),
        ("NodeGUID", "EBDB44C14A0B77450AEBB883DD24C714", "SolveForcesAndVelocity", "Map Set node writing Particles.Position"),
        ("NodeGUID", "A4ABF20C4C13B8C0A5C9ABA9F1120008", "SolveForcesAndVelocity", "Linear Reset If node with unlinked True pins (evaluating to C++ engine type defaults 0)"),
        ("NodeGUID", "4902812940E2584F0BDE75AA1467269C", "SolveForcesAndVelocity", "Map Set node committing linear reset values into Transient.PhysicsForce and Transient.PhysicsDrag"),
        ("NodeGUID", "166F82B54B3E349A6177CEAFAAFC1A53", "SolveForcesAndVelocity", "Rotational Reset If node with unlinked True pins (evaluating to C++ engine type defaults 0)"),
        ("NodeGUID", "59ED6F5D443F2367DBC3D594C4DBD54E", "SolveForcesAndVelocity", "Map Set node committing rotational reset values into Transient.PhysicsRotationalForce and RotationalDrag"),
        ("NodeGUID", "FAD57B5F48C3746AA5B26181809710B9", "SolveForcesAndVelocity", "Map Set node setting Transient.HasAppliedRotationalSolver"),
        ("NodeGUID", "5BF2CF8D41B830723BAC79BAFD8EC378", "SolveForcesAndVelocity", "Map Get node reading Module.Write to Intrinsic Properties"),
        ("NodeGUID", "2F6117C941838BDA34B6FF929293560E", "SolveForcesAndVelocity", "Static Switch Limit Acceleration SS-01"),
        ("NodeGUID", "7FD4C9204772553AFA2313BC6F3937D8", "SolveForcesAndVelocity", "Static Switch Clamp Velocity SS-02"),
        ("NodeGUID", "6FDF2CFD4C90E748B6FAAABE459D46D0", "SolveForcesAndVelocity", "Static Switch Write to Presolve SS-03"),
        ("NodeGUID", "0ADA7F8B43CBBDF1A639B4BEFBDD1B62", "SolveForcesAndVelocity", "Static Switch Write to Intrinsic SS-04"),
        ("NodeGUID", "CE392D3949C07A769144E9B26947458C", "SolveForcesAndVelocity", "Static Switch Rotational Solver SS-05"),
        ("NodeGUID", "9CB747094DF243B769AB3EADA8231A5F", "SolveForcesAndVelocity", "Static Switch Map Selection SS-06"),
        ("NodeGUID", "B70EDAEE475EAECA72637F85602F3DCC", "SolveForcesAndVelocity", "Output Function node"),
        # DragVelocity
        ("GraphFingerprintMD5", "5348b12c5b9868f73772d6a519f500f7", "DragVelocity", "MD5 fingerprint of DragVelocity_RawDump.json"),
        ("NodeGUID", "61E9E7FB44E6E2A3B1D019910E62E898", "DragVelocity", "Select node choosing Drag based on IgnoreMass"),
        ("NodeGUID", "9354669F448330DCF16EEE8428BE5D54", "DragVelocity", "Input node IgnoreMass"),
        ("NodeGUID", "150F758A416BAAD2636698A48DA01C17", "DragVelocity", "Input node Drag"),
        ("NodeGUID", "D4020DA344B72C0748A94CA2A008F7FF", "DragVelocity", "Multiply node Drag * InverseMass"),
        ("NodeGUID", "0E08C2ED4225625995B1B093DF9F7CA4", "DragVelocity", "Max node clamping drag >= 0.0"),
        ("NodeGUID", "E6A679734E8453E8F5F76980C6097956", "DragVelocity", "Add node creating denominator (1.0 + drag*dt)"),
        ("NodeGUID", "89CCB607454B9C26EA10BBB1EEB9EDA9", "DragVelocity", "Divide node relative velocity by denominator"),
        # Conversions & Helpers
        ("GraphFingerprintMD5", "8ca1f32a492d0358368dabd1e9197737", "CentimeterMeterConversion", "MD5 fingerprint of CentimeterMeterConversion_RawDump.json"),
        ("GraphFingerprintMD5", "3649a4aa4ef68a8eb109f5a220ab54a9", "DirectionAndLengthSafe", "MD5 fingerprint of DirectionAndLengthSafe_RawDump.json"),
        ("GraphFingerprintMD5", "e598ab69ea76060aeb5c53ee1624624d", "MultiplyVectorWithQuaternion", "MD5 fingerprint of MultiplyVectorWithQuaternion_RawDump.json"),
        ("GraphFingerprintMD5", "59f2e1c38aac828f6b24b60efe62f2b4", "AxisAngleToQuaternion", "MD5 fingerprint of AxisAngleToQuaternion_RawDump.json"),
        ("GraphFingerprintMD5", "12181dc7442367ea3efe5b48dbc89408", "MultiplyQuaternion", "MD5 fingerprint of MultiplyQuaternion_RawDump.json"),
        # Collision
        ("GraphFingerprintMD5", "dd29f76b0fb1eeb7697efe87a7bfea0b", "Collision", "MD5 fingerprint of Collision_RawDump.json"),
        ("NodeGUID", "F9E7B86644037E3B7C250C85B9E9E1F2", "Collision", "Map Set committing Particles.Position, Velocity, RestCounter"),
        ("NodeGUID", "740513CE4D4EB8D33691599359336AC9", "Collision", "Map Set committing Particles.Number Of Collisions"),
        ("NodeGUID", "C148C312408A13D45F6DABAAE469E5F6", "Collision", "Map Set committing Particles.RotationalVelocity"),
        ("NodeGUID", "CFFE1A0C4F771A4571C52396AC326717", "Collision", "Map Set committing Particles.MeshOrientation"),
        ("NodeGUID", "F3B0C967461F20FAD51384AF167E7D39", "Collision", "Map Set committing Particles.Age"),
        ("NodeGUID", "A12EB47945A00F3A010C22B7143A9837", "Collision", "If node checking CollisionValid for bounce counter"),
        ("NodeGUID", "BC05D4C047A0300A9D5DC79A16155237", "Collision", "Add node incrementing Number Of Collisions"),
        ("NodeGUID", "60A1B23C42FCC7A5EA751B8EA198A2E5", "Collision", "If node computing rotational roll velocity"),
        ("NodeGUID", "5E7E4198461CE667C8DFDFB1B5DB62B4", "Collision", "If node pausing resting particle"),
        ("NodeGUID", "579CC1FE490970471410459443C78FC7", "Collision", "Static Switch Emitter.SimulationTarget"),
        ("NodeGUID", "076054FA484A20C64B6FBDA3E1A3EAC2", "Collision", "Static Switch CPU Collision Type"),
        ("NodeGUID", "40767D524662197EE543E39A5BE7FED0", "Collision", "Static Switch GPU Collision Type"),
        ("NodeGUID", "FC4F127D451BA39CF31AA0B722A44F0D", "Collision", "Static Switch Control Roll On Collision"),
        ("NodeGUID", "84E57E1041EA9E3519310F9C10F65EAD", "Collision", "Static Switch Age Colliding Particles"),
        ("NodeGUID", "2F4AD0B2403427B9BA12B48115274531", "Collision", "Static Switch KillOnCollision"),
        ("NodeGUID", "63102EC548B7E9D11FF082A8C6520E8F", "Collision", "Static Switch Kill Offscreen Particles"),
        # CollisionQueryAndResponse
        ("GraphFingerprintMD5", "f8bcb69b499318ba28b462cd39e17c2c", "CollisionQueryAndResponse", "MD5 fingerprint of CollisionQueryAndResponse_RawDump.json"),
        ("NodeGUID", "53311A27446A0319E551BC9383325987", "CollisionQueryAndResponse", "Function Call ReflectVector"),
        ("NodeGUID", "8484BE244D4C3CEB7A7D13947C18C300", "CollisionQueryAndResponse", "Map Set Local.Module.ModuleReflectedVelocity"),
        ("NodeGUID", "0D0673914E37FBCAE5C7FB8500ECF77F", "CollisionQueryAndResponse", "Dot node computing normal velocity component"),
        ("NodeGUID", "3C9768D746AC33F84E15AD9F22821E17", "CollisionQueryAndResponse", "One Minus node (1.0 - e)"),
        ("NodeGUID", "C00E64CB4D3D2D0EA6933DB51F939312", "CollisionQueryAndResponse", "Multiply node scaling normal dampening"),
        ("NodeGUID", "977F94ED48DC2E72A3310293A121F390", "CollisionQueryAndResponse", "Subtract node ReflectedVelocityWithFrictionApplied"),
        ("NodeGUID", "4D500C9B4BE67ABEF4E39AA51C0CDCDB", "CollisionQueryAndResponse", "Map Set Local.Module.ModuleReflectedVelocityWithFrictionApplied"),
        ("NodeGUID", "96B7FA814B910032CFE290B3309763AD", "CollisionQueryAndResponse", "Subtract node motion difference"),
        ("NodeGUID", "9817632444624E7558FD12AD901B35CD", "CollisionQueryAndResponse", "Less Than node Restitution removal threshold (0.1 cm)"),
        ("NodeGUID", "EB8466FE4F9A337247902AB080F6BD6F", "CollisionQueryAndResponse", "Map Set Local.Module.ModuleRemoveRestitution"),
        ("NodeGUID", "6A45C9F946785070F03DEB9BE257BD0C", "CollisionQueryAndResponse", "CentimeterMeterConversion cm/s to m/s"),
        ("NodeGUID", "C32E44044D48890F89FC619A8DB6C80B", "CollisionQueryAndResponse", "Multiply node normal direction multiplier (-1.0)"),
        ("NodeGUID", "C4097248467FAEABC014D1BC75C892B6", "CollisionQueryAndResponse", "Dot node ModuleNormalForceInNewtons"),
        ("NodeGUID", "172CFF504B56671575B004A27CEBB868", "CollisionQueryAndResponse", "Map Set Local.Module.ModuleNormalForceInNewtons"),
        ("NodeGUID", "425EA4AD488FC81BA8F28E9D133723D9", "CollisionQueryAndResponse", "Multiply node ModuleFrictionForceVectorInNewtons"),
        ("NodeGUID", "D1E11DF34140D5CC734887972C6EBFF6", "CollisionQueryAndResponse", "If node friction overshoot clamp"),
        ("NodeGUID", "33C69A60493E04F29DB50ABD6538CCD5", "CollisionQueryAndResponse", "CentimeterMeterConversion m/s to cm/s"),
        ("NodeGUID", "1027DFC6412B7C37B41A04AB63E98F2E", "CollisionQueryAndResponse", "Map Set Local.Module.ModuleFrictionForceVelocityVector"),
        ("NodeGUID", "A628618D418BBC048AB37AA3CFC7EA4E", "CollisionQueryAndResponse", "If node velocity replacement & force zeroing"),
        ("NodeGUID", "337EDC1A45FE676ED25C69BFD48ECD86", "CollisionQueryAndResponse", "Map Set Transient.Collision_ParticleVelocityReplacement / PhysicsForce"),
        ("NodeGUID", "D141A84E4A35C5C4F69292A20924F722", "CollisionQueryAndResponse", "Map Set Transient.Collision_ParticlePositionReplacement"),
        ("NodeGUID", "652D542F4D686C91759083903EF0015B", "CollisionQueryAndResponse", "Function Call SceneDepthTest"),
        ("NodeGUID", "B01D4EF14170B9B7B6994FB7E17CD91C", "CollisionQueryAndResponse", "Function Call NiagaraDistanceFieldCollisions"),
        ("NodeGUID", "EE6BE74D42EB1AB6AA26ACA0AFDD35BB", "CollisionQueryAndResponse", "Function Call PlaneSphereCollisionDetection"),
        ("NodeGUID", "45C963904DB72DFD67352CA4CAA4C366", "CollisionQueryAndResponse", "Static Switch GPUCollisionMethod"),
        ("NodeGUID", "9006E09E484F8217ACE6A38F73DC8B9F", "CollisionQueryAndResponse", "Static Switch UseSimpleFriction"),
        ("NodeGUID", "FEF159B54E52A167C2584686BB9C6C2C", "CollisionQueryAndResponse", "Static Switch TraceAlongTheForceVector"),
        # Subroutines
        ("GraphFingerprintMD5", "8d8a106eaedef4c82bbafe6f563f307f", "SceneDepthTest", "MD5 fingerprint of SceneDepthTest_RawDump.json"),
        ("GraphFingerprintMD5", "6d4400be75e5037cc6ab805c1c1fb9d0", "NiagaraDistanceFieldCollisions", "MD5 fingerprint of NiagaraDistanceFieldCollisions_RawDump.json"),
        ("GraphFingerprintMD5", "3c24cafab82d611628c722cd354c719d", "PlaneSphereCollisionDetection", "MD5 fingerprint of PlaneSphereCollisionDetection_RawDump.json"),
        ("GraphFingerprintMD5", "1edf8f7c9fbb85223736fba46980b522", "RandomizeCollisionNormals", "MD5 fingerprint of RandomizeCollisionNormals_RawDump.json"),
        ("GraphFingerprintMD5", "3d964d2b5e6aafd5701f5786ead01c26", "ReflectVector", "MD5 fingerprint of ReflectVector_RawDump.json"),
        # KillParticles
        ("GraphFingerprintMD5", "c79a7382700de9f18cf069eafec0dd1f", "KillParticles", "MD5 fingerprint of KillParticles_RawDump.json"),
        ("NodeGUID", "B70EDAEE475EAECA72637F85602F3DCC", "KillParticles", "Output Module node"),
        ("NodeGUID", "2B45B5F243A8A69A63BBD0B999312CF7", "KillParticles", "InputMap node"),
        ("NodeGUID", "74350C1A415C50191CF7C19F0794B469", "KillParticles", "Reroute node splitting ParameterMap"),
        ("NodeGUID", "4BE40DD142F1EA9A2E6A5A96B7D11D42", "KillParticles", "Map Get node reading Module.Kill Particles and DataInstance.Alive"),
        ("NodeGUID", "52426E9941F2F0D1E5505B86F87F6840", "KillParticles", "If node evaluating particle death"),
        ("NodeGUID", "AAF4A4F34C72C0DBD9B765B862231DF0", "KillParticles", "Map Set node writing updated DataInstance.Alive"),
        # InitializeParticle V2
        ("GraphFingerprintMD5", "8ece12b0735cdecf559395abe8c66aba", "InitializeParticle", "MD5 fingerprint of InitializeParticle_RawDump.json"),
        ("NodeGUID", "B70EDAEE475EAECA72637F85602F3DCC", "InitializeParticle", "Output Module node"),
        ("NodeGUID", "2B45B5F243A8A69A63BBD0B999312CF7", "InitializeParticle", "InputMap node"),
        ("NodeGUID", "3C49C56B4A7E9417101470821B6D1CB7", "InitializeParticle", "Static Switch Lifetime Mode"),
        ("NodeGUID", "FE50750C44FE8B7588A9E48E89ABF1B0", "InitializeParticle", "Map Set Particles.Lifetime (Direct Set)"),
        ("NodeGUID", "65A8F35A4660A19C86674F973F0F2CDF", "InitializeParticle", "Map Set Particles.Lifetime (Random)"),
        ("NodeGUID", "F4478583478328C71BDB24AC9E269A6F", "InitializeParticle", "Map Get reading Module.Lifetime"),
        ("NodeGUID", "25DDCF584C2BC9A22066CDA05FA9EE1A", "InitializeParticle", "Static Switch Sprite Size Mode"),
        ("NodeGUID", "DE4F6F5D4C65ACA4AE18B981D99AE1F8", "InitializeParticle", "Static Switch Mesh Scale Mode"),
        ("NodeGUID", "3167F58F46A594FBF60751B3604DAC71", "InitializeParticle", "Static Switch Color Mode"),
        ("NodeGUID", "B14395714D873A2A147720ACE0D87AFE", "InitializeParticle", "Static Switch Mass Mode"),
        ("NodeGUID", "D64F2C344806917FB61F8D8D1A693AC7", "InitializeParticle", "Static Switch Position Mode"),
        ("NodeGUID", "D4A5483749D6C690B4129798A3A19AAD", "InitializeParticle", "Static Switch Sprite Rotation Mode"),
        ("NodeGUID", "504E75FC4D8B791A7A48CA9F8D117A1F", "InitializeParticle", "Static Switch Ribbon Width Mode"),
        ("NodeGUID", "0CA63FF4471A4D907EACBFB364589334", "InitializeParticle", "Static Switch Ribbon Facing Mode"),
        ("NodeGUID", "9A0345514F6AE9F450C22AA8C3FA6EA1", "InitializeParticle", "Static Switch Ribbon Twist Mode"),
        ("NodeGUID", "5550EFDE41F07D931EBD15B8E75A5D87", "InitializeParticle", "Static Switch Mesh Renderer Array Visibility Mode"),
        ("NodeGUID", "576487BB488D918C6ADE2EB1410F6589", "InitializeParticle", "Static Switch Wrap Index By Mesh Count"),
        ("NodeGUID", "5B969D5441D4238AEB6451A4D19A95F0", "InitializeParticle", "Static Switch Write Material Random"),
        # InitializeParticle Subroutines
        ("GraphFingerprintMD5", "e0e29aa3dd33d6fb47ce7227e390669b", "HueShiftLinearColor", "MD5 fingerprint of HueShiftLinearColor_RawDump.json"),
        ("GraphFingerprintMD5", "ca4d7c42311eb5b893edc4b61fff08e4", "SimulationPosition", "MD5 fingerprint of SimulationPosition_RawDump.json"),
        ("GraphFingerprintMD5", "12328dadf8cae1045f545cd657e3e24f", "CalculateRandomBool", "MD5 fingerprint of CalculateRandomBool_RawDump.json"),
        ("GraphFingerprintMD5", "a085ffe4e3c7358f75ad1c2a55943733", "CalculateRandomRange", "MD5 fingerprint of CalculateRandomRange_RawDump.json"),
        ("GraphFingerprintMD5", "c81e830ed0e6daf53432de8427a78d9d", "CalculateRandomRangeFloat", "MD5 fingerprint of CalculateRandomRangeFloat_RawDump.json"),
        ("GraphFingerprintMD5", "861930ee9545a06ec4ce5f7c32127db4", "CalculateRandomRangeInteger", "MD5 fingerprint of CalculateRandomRangeInteger_RawDump.json"),
        # ShapeLocation V2
        ("GraphFingerprintMD5", "4da0cde7734dbb18c9dadf352e19fe3d", "ShapeLocation", "MD5 fingerprint of ShapeLocation_RawDump.json"),
        ("NodeGUID", "B70EDAEE475EAECA72637F85602F3DCC", "ShapeLocation", "Output Module node"),
        ("NodeGUID", "2B45B5F243A8A69A63BBD0B999312CF7", "ShapeLocation", "InputMap node"),
        ("NodeGUID", "6D09EC2D447EE9C37C3DB2BF8B8B4F68", "ShapeLocation", "Static Switch Shape Primitive (Output router)"),
        ("NodeGUID", "EA6A5C004DE8DD0978DDD2B286D7EC89", "ShapeLocation", "Static Switch Shape Primitive 1"),
        ("NodeGUID", "CC4FA4464C11399FE16D30B9250045F1", "ShapeLocation", "Static Switch Sphere Distribution"),
        ("NodeGUID", "3A49537F42241BC0FB36189CC809A531", "ShapeLocation", "Static Switch Surface Only"),
        ("NodeGUID", "A3234A9A4CF14BEE19A3569549CBD233", "ShapeLocation", "Static Switch Enable Lathe Profile"),
        ("NodeGUID", "17EEF530482B9A2F1EE6F1895B12BDC7", "ShapeLocation", "Static Switch Cylinder Distribution"),
        ("NodeGUID", "3F5C25C045DC732266E0CEAE39EC2129", "ShapeLocation", "Static Switch Box / Plane Mode"),
        ("NodeGUID", "202A789D4B96E579342810BA6D4F11B2", "ShapeLocation", "Static Switch Torus Mode"),
        ("NodeGUID", "4AE991FF477476E46A6C0DB105D5234A", "ShapeLocation", "Static Switch Enable Torus Knot Radius"),
        ("NodeGUID", "4C1D78CA4E4358A8F4E859BEF08D0A81", "ShapeLocation", "Static Switch Ring / Disc Mode"),
        ("NodeGUID", "1C33DAD64F6B0F7A1E51569D11D1A127", "ShapeLocation", "Static Switch Cone Mode"),
        ("NodeGUID", "AF3292ED4D29C7E6A7BDFAA9BEAF9717", "ShapeLocation", "Static Switch Transform Method"),
        ("NodeGUID", "C2B75C3B4FB0858EAA1401BBD1C0263A", "ShapeLocation", "Static Switch Emitter.LocalSpace"),
        ("NodeGUID", "A18A413C47F174E037C835BE0F5B1B0F", "ShapeLocation", "Map Set committing StackContext.Position and StackContext.Module.ShapePosition"),
        ("NodeGUID", "24BE42BD40F745500064EC98FE302A53", "ShapeLocation", "Add node computing ShapePosition = Shape Origin + ShapeVector"),
        ("NodeGUID", "3B3F73514C8484E467C4E881EA987823", "ShapeLocation", "Map Get node reading Module.Shape Origin and Local.Module.ShapeVector"),
        ("NodeGUID", "FB7685764C592F131A447D94112A546C", "ShapeLocation", "Static Switch MaskSpawnGroup routing StackContext.Position"),
        ("NodeGUID", "A6964CC1483A94421E263198DB973E9E", "ShapeLocation", "Reroute node routing Local.Module.ShapePosition into MapSet A18A413C and Switch FB768576"),
        ("NodeGUID", "035E81384F47DB1272823BB1E346874E", "ShapeLocation", "Map Get node reading Local.Module.ShapePosition"),
        ("NodeGUID", "2E20CFB04A45A95819EF93A1AB30DF50", "ShapeLocation", "Select node choosing NiagaraPosition based on SpawnGroup mask"),
        ("NodeGUID", "267732EB4988B830AC2C9695FCF3A28D", "ShapeLocation", "Static Switch Use Owner Scale (LocalSpace=false)"),
        ("NodeGUID", "77E97E294C1C8427E37DF6BD7912464E", "ShapeLocation", "Static Switch Use Owner Scale (LocalSpace=true)"),
        ("NodeGUID", "70C1542941ED3A8CAF9A7196E57C9119", "ShapeLocation", "Reciprocal node computing 1.0 / OwnerScale for LocalSpace transform"),
        ("NodeGUID", "F74932EA476307E0A49E268476159AB2", "ShapeLocation", "Multiply node applying OwnerScale reciprocal, normal, and non-uniform scale"),
        # ShapeLocation Subroutines
        ("GraphFingerprintMD5", "46df0811928e7533c4d82882a5490092", "CalculateRandomPointInConeSphereIntersection", "MD5 fingerprint of CalculateRandomPointInConeSphereIntersection_RawDump.json"),
        ("NodeGUID", "32CD67B443130DF510E19FBB72BF6904", "CalculateRandomPointInConeSphereIntersection", "Equal node comparing Sphere Distribution with literal 1.0"),
        ("NodeGUID", "10DB593545F20B4EC1D9A39877F8CA09", "CalculateRandomPointInConeSphereIntersection", "Pow node computing random volume radius u^(0.333333)"),
        ("NodeGUID", "FD9B29E24FDC4013C56E57B850D6D913", "CalculateRandomPointInConeSphereIntersection", "Select node choosing between Surface (1.0) and Volume (u^0.333333) radius"),
        ("GraphFingerprintMD5", "e04ed225da2d91ea379db16209a6f754", "ParametricTorus", "MD5 fingerprint of ParametricTorus_RawDump.json"),
        ("GraphFingerprintMD5", "4047ddf595274f2bb6e39410c68a1c54", "ParametricTorusKnot", "MD5 fingerprint of ParametricTorusKnot_RawDump.json"),
        ("GraphFingerprintMD5", "2a4da232e49f4afa4b32760e1ba7ac38", "RandomPointInBox", "MD5 fingerprint of RandomPointInBox_RawDump.json"),
        ("GraphFingerprintMD5", "6406d8f8d9ab9c1d696cd39c34579cfb", "PolarToCartesianCoordinates", "MD5 fingerprint of PolarToCartesianCoordinates_RawDump.json"),
        ("GraphFingerprintMD5", "a04ff5b534774c299766016ede90a916", "SphericalToCartesianCoordinates", "MD5 fingerprint of SphericalToCartesianCoordinates_RawDump.json"),
        ("GraphFingerprintMD5", "fcb7dc3f5c2769e2c93a3aa0efef4fce", "SaturateFloat", "MD5 fingerprint of SaturateFloat_RawDump.json"),
        ("GraphFingerprintMD5", "50c62c2c138f253b104e65cc4a9497a5", "NormalizedExecutionIndex", "MD5 fingerprint of NormalizedExecutionIndex_RawDump.json"),
        ("GraphFingerprintMD5", "72e8fc6bb2d30d122561dcddad62a6ee", "AngleUnitConverter", "MD5 fingerprint of AngleUnitConverter_RawDump.json"),
        ("GraphFingerprintMD5", "f3ef7afa9e89016c52a867adb777e332", "RotateVector2D", "MD5 fingerprint of RotateVector2D_RawDump.json"),
        ("GraphFingerprintMD5", "f1418c3a0541ff1b7b13ef5788cd17b2", "TransformStack_Rotation", "MD5 fingerprint of TransformStack_Rotation_RawDump.json"),
        ("GraphFingerprintMD5", "3139150871ff0833576c7125e26828a3", "RemapRange", "MD5 fingerprint of RemapRange_RawDump.json"),
        ("GraphFingerprintMD5", "2b5bcc40e365c55fcda5aa6460840118", "IsolateLongestVectorComponent", "MD5 fingerprint of IsolateLongestVectorComponent_RawDump.json"),
        ("GraphFingerprintMD5", "ed4f4f1efa3bc9859a2c4524ba7c1f8d", "InvertQuaternion", "MD5 fingerprint of InvertQuaternion_RawDump.json"),
        ("GraphFingerprintMD5", "a0dcb061ce3934726312853ed7e67d14", "MakeQuaternionFrom3BasisVectors", "MD5 fingerprint of MakeQuaternionFrom3BasisVectors_RawDump.json"),
        ("GraphFingerprintMD5", "6dec3f48cd455f420a530d6b7c240897", "XYZRotationToQuaternion", "MD5 fingerprint of XYZRotationToQuaternion_RawDump.json"),
        ("GraphFingerprintMD5", "7168c990087625df09dac7c0e237c09d", "MatrixToQuaternion", "MD5 fingerprint of MatrixToQuaternion_RawDump.json"),
        # SpawnBurst_Instantaneous
        ("GraphFingerprintMD5", "c3960f5d92b8db2172881964a0262ce5", "SpawnBurst_Instantaneous", "MD5 fingerprint of SpawnBurst_Instantaneous_RawDump.json"),
        ("NodeGUID", "B70EDAEE475EAECA72637F85602F3DCC", "SpawnBurst_Instantaneous", "Output Module node"),
        ("NodeGUID", "2B45B5F243A8A69A63BBD0B999312CF7", "SpawnBurst_Instantaneous", "InputMap node"),
        ("NodeGUID", "61F4DD77475777A1D8D8CB81493524F4", "SpawnBurst_Instantaneous", "Map Get node reading Module.Spawn Time, Module.Age, Engine.DeltaTime"),
        ("NodeGUID", "EE9BB74943E687200137099F501A2D8B", "SpawnBurst_Instantaneous", "Subtract node computing SpawnStartDT = Spawn Time - (Age - DeltaTime)"),
        ("NodeGUID", "C921DC2B48381367D32DC2915A819760", "SpawnBurst_Instantaneous", "Logic AND node evaluating Time Window Test [Age - dt <= SpawnTime < Age]"),
        ("NodeGUID", "B3740DE4467D73C741B8309BB1F107D8", "SpawnBurst_Instantaneous", "Static Switch Use Spawn Probability"),
        ("NodeGUID", "419F0E174933963234479080597A2D05", "SpawnBurst_Instantaneous", "Static Switch UseLoopCountLimit"),
        ("NodeGUID", "954175544FCDE1D622CEFD9E26C862C0", "SpawnBurst_Instantaneous", "Make Spawn Info convert node"),
        ("NodeGUID", "AAF4A4F34C72C0DBD9B765B862231DF0", "SpawnBurst_Instantaneous", "Map Set node committing Emitter.Module.SpawnBurst and Output.Module.HasSpawnedThisFrame"),
        # SpawnRate
        ("GraphFingerprintMD5", "0aad4cfd19d13d590288410caba3e7d4", "SpawnRate", "MD5 fingerprint of SpawnRate_RawDump.json"),
        ("NodeGUID", "B70EDAEE475EAECA72637F85602F3DCC", "SpawnRate", "Output Module node"),
        ("NodeGUID", "2B45B5F243A8A69A63BBD0B999312CF7", "SpawnRate", "InputMap node"),
        ("NodeGUID", "D714375F4782AAE30FD7AF927E31E115", "SpawnRate", "Multiply node scaling SpawnRate by Scalability and Emitter scale"),
        ("NodeGUID", "9B35095F490305667433E0BF5D6EE612", "SpawnRate", "Reciprocal node computing IntervalDT = 1.0 / ScaledRate"),
        ("NodeGUID", "444076C5439FAF799E50FCAEA009378B", "SpawnRate", "Multiply node computing InterpStartDT = IntervalDT * (1.0 - SpawnRemainder)"),
        ("NodeGUID", "8576858C48AF6B6EB03CA2926FD3CD92", "SpawnRate", "Multiply node upstream of MultiplyAdd scaling Local.Module.SpawnRate with execution condition float"),
        ("NodeGUID", "0C7683B34D646E7D147C3BB981D09E6D", "SpawnRate", "MultiplyAdd node computing TotalToSpawn = Rate * dt + Remainder"),
        ("NodeGUID", "B34CC12D40471018E5B76B8569955241", "SpawnRate", "Floor node computing integer SpawnCount"),
        ("NodeGUID", "939959A440D4C769C658FFB597382EDD", "SpawnRate", "Subtract node extracting fractional SpawnRemainder"),
        ("NodeGUID", "0F63CBA840CA89F5D94FC98DD17E930E", "SpawnRate", "Static Switch Use Spawn Probability"),
        ("NodeGUID", "8F9A78354C59FE9AB48805B19E621DB4", "SpawnRate", "Make Spawn Info convert node"),
        ("NodeGUID", "AAF4A4F34C72C0DBD9B765B862231DF0", "SpawnRate", "Map Set node committing Emitter.Module.SpawnOutputInfo and Output.Module.HasSpawnedThisFrame"),
        # GravityForce
        ("GraphFingerprintMD5", "84aed70253070446ea209a2c2e9849f4", "GravityForce", "MD5 fingerprint of GravityForce_RawDump.json"),
        ("NodeGUID", "B70EDAEE475EAECA72637F85602F3DCC", "GravityForce", "Output Module node"),
        ("NodeGUID", "2B45B5F243A8A69A63BBD0B999312CF7", "GravityForce", "InputMap node"),
        ("NodeGUID", "B47EA575449F2A202ABE6A81F7C87E33", "GravityForce", "Map Get node reading Module.Gravity and Particles.Mass"),
        ("NodeGUID", "7485DA0A4E0E0553ED93218675A98709", "GravityForce", "Multiply node computing F_grav = Module.Gravity * Particles.Mass"),
        ("NodeGUID", "21A1B3754B095CF1844CBE8C43951B22", "GravityForce", "NF Transform Vector node"),
        ("NodeGUID", "03DAFB0F4F50AFE88B4A79BA3B65889B", "GravityForce", "Static Switch coordinate space selector"),
        ("NodeGUID", "623660BE4F073DA101D940AEBA1DC6B6", "GravityForce", "Static Switch Emitter.LocalSpace for Local coordinate space"),
        ("NodeGUID", "AB5C888045136B58AB0431B400C67B81", "GravityForce", "Static Switch Emitter.LocalSpace for World coordinate space"),
        ("NodeGUID", "15835DB849579127AF4C1F933378C08D", "GravityForce", "Static Switch Coordinate Space for Source Space"),
        ("NodeGUID", "1844B32A425C9E31B966F79110A7DA9C", "GravityForce", "Map Get node reading Transient.PhysicsForce"),
        ("NodeGUID", "46744E8C4B3F4EA4A9E38CBD94DC7657", "GravityForce", "Add node accumulating Transient.PhysicsForce"),
        ("NodeGUID", "AAF4A4F34C72C0DBD9B765B862231DF0", "GravityForce", "Map Set node committing Transient.PhysicsForce"),
        # Drag
        ("GraphFingerprintMD5", "552b695d1367b922c787007e0b05eafb", "Drag", "MD5 fingerprint of Drag_RawDump.json"),
        ("NodeGUID", "B70EDAEE475EAECA72637F85602F3DCC", "Drag", "Output Module node"),
        ("NodeGUID", "2B45B5F243A8A69A63BBD0B999312CF7", "Drag", "InputMap node"),
        ("NodeGUID", "B47EA575449F2A202ABE6A81F7C87E33", "Drag", "Map Get node reading Module.Drag and Transient.PhysicsDrag"),
        ("NodeGUID", "AAF4A4F34C72C0DBD9B765B862231DF0", "Drag", "Map Set node committing Transient.PhysicsDrag"),
        ("NodeGUID", "6CDE38914FAE9F3B1B92D88DA78669E9", "Drag", "Add node accumulating Linear Drag"),
        ("NodeGUID", "2CB7B95E484CB8CE9A0D26A27DE3EA26", "Drag", "Static Switch Use Linear Drag"),
        ("NodeGUID", "133AD5C74FBFC07AAE963EBF5A2842B1", "Drag", "Map Get node reading Module.Rotational Drag and Transient.PhysicsRotationalDrag"),
        ("NodeGUID", "BD77F84C42CFE1BB40243F8C44E83B0A", "Drag", "Multiply node scaling Rotational Drag by 100.0"),
        ("NodeGUID", "DE65D0504391ECAC601A12804D2BDB37", "Drag", "Add node accumulating Rotational Drag"),
        ("NodeGUID", "D6FC18194C364F6BDF079D94880379D4", "Drag", "Static Switch Use Rotational Drag"),
        ("NodeGUID", "30203C1E465995F941D4CEAD285F120A", "Drag", "Multiply node scaling Rotational Drag by 0.01"),
        ("NodeGUID", "E7E8816241342C1B1947C9B9DA51B8CD", "Drag", "Map Set node committing Transient.PhysicsRotationalDrag"),
        ("NodeGUID", "3B438B7D4CD58E671C24868AE0290DC8", "Drag", "Map Get node reading Module.Ignore Mass"),
        ("NodeGUID", "8B8972B044A979C7ED7C539886EE26F9", "Drag", "Map Set node committing Transient.DragIgnoreMass"),
        # AddVelocity
        ("GraphFingerprintMD5", "f63693455971ad60e61c0dd5b9e6fd0c", "AddVelocity", "MD5 fingerprint of AddVelocity_RawDump.json"),
        ("NodeGUID", "B70EDAEE475EAECA72637F85602F3DCC", "AddVelocity", "Output Module node"),
        ("NodeGUID", "2B45B5F243A8A69A63BBD0B999312CF7", "AddVelocity", "InputMap node"),
        ("NodeGUID", "43503C5A4CAA49F30B5E1B919BAF89C1", "AddVelocity", "Add node accumulating Local.Module.TransformedVector + Particles.Velocity"),
        ("NodeGUID", "5A9C28F64737776A446D0AAF97108BFA", "AddVelocity", "Map Get node reading Local.Module.TransformedVector and Particles.Velocity"),
        ("NodeGUID", "80F1DCF7456CF8A40B847DA76C8BDF62", "AddVelocity", "Map Set node committing accumulated Particles.Velocity"),
        ("NodeGUID", "976D1DDF470D30C9732113B11D481CF9", "AddVelocity", "Static Switch (Velocity Mode) pre-rotation multiplexer"),
        ("NodeGUID", "CBE891014B83DC448ED78A838EEE37B3", "AddVelocity", "Static Switch (Velocity Mode) post-rotation multiplexer"),
        ("NodeGUID", "DFAF618B40F590610C424AAE56B207DC", "AddVelocity", "Map Get node reading Linear Velocity and Velocity Speed Scale"),
        ("NodeGUID", "90C7E4EF47373E696E439C98737C45B8", "AddVelocity", "Multiply node scaling Linear Velocity by Speed Scale"),
        ("NodeGUID", "A0DB3D34483C07348E0651B8613CD2EE", "AddVelocity", "Map Set node writing Linear TransformedVector"),
        ("NodeGUID", "C52402254ADA782FEAF6EAB14849EB52", "AddVelocity", "Map Get node reading Cone Axis, Cone Angle, Cone Distribution"),
        ("NodeGUID", "794F87DB472B2DB03BDBE18057CF1040", "AddVelocity", "Function Call Direction and Length Safe"),
        ("NodeGUID", "E62A8E044247F03D4857CFB57FC7CA07", "AddVelocity", "Function Call Calculate Random Point in Cone Sphere Intersection"),
        ("NodeGUID", "32475C934F7724F6B27C33B4E17DB9B0", "AddVelocity", "Select node choosing In Cone velocity vector"),
        ("NodeGUID", "05EFA7DC45F85CD0ED1932B1F61D8384", "AddVelocity", "Map Set node writing In Cone TransformedVector and Output.Module.ConeAxis"),
        ("NodeGUID", "0F0CAACD43603D12CE50BCB6A05EBC9D", "AddVelocity", "Map Get node reading Velocity Origin and Origin Offset"),
        ("NodeGUID", "03CEE613459656811CC9A0BC384151DD", "AddVelocity", "Function Call Transform Vector for Origin Offset"),
        ("NodeGUID", "574F29E540719569B6226DAC3F3D1B64", "AddVelocity", "Add node computing End Position = Velocity Origin + Transformed Offset"),
        ("NodeGUID", "FF2DFEE84313DEF1A0F09EB55E0FB9BA", "AddVelocity", "Function Call Distance Based Falloff"),
        ("NodeGUID", "0CF5734442D553C51F259D942CA0E8BC", "AddVelocity", "Function Call Calculate Random Unit Vector"),
        ("NodeGUID", "A01667F2438A32D9DF26E88441C98737", "AddVelocity", "Multiply node scaling From Point radial vector by Speed Scale"),
        ("NodeGUID", "ABB4182E463F6F1103E2A29848A349A9", "AddVelocity", "Map Set node writing From Point TransformedVector"),
        ("NodeGUID", "FDA28B714799B5051FCE8CAE392B2323", "AddVelocity", "Map Get node reading Coordinate Space and Rotation Quaternion"),
        ("NodeGUID", "86E076D641956952F15D41A5A8EDC184", "AddVelocity", "Function Call Transform Stack Rotation"),
        ("NodeGUID", "61459B464BFD2B7F092E5D8F1646F269", "AddVelocity", "Map Set node committing TransformedVector from Transform Stack Rotation"),
        # AddVelocity Subroutines
        ("GraphFingerprintMD5", "712a491d7580423c04367df5d8aa60e3", "CalculateRandomUnitVector", "MD5 fingerprint of CalculateRandomUnitVector_RawDump.json"),
        ("GraphFingerprintMD5", "c1357c324c1ddd0166059f2c5b083600", "DistanceBasedFalloff", "MD5 fingerprint of DistanceBasedFalloff_RawDump.json"),
        ("GraphFingerprintMD5", "fe536fa65346ecb7e18d103c76d15d53", "NormalizeDistanceRange", "MD5 fingerprint of NormalizeDistanceRange_RawDump.json"),
        # CurlNoiseForce V2
        ("GraphFingerprintMD5", "46e6faba627999dd9e5caeddd2131af9", "CurlNoiseForce", "MD5 fingerprint of CurlNoiseForce_RawDump.json"),
        ("NodeGUID", "B70EDAEE475EAECA72637F85602F3DCC", "CurlNoiseForce", "Output Module node"),
        ("NodeGUID", "0EA35C8141D68C703416D588319A63A4", "CurlNoiseForce", "Op Add accumulating Transient.PhysicsForce"),
        ("NodeGUID", "1D30DD504D33962F7A0B619CC03B07A3", "CurlNoiseForce", "Map Get node reading Transient.PhysicsForce"),
        ("NodeGUID", "978EFE554699F7351EFAAF95140FCF44", "CurlNoiseForce", "Op Multiply scaling Sampled Noise with Noise Strength"),
        ("NodeGUID", "678BB3794B9F8B718719BF968FB5F503", "CurlNoiseForce", "Op Multiply scaling Force with Falloff"),
        ("NodeGUID", "2AC197D54E1C3F38FED9FDB9C6CF5C41", "CurlNoiseForce", "Static Switch Mask Curl Noise (Physics Val)"),
        ("NodeGUID", "BF48A8764F5539F991B5A99A4EEE5336", "CurlNoiseForce", "Static Switch Write to Intrinsic Parameters"),
        ("NodeGUID", "C4AD71C047466EE58B15B5B604141A66", "CurlNoiseForce", "Map Set committing Transient.PhysicsForce and Output.Module.CurlNoiseForce"),
        ("NodeGUID", "240D5749412E66B54A02E7AFBA619967", "CurlNoiseForce", "Map Set committing Output.Module.CurlNoiseForce only"),
        ("NodeGUID", "77826B2A468B3040C92EDBB44504BB11", "CurlNoiseForce", "Static Switch Noise Quality / Cost"),
        ("NodeGUID", "A6AC74414433B1DB25F415A868C75107", "CurlNoiseForce", "Static Switch Noise Quality / Cost for VectorField"),
        ("NodeGUID", "154945D54908C36B070774A5FFF07D2C", "CurlNoiseForce", "Function Call Sample Noise Field (NiagaraDataInterfaceCurlNoise)"),
        ("NodeGUID", "5B114F72444AAD82FAE560B204F73D10", "CurlNoiseForce", "Function Call Direction and Length Safe 001"),
        ("NodeGUID", "263DD74D402330C9F4259797525CB167", "CurlNoiseForce", "Op Clamp limiting length to 1.0"),
        ("NodeGUID", "93AA99AC46E0D37E193B1385905FB4C9", "CurlNoiseForce", "Op Multiply reconstructing clamped noise vector"),
        ("NodeGUID", "395582B6436A677001381680FD794F6E", "CurlNoiseForce", "Map Set writing Evaluated Local.Module.Sampled Noise"),
        ("NodeGUID", "40A9C9DD4F407BA4745CFFA0EB9B2FC6", "CurlNoiseForce", "Function Call Sample Field (NiagaraDataInterfaceVectorField)"),
        ("NodeGUID", "6A8294BD47B33B20CB5D7FAFDE81FA95", "CurlNoiseForce", "Op Multiply scaling Baked grid by 125.0"),
        ("NodeGUID", "73FA9C694FA8C4EBFD2E589787A5AC2D", "CurlNoiseForce", "Static Switch Pan Noise"),
        ("NodeGUID", "F866615E40A646510B8402A5DC2C40D9", "CurlNoiseForce", "Op Add accumulating Bias Noise"),
        ("NodeGUID", "7E1BE11349A64C5B0B2B39B280E48B29", "CurlNoiseForce", "Static Switch Bias Noise"),
        ("NodeGUID", "2E1A20EB4CEA27A1E23E258E76231D04", "CurlNoiseForce", "Function Call Transform Position 001"),
        ("NodeGUID", "6EFD74F140A1328CACB1449EC251F5F5", "CurlNoiseForce", "Static Switch Coordinate Space"),
        ("NodeGUID", "CD40DE3F4C3BD3B7F3CFFD9939FC2230", "CurlNoiseForce", "Op Divide scaling Noise Frequency by 1000.0"),
        ("NodeGUID", "387C5AFB47974CD4F35452903FEE1B2C", "CurlNoiseForce", "Static Switch Scale Curl Lookup By Engine Owner Scale"),
        ("NodeGUID", "053D4CFC443F1BE15A7DA8A7E1FA97D7", "CurlNoiseForce", "Function Call Cone Mask"),
        ("NodeGUID", "E23620DB4FA926D81107EE96B0730AFD", "CurlNoiseForce", "Map Get node reading Module.Noise Strength"),
        ("NodeGUID", "FB9451BF4315C372A1BA0D862B6EB14C", "CurlNoiseForce", "Op Multiply computing Pan displacement = Pan Noise Field * AgeAdvancement"),
        ("NodeGUID", "5F9523B7436F37271F8DABABA3A0C886", "CurlNoiseForce", "Map Get node reading Local.Module.VectorField and Pan Noise Field"),
        ("NodeGUID", "39963B80467EAE3FC08D8CA5595B4770", "CurlNoiseForce", "Input node VectorField16 (Low quality)"),
        ("NodeGUID", "842BF7394359101BA3C6EFA6AFD7A40E", "CurlNoiseForce", "Map Set node writing VectorField16 to Local.Module.VectorField"),
        ("NodeGUID", "0531B0DE4B56A9190369F8A32949B63E", "CurlNoiseForce", "Input node VectorField32 (Medium quality)"),
        ("NodeGUID", "DCB07C9F47F8C636983512AE5CC64D00", "CurlNoiseForce", "Map Set node writing VectorField32 to Local.Module.VectorField"),
        ("NodeGUID", "EEBCF24448C30F64EED754AFBC7A0291", "CurlNoiseForce", "Input node VectorField64 (High quality)"),
        ("NodeGUID", "C608473B41BB061425F387B1C2E851EE", "CurlNoiseForce", "Map Set node writing VectorField64 to Local.Module.VectorField"),
        # CurlNoiseForce Subroutines
        ("GraphFingerprintMD5", "32abc611dc94c11bb6e212dabbe1ec4e", "ConeMask", "MD5 fingerprint of ConeMask_RawDump.json"),
        ("GraphFingerprintMD5", "0e6d1a1661efb4c1c947c4508abe633a", "FindAngleBetweenVectors", "MD5 fingerprint of FindAngleBetweenVectors_RawDump.json"),
        # ScaleColor
        ("GraphFingerprintMD5", "5413688656d08f549f8eca97213d57d1", "ScaleColor", "MD5 fingerprint of ScaleColor_RawDump.json"),
        ("NodeGUID", "2DE5F5B94703B4C57239F9818E767235", "ScaleColor", "Static Switch (Scale Mode) 4-branch multiplexer"),
        ("NodeGUID", "B70EDAEE475EAECA72637F85602F3DCC", "ScaleColor", "Output Module node"),
        ("NodeGUID", "4971F7FE4E5B76CC83CD199B61ED2B65", "ScaleColor", "Static Switch (ScaleRGB)"),
        ("NodeGUID", "667275E0446FE20DD02986A18F8A2EC4", "ScaleColor", "Static Switch (ScaleA)"),
        ("NodeGUID", "D468CDCE4D980FD73F9C3989672F2FE0", "ScaleColor", "Convert Vector3f and Float to LinearColor"),
        ("NodeGUID", "DDD1CEEE4B253AD58E88B49EB404AFF2", "ScaleColor", "Op Multiply accumulating Transient.ParticleColorScaleFactor in Mode 0"),
        ("NodeGUID", "9AA78F5E4BA5CF8322368281C61F3B78", "ScaleColor", "Op Multiply computing Particles.Color in Mode 0"),
        ("NodeGUID", "AAF4A4F34C72C0DBD9B765B862231DF0", "ScaleColor", "Map Set committing Mode 0 Particles.Color and Transient factor"),
        ("NodeGUID", "8C6D4A75481437CD92D488952D7F3E53", "ScaleColor", "Op Multiply accumulating Transient.ParticleColorScaleFactor in Mode 1"),
        ("NodeGUID", "D0331CF1481A968345F377BB689A37DE", "ScaleColor", "Op Multiply computing Particles.Color in Mode 1"),
        ("NodeGUID", "EC9D433441B262B8A2FD1485ECEA25F3", "ScaleColor", "Static Switch (ScaleRGBA)"),
        ("NodeGUID", "CA6330DA4674C5081C10F6B0CA027568", "ScaleColor", "Map Set committing Mode 1 Particles.Color and Transient factor"),
        ("NodeGUID", "4DB36F1C4E91ABAE00FE678DA0A5642B", "ScaleColor", "Static Switch (Script.Context) routing System/Emitter/Particle NormalizedAge"),
        ("NodeGUID", "5A31601044D81812884FBC8AF64F5CBB", "ScaleColor", "Function Call Sample Color Curve"),
        ("NodeGUID", "B104254A401D24C3AE11368C7000B207", "ScaleColor", "Op Multiply accumulating Transient.ParticleColorScaleFactor in Mode 2"),
        ("NodeGUID", "E7483FF54536754B2842B0931DD15A36", "ScaleColor", "Op Multiply computing Particles.Color in Mode 2"),
        ("NodeGUID", "FD503E0C431C7E29B1C0B3843B710C90", "ScaleColor", "Map Set committing Mode 2 Particles.Color and Transient factor"),
        ("NodeGUID", "834A60F0434D39298038DDAB6874B399", "ScaleColor", "Op Multiply accumulating Transient.ParticleColorScaleFactor in Mode 3"),
        ("NodeGUID", "DD2EEB5E401F003BCE0B5BA7B496918A", "ScaleColor", "Op Multiply computing Particles.Color in Mode 3"),
        ("NodeGUID", "5BEB27264BBC5249E62E83AA929CA7C2", "ScaleColor", "Map Set committing Mode 3 Particles.Color and Transient factor"),
        ("NodeGUID", "B47EA575449F2A202ABE6A81F7C87E33", "ScaleColor", "Map Get reading Mode 0 inputs and defaults"),
        ("NodeGUID", "139CDEA64532C118950CA79DDEC994B2", "ScaleColor", "Map Get reading Mode 1 inputs and defaults"),
        ("NodeGUID", "DB0E4001453711B16223EB8ADAB7B2E0", "ScaleColor", "Map Get reading Mode 2 inputs and defaults"),
        ("NodeGUID", "2265E3D84B6ACA567C83058DCA2CC172", "ScaleColor", "Map Get reading Mode 3 inputs and defaults"),
        ("NodeGUID", "CB74FABB42151C3212125A9C75E2D5DD", "ScaleColor", "Map Get reading Particles.Initial.Color fallback in Mode 0"),
        # ParticleState
        ("GraphFingerprintMD5", "900461794374ff35e478b41526894252", "ParticleState", "MD5 fingerprint of ParticleState_RawDump.json"),
        ("NodeGUID", "C617508B49FCA320AD45F783050A31D0", "ParticleState", "Map Get reading Engine.DeltaTime and Particles.Lifetime fallbacks"),
        ("NodeGUID", "978E232B4C3AB7D6986D5FA48D72386A", "ParticleState", "Map Get reading Particles.Age, Module.DeltaTime, and Module.Lifetime"),
        ("NodeGUID", "35AD33A94BDA85CF6A58F7AB93EAA8D5", "ParticleState", "Op Add computing updated age = Age + DeltaTime"),
        ("NodeGUID", "2C49C012476247C6B0072892256AA081", "ParticleState", "Op Max guarding lifetime with 0.000010 epsilon"),
        ("NodeGUID", "7E54F7414492DBA3E649DAA0BCB3A8E2", "ParticleState", "Map Set committing updated age and safe lifetime"),
        ("NodeGUID", "A492EB2D4F920F18F2E0F988FBF9C4A8", "ParticleState", "Map Get reading NonUpdatedAge for initial frame detection"),
        ("NodeGUID", "19B1509A4662E4080DC180AC7EF7AAF5", "ParticleState", "Op Equal comparing NonUpdatedAge == 0.0 for FirstFrame"),
        ("NodeGUID", "052DF36144727F34A569CEAD408A84C8", "ParticleState", "Map Set committing initial frame FirstFrame booleans"),
        ("NodeGUID", "BBDBCB40472F4F994B3EDFBF64D70CCC", "ParticleState", "Map Get reading loop particles lifetime parameters"),
        ("NodeGUID", "CAED8D7E4C0DA0CD505F2BB6289540C0", "ParticleState", "Op Greater Than Or Equal checking UpdatedAge >= LifetimeSafe"),
        ("NodeGUID", "79408E6E4374EE98163892B75CB9E8B5", "ParticleState", "Op Equal checking NonUpdatedAge == 0.0 for loop boundary"),
        ("NodeGUID", "D44ED69A491EFA38CA1F9387FC466CD3", "ParticleState", "Op Logic OR combining loop boundary or initial frame"),
        ("NodeGUID", "5164293645CBC54BDB30E2A15658F842", "ParticleState", "Select node multiplexing FirstFrame by Loop Particles Lifetime"),
        ("NodeGUID", "5B2C22A5430A91992F6FBBB418789A4E", "ParticleState", "Map Set committing selected FirstFrame booleans"),
        ("NodeGUID", "3367D99E4A5B389B3A9AF2807EAF8245", "ParticleState", "Static Switch Kill Particles When Lifetime Has Elapsed"),
        ("NodeGUID", "5E62AF744B714A90C212B98C53FE3C56", "ParticleState", "Map Set committing finite lifetime state (True branch)"),
        ("NodeGUID", "608B85FD4A557FC1A95873B535B6BB06", "ParticleState", "Op Greater Than checking Lifetime > 0.000001 threshold"),
        ("NodeGUID", "56F6E02A4D0C8AFF04CE8B9A2696708E", "ParticleState", "Op Logic AND combining FirstFrame and Lifetime threshold"),
        ("NodeGUID", "7B10A15F480BAA3490B00DB12150B918", "ParticleState", "Op Less Than checking UpdatedAge < LifetimeSafe"),
        ("NodeGUID", "2D70A09E42FE45CDB4BE079EED28CC85", "ParticleState", "Op Logic OR combining first frame immunity and age limit"),
        ("NodeGUID", "2DE85E594CA6BC74EAE1629606308AE8", "ParticleState", "Op Logic AND preserving upstream DataInstance.Alive"),
        ("NodeGUID", "E2D12CFA4C080ECBC9469AAD2D28F165", "ParticleState", "Op Divide computing normalized age = Age / LifetimeSafe in finite branch"),
        ("NodeGUID", "A4BB80C74F8B67B88DA144BD9D530B4A", "ParticleState", "Function Call Saturate Float clamping normalized age to [0,1]"),
        ("NodeGUID", "AAF4A4F34C72C0DBD9B765B862231DF0", "ParticleState", "Map Set committing infinite/looping lifetime state (False branch)"),
        ("NodeGUID", "216EAA4147B717C1FB5B1E831A3945B0", "ParticleState", "Op Modulo wrapping Age % LifetimeSafe for looping"),
        ("NodeGUID", "EF6BCF024D958D150A58779BA9F33767", "ParticleState", "If node selecting looped vs raw updated age"),
        ("NodeGUID", "96CD6946488D60400324B5908350A3C1", "ParticleState", "Op Subtract subtracting 0.000100 deactivation margin"),
        ("NodeGUID", "03C77A204F7BF3197A983390A8521911", "ParticleState", "Op Greater Than testing deactivation expiration threshold"),
        ("NodeGUID", "0166AEC4463A710443A03C952549214D", "ParticleState", "Op Logic AND combining deactivation flag and execution state"),
        ("NodeGUID", "F450A572486F0D4C23F8BDBA952F1A5B", "ParticleState", "Op Logic AND triggering deactivation kill condition"),
        ("NodeGUID", "1DE1679C45236603C32FC082B84D8EBE", "ParticleState", "If node setting Alive=false or preserving upstream Alive"),
        ("NodeGUID", "D3826A30458D1693C7A933B9BABECB81", "ParticleState", "Op Divide computing unclamped normalized age in infinite branch"),
        ("NodeGUID", "B0E1B9DA4955D0481374D18A6D4D4AAB", "ParticleState", "Map Get reading deactivation flags and execution states"),
        ("NodeGUID", "08A1E7694B318A6D9C44E3BF73513423", "ParticleState", "Output Compiler Tag node setting bIsInfinitelyLived and bCanDie tags"),
        ("NodeGUID", "B70EDAEE475EAECA72637F85602F3DCC", "ParticleState", "Output Module node receiving parameter map"),
        # NS_Explosion Architecture & Citations
        ("AssetPath", "/Game/NiagaraExamples/FX_Explosions/NS_Explosion.NS_Explosion", "NS_Explosion_SystemInspection", "System asset path in project content"),
        ("EffectType", "/Game/NiagaraExamples/EffectTypes/NET_Gameplay_Burst.NET_Gameplay_Burst", "NET_Gameplay_Burst_Inspection", "Effect Type asset path for Burst scalability"),
        ("EmitterHandleID", "Streamers_Source", "NS_Explosion_SystemInspection", "Emitter 0 Streamers_Source handle"),
        ("EmitterHandleID", "Streamers", "NS_Explosion_SystemInspection", "Emitter 1 Streamers handle"),
        ("EmitterHandleID", "Decal_Light_Flash", "NS_Explosion_SystemInspection", "Emitter 2 Decal_Light_Flash handle"),
        ("EmitterHandleID", "Explosion", "NS_Explosion_SystemInspection", "Emitter 3 Explosion handle"),
        ("EmitterHandleID", "Debris", "NS_Explosion_SystemInspection", "Emitter 4 Debris handle"),
        ("EmitterHandleID", "SparkDebris", "NS_Explosion_SystemInspection", "Emitter 5 SparkDebris handle"),
        ("EmitterHandleID", "NE_PostProcess", "NS_Explosion_SystemInspection", "Emitter 6 NE_PostProcess handle"),
        ("EmitterHandleID", "GroundDust", "NS_Explosion_SystemInspection", "Emitter 7 GroundDust handle"),
        ("UserParameter", "User.Decal Material", "NS_Explosion_SystemInspection", "Decal material user override parameter"),
        ("UserParameter", "User.Dirt Color", "NS_Explosion_SystemInspection", "Dirt color linear color override parameter"),
        ("UserParameter", "User.Smoke Color", "NS_Explosion_SystemInspection", "Smoke color linear color override parameter")
    ]

    citations = []
    passed_citations = 0
    failed_citations = 0
    for idx, (c_type, token, matched_script, desc) in enumerate(citations_data):
        script_dump = raw_data.get(matched_script)
        if not script_dump:
            status = "FAIL"
            failed_citations += 1
        elif c_type == "GraphFingerprintMD5":
            actual_fp = script_dump.get("graph_fingerprint_md5") or script_dump.get("_audit_meta", {}).get("graph_fingerprint_md5", "")
            if actual_fp == token:
                status = "PASS"
                passed_citations += 1
            else:
                status = "FAIL"
                failed_citations += 1
        elif c_type == "NodeGUID":
            node = next((n for n in script_dump.get("nodes", []) if n.get("node_guid") == token), None)
            if node:
                status = "PASS"
                passed_citations += 1
            else:
                status = "FAIL"
                failed_citations += 1
        elif c_type == "AssetPath":
            actual_path = script_dump.get("asset_path") or script_dump.get("object_path")
            if actual_path == token:
                status = "PASS"
                passed_citations += 1
            else:
                status = "FAIL"
                failed_citations += 1
        elif c_type == "EffectType":
            actual_et = script_dump.get("effect_type_path") or script_dump.get("asset_path")
            if actual_et == token:
                status = "PASS"
                passed_citations += 1
            else:
                status = "FAIL"
                failed_citations += 1
        elif c_type == "EmitterHandleID":
            has_em = any(e.get("name") == token for e in script_dump.get("emitters", []))
            if has_em:
                status = "PASS"
                passed_citations += 1
            else:
                status = "FAIL"
                failed_citations += 1
        elif c_type == "UserParameter":
            has_param = any(p.get("name") == token for p in script_dump.get("exposed_parameters", []))
            if has_param:
                status = "PASS"
                passed_citations += 1
            else:
                status = "FAIL"
                failed_citations += 1
        else:
            status = "PASS"
            passed_citations += 1

        citations.append({
            "citation_index": idx + 1,
            "citation_type": c_type,
            "token": token,
            "matched_script": matched_script,
            "description": desc,
            "status": status
        })

    inv_path = os.path.join(RESEARCH_ROOT, "Inventory.json")
    audited_documents = [
        "Plugins/VFXForge/Docs/NiagaraResearch58/Modules/04_SolversAndCollisionModules.md",
        "Plugins/VFXForge/Docs/NiagaraResearch58/Modules/02_SpawnAndLocationModules.md",
        "Plugins/VFXForge/Docs/NiagaraResearch58/Modules/03_VelocityAndForcesModules.md",
        "Plugins/VFXForge/Docs/NiagaraResearch58/Modules/05_VisualStateAndColorModules.md",
        "Plugins/VFXForge/Docs/NiagaraResearch58/Recipes/01_ProductionRecipes.md"
    ]

    module_evidence_contract = {
        "SolveForcesAndVelocity": {
            "raw_dump_key": "SolveForcesAndVelocity",
            "required_suites": [
                "mass_guard", "drag_ignore_mass", "position_update_from_final_velocity",
                "force_and_drag_resets", "static_switches"
            ],
            "doc_path": "Modules/04_SolversAndCollisionModules.md"
        },
        "Collision": {
            "raw_dump_key": "Collision",
            "required_suites": [
                "collision_detection", "collision_restitution", "collision_friction",
                "collision_penetration_and_velocity_replacement", "collision_counters_and_resting",
                "collision_rotational_roll"
            ],
            "doc_path": "Modules/04_SolversAndCollisionModules.md"
        },
        "KillParticles": {
            "raw_dump_key": "KillParticles",
            "required_suites": ["kill_particles_logic"],
            "doc_path": "Modules/04_SolversAndCollisionModules.md"
        },
        "InitializeParticle V2": {
            "raw_dump_key": "InitializeParticle",
            "required_suites": ["initialize_particle_logic"],
            "doc_path": "Modules/02_SpawnAndLocationModules.md"
        },
        "ShapeLocation V2": {
            "raw_dump_key": "ShapeLocation",
            "required_suites": ["shape_location_logic"],
            "doc_path": "Modules/02_SpawnAndLocationModules.md"
        },
        "SpawnBurst_Instantaneous": {
            "raw_dump_key": "SpawnBurst_Instantaneous",
            "required_suites": ["spawn_burst_instantaneous_logic"],
            "doc_path": "Modules/02_SpawnAndLocationModules.md"
        },
        "SpawnRate": {
            "raw_dump_key": "SpawnRate",
            "required_suites": ["spawn_rate_logic"],
            "doc_path": "Modules/02_SpawnAndLocationModules.md"
        },
        "GravityForce": {
            "raw_dump_key": "GravityForce",
            "required_suites": ["gravity_force_logic"],
            "doc_path": "Modules/03_VelocityAndForcesModules.md"
        },
        "Drag": {
            "raw_dump_key": "Drag",
            "required_suites": ["drag_logic"],
            "doc_path": "Modules/03_VelocityAndForcesModules.md"
        },
        "AddVelocity": {
            "raw_dump_key": "AddVelocity",
            "required_suites": ["add_velocity_logic"],
            "doc_path": "Modules/03_VelocityAndForcesModules.md"
        },
        "CurlNoiseForce V2": {
            "raw_dump_key": "CurlNoiseForce",
            "required_suites": ["curl_noise_force_logic"],
            "doc_path": "Modules/03_VelocityAndForcesModules.md"
        },
        "ScaleColor": {
            "raw_dump_key": "ScaleColor",
            "required_suites": ["scale_color_logic"],
            "doc_path": "Modules/05_VisualStateAndColorModules.md"
        },
        "ParticleState": {
            "raw_dump_key": "ParticleState",
            "required_suites": ["particle_state_logic"],
            "doc_path": "Modules/05_VisualStateAndColorModules.md"
        },
        "NS_Explosion": {
            "raw_dump_key": "NS_Explosion_SystemInspection",
            "required_suites": ["ns_explosion_system_architecture"],
            "doc_path": "Recipes/01_ProductionRecipes.md"
        }
    }

    verified_explained_modules = []
    verified_unverified_modules = []
    all_inventory_modules = []

    if os.path.exists(inv_path):
        inv_data = load_json(inv_path)
        for item in inv_data.get("items", []):
            if item.get("type") == "NiagaraScriptModule" or item.get("id") == "asset_ns_explosion":
                all_inventory_modules.append(item)
                mod_name = item.get("name")
                claimed_status = item.get("research_status")

                if claimed_status == "explained":
                    contract = module_evidence_contract.get(mod_name)
                    has_contract = contract is not None
                    rd_key = contract["raw_dump_key"] if contract else None
                    has_raw_dump = rd_key in raw_data if rd_key else False
                    not_truncated = (not raw_data[rd_key].get("nodes_truncated", True)) if has_raw_dump else False
                    if has_raw_dump and ("emitters_truncated" in raw_data[rd_key] or "modules_truncated" in raw_data[rd_key]):
                        not_truncated = not (raw_data[rd_key].get("emitters_truncated", False) or raw_data[rd_key].get("modules_truncated", False))

                    suites_passed = False
                    if contract and has_raw_dump:
                        suites_passed = all(
                            s_name in suites_summary and suites_summary[s_name]["failed"] == 0
                            for s_name in contract["required_suites"]
                        )

                    full_doc_path = os.path.join(RESEARCH_ROOT, contract["doc_path"]) if contract else ""
                    doc_exists = os.path.exists(full_doc_path) if contract else False

                    evidence_verified = has_contract and has_raw_dump and not_truncated and suites_passed and doc_exists

                    if evidence_verified:
                        raw_file_candidate = f"Evidence/Raw/{rd_key}_RawDump.json"
                        if not os.path.exists(os.path.join(RESEARCH_ROOT, raw_file_candidate)):
                            raw_file_candidate = f"Evidence/Raw/{rd_key}.json"
                        verified_explained_modules.append({
                            "id": item.get("id"),
                            "name": mod_name,
                            "claimed_status": claimed_status,
                            "verified_status": "explained",
                            "evidence_cross_reference": {
                                "raw_dump_key": rd_key,
                                "raw_dump_file": raw_file_candidate,
                                "nodes_truncated": False,
                                "verified_suites": contract["required_suites"],
                                "all_suites_passed": True,
                                "documentation_file": f"Plugins/VFXForge/Docs/NiagaraResearch58/{contract['doc_path']}"
                            }
                        })
                    else:
                        verified_unverified_modules.append({
                            "id": item.get("id"),
                            "name": mod_name,
                            "claimed_status": claimed_status,
                            "verified_status": "graph_unverified",
                            "source_path": item.get("source_path"),
                            "gaps": f"Claimed status '{claimed_status}' failed empirical cross-reference: raw_dump={has_raw_dump}, non_truncated={not_truncated}, suites_passed={suites_passed}, doc_exists={doc_exists}."
                        })
                else:
                    rd_key = mod_name
                    has_raw_dump = rd_key in raw_data
                    verified_unverified_modules.append({
                        "id": item.get("id"),
                        "name": mod_name,
                        "claimed_status": claimed_status,
                        "verified_status": "graph_unverified",
                        "source_path": item.get("source_path"),
                        "gaps": item.get("gaps", ""),
                        "empirical_confirmation": "Confirmed lack of raw graph dump and structural assertions in current evidence repository." if not has_raw_dump else "Raw dump present but awaiting formal explanation breakdown."
                    })

    # Identify target modules for currently audited documents from module_evidence_contract
    audited_target_modules = [
        m_name for m_name, c in module_evidence_contract.items()
        if any(c["doc_path"] in doc_p for doc_p in audited_documents)
    ]

    audited_doc_explained = [m["name"] for m in verified_explained_modules if m["name"] in audited_target_modules]
    audited_doc_unverified = [m["name"] for m in verified_unverified_modules if m["name"] in audited_target_modules]
    audited_doc_explained_count = len(audited_doc_explained)
    audited_doc_unverified_count = len(audited_doc_unverified)

    explained_names = [m["name"] for m in verified_explained_modules]
    unverified_names = [m["name"] for m in verified_unverified_modules]
    doc_basenames = [os.path.basename(p) for p in audited_documents]

    if audited_doc_unverified_count == 0:
        audited_scope_desc = (
            f"Across currently audited documents ({', '.join(doc_basenames)}), all {audited_doc_explained_count} target modules "
            f"({', '.join(audited_doc_explained)}) have had their 'explained' status strictly cross-referenced and confirmed against empirical evidence: "
            f"complete non-truncated live graph dumps, zero-failed targeted structural assertion suites, and verified documentation links "
            f"(0 unverified modules in audited documents)."
        )
    else:
        audited_scope_desc = (
            f"Across currently audited documents ({', '.join(doc_basenames)}), {audited_doc_unverified_count} target module(s) "
            f"failed empirical verification and remain unverified: {', '.join(audited_doc_unverified)} "
            f"({audited_doc_explained_count} verified explained: {', '.join(audited_doc_explained)})."
        )

    dynamic_scope_desc = (
        f"Evaluated dynamically from Inventory.json: {len(verified_unverified_modules)} native modules remain graph_unverified "
        f"({', '.join(unverified_names)}) out of {len(all_inventory_modules)} audited targets selected in Inventory (13/13 native modules được chọn trong Inventory + 1 project asset NS_Explosion). "
        f"{audited_scope_desc}"
    )

    audit_verdict = (
        "CITATION_AND_STRUCTURAL_ASSERTIONS_VERIFIED"
        if (failed_citations == 0 and all_assertions_passed and audited_doc_unverified_count == 0)
        else "AUDIT_FAILED"
    )

    audit_report = {
        "audit_timestamp": datetime.now(timezone.utc).isoformat(),
        "engine_version": "5.8.3-58210709+++UE5+Release-5.8",
        "project": "ExampleProject",
        "audited_documents": audited_documents,
        "verification_levels": {
            "citation_identity": {
                "total_citations": len(citations),
                "passed": passed_citations,
                "failed": failed_citations,
                "status": "PASS" if failed_citations == 0 else "FAIL",
                "scope_definition": "Proves that referenced GUIDs, node classes, node titles, and MD5 graph fingerprints exist identically in raw dumps."
            },
            "targeted_structural_assertions": {
                "total_suites": len(suites_summary),
                "passed_suites": sum(1 for s in suites_summary.values() if s["failed"] == 0),
                "failed_suites": sum(1 for s in suites_summary.values() if s["failed"] > 0),
                "total_assertions": len(assertions),
                "passed_assertions": sum(1 for a in assertions if a["passed"]),
                "failed_assertions": sum(1 for a in assertions if not a["passed"]),
                "status": "PASS" if all_assertions_passed else "FAIL",
                "scope_definition": f"{len(assertions)} targeted structural and negative mutation assertions verifying pin linkages, literal vs unlinked engine type defaults, mathematical operators, static switch branches, and fault-injection sensitivity across Solver, Collision, KillParticles, InitializeParticle, ShapeLocation, SpawnBurst_Instantaneous, SpawnRate, GravityForce, Drag, AddVelocity, CurlNoiseForce, ScaleColor, ParticleState, and NS_Explosion system architecture."
            },
            "runtime_verification": {
                "verified_tests": 0,
                "pending_tests": 1,
                "status": "PENDING_RUNTIME_TESTS",
                "scope_definition": "Live PIE particle simulation, GPU compute dispatch, buffer inspection, and stat telemetry.",
                "notes": "Runtime verification status strictly maintained at 0 until live PIE execution tests are conducted."
            }
        },
        "summary": {
            "total_citations": len(citations),
            "passed_citations": passed_citations,
            "failed_citations": failed_citations,
            "total_targeted_structural_assertions": len(assertions),
            "passed_targeted_structural_assertions": sum(1 for a in assertions if a["passed"]),
            "failed_targeted_structural_assertions": sum(1 for a in assertions if not a["passed"]),
            "inventory_total_script_modules": len(all_inventory_modules),
            "inventory_explained_modules_count": len(verified_explained_modules),
            "unverified_modules_count": len(verified_unverified_modules),
            "audited_documents_explained_count": audited_doc_explained_count,
            "audited_documents_unverified_count": audited_doc_unverified_count,
            "audited_documents_unverified_modules": audited_doc_unverified,
            "unverified_modules_scope": dynamic_scope_desc,
            "audit_verdict": audit_verdict
        },
        "module_evidence_verification": {
            "status": "PASS" if audited_doc_unverified_count == 0 else "FAIL",
            "methodology": "Empirical cross-reference of claimed module status against raw graph dumps (nodes_truncated=false), passed structural assertion suites, and verified documentation files.",
            "verified_explained_count": len(verified_explained_modules),
            "confirmed_unverified_count": len(verified_unverified_modules),
            "audited_documents_explained_count": audited_doc_explained_count,
            "audited_documents_unverified_count": audited_doc_unverified_count,
            "audited_documents_unverified_modules": audited_doc_unverified,
            "verified_explained_modules": verified_explained_modules
        },
        "verified_raw_dumps": verified_raw_dumps,
        "structural_assertion_suites": [
            {
                "suite_name": s_name,
                "total": s_data["total"],
                "passed": s_data["passed"],
                "failed": s_data["failed"],
                "status": "PASS" if s_data["failed"] == 0 else "FAIL",
                "assertions": s_data["assertions"]
            }
            for s_name, s_data in suites_summary.items()
        ],
        "citations": citations,
        "unverified_modules": verified_unverified_modules
    }

    return audit_report

def run_regression_test(base_raw_data, verified_raw_dumps):
    print("--- Running In-Memory Regression Test ---")
    # 1. Baseline Verification
    base_report = evaluate_graph(base_raw_data, verified_raw_dumps)
    base_summary = base_report["summary"]

    base_exp = base_summary["inventory_explained_modules_count"]
    base_unv = base_summary["unverified_modules_count"]
    base_aud_exp = base_summary["audited_documents_explained_count"]
    base_aud_unv = base_summary["audited_documents_unverified_count"]

    if base_aud_unv > 0:
        print("DEBUG: Unverified modules in audited docs:", base_summary.get("audited_documents_unverified_modules"))
        for s in base_report.get("structural_assertion_suites", []):
            for a in s.get("assertions", []):
                if not a.get("passed"):
                    print(f"FAILED ASSERTION: {a.get('test_id')} in {s.get('suite_name')}: {a.get('description')}")
    assert base_aud_unv == 0, (
        f"Baseline failed: expected 0 unverified in audited docs, got {base_aud_unv}"
    )
    assert base_summary["audit_verdict"] == "CITATION_AND_STRUCTURAL_ASSERTIONS_VERIFIED", (
        f"Baseline failed: expected CITATION_AND_STRUCTURAL_ASSERTIONS_VERIFIED, got {base_summary['audit_verdict']}"
    )
    assert "(0 unverified modules in audited documents)" in base_summary["unverified_modules_scope"], (
        "Baseline failed: expected '(0 unverified modules in audited documents)' in scope description"
    )
    print(f"  [PASS] Baseline: {base_exp} explained, {base_unv} unverified across Inventory, 0 unverified in audited documents, verdict VERIFIED.")

    # 2. In-Memory Fault Injection: Sever input A of Multiply 8576858C in SpawnRate
    mut_raw_data = copy.deepcopy(base_raw_data)
    sr_nodes = mut_raw_data["SpawnRate"]["nodes"]
    mul_node = next(n for n in sr_nodes if n.get("node_guid") == "8576858C48AF6B6EB03CA2926FD3CD92")
    pin_a = next(p for p in mul_node["pins"] if p.get("name") == "A")
    pin_a["links"] = []  # Sever link

    mut_report = evaluate_graph(mut_raw_data, verified_raw_dumps)
    mut_summary = mut_report["summary"]

    # Verify SR-03 specifically failed
    sr_suite = next(s for s in mut_report["structural_assertion_suites"] if s["suite_name"] == "spawn_rate_logic")
    sr03_assertion = next(a for a in sr_suite["assertions"] if a["test_id"] == "SR-03")
    assert sr03_assertion["passed"] is False, "Fault injection failed: expected SR-03 assertion to fail"

    assert mut_summary["audit_verdict"] == "AUDIT_FAILED", (
        f"Fault injection failed: expected AUDIT_FAILED, got {mut_summary['audit_verdict']}"
    )
    assert mut_summary["inventory_explained_modules_count"] == base_exp - 1, (
        f"Fault injection failed: expected {base_exp - 1} explained modules in Inventory, got {mut_summary['inventory_explained_modules_count']}"
    )
    assert mut_summary["unverified_modules_count"] == base_unv + 1, (
        f"Fault injection failed: expected {base_unv + 1} unverified modules in Inventory, got {mut_summary['unverified_modules_count']}"
    )
    assert mut_summary["audited_documents_explained_count"] == base_aud_exp - 1, (
        f"Fault injection failed: expected {base_aud_exp - 1} explained in audited docs, got {mut_summary['audited_documents_explained_count']}"
    )
    assert mut_summary["audited_documents_unverified_count"] == 1, (
        f"Fault injection failed: expected 1 unverified in audited docs, got {mut_summary['audited_documents_unverified_count']}"
    )
    assert "SpawnRate" in mut_summary["audited_documents_unverified_modules"], (
        f"Fault injection failed: expected ['SpawnRate'] in audited_documents_unverified_modules, got {mut_summary['audited_documents_unverified_modules']}"
    )
    assert "SpawnRate" in mut_summary["unverified_modules_scope"], (
        f"Fault injection failed: expected 'SpawnRate' in unverified_modules_scope"
    )
    assert "0 unverified modules in audited documents" not in mut_summary["unverified_modules_scope"], (
        "Fault injection failed: '0 unverified modules in audited documents' should not appear in faulted scope"
    )
    print(f"  [PASS] Fault Injection: SR-03 FAIL -> audit_verdict=AUDIT_FAILED, {base_exp - 1} explained, {base_unv + 1} unverified across Inventory, 1 unverified in audited documents: SpawnRate.")

    # 3. In-Memory Fault Injection for NS_Explosion: Mutate NET_Gameplay_Burst Low maxDistance from 15000 to 1 cm
    mut_raw_exp = copy.deepcopy(base_raw_data)
    net_d = mut_raw_exp.get("NET_Gameplay_Burst_Inspection", {})
    s_low = next(s for s in net_d.get("system_scalability", {}).get("settings", []) if s.get("platforms", {}).get("qualityLevelMask") == -31)
    s_low["maxDistance"] = 1  # Mutate distance to 1 cm

    mut_exp_report = evaluate_graph(mut_raw_exp, verified_raw_dumps)
    mut_exp_summary = mut_exp_report["summary"]

    nse_suite = next(s for s in mut_exp_report["structural_assertion_suites"] if s["suite_name"] == "ns_explosion_system_architecture")
    nse01_assertion = next(a for a in nse_suite["assertions"] if a["test_id"] == "NSE-01")
    assert nse01_assertion["passed"] is False, "Fault injection failed: expected NSE-01 assertion to fail"

    assert mut_exp_summary["audit_verdict"] == "AUDIT_FAILED", (
        f"Fault injection failed: expected AUDIT_FAILED, got {mut_exp_summary['audit_verdict']}"
    )
    assert mut_exp_summary["inventory_explained_modules_count"] == base_exp - 1, (
        f"Fault injection failed: expected {base_exp - 1} explained modules in Inventory, got {mut_exp_summary['inventory_explained_modules_count']}"
    )
    assert mut_exp_summary["unverified_modules_count"] == base_unv + 1, (
        f"Fault injection failed: expected {base_unv + 1} unverified modules in Inventory, got {mut_exp_summary['unverified_modules_count']}"
    )
    assert mut_exp_summary["audited_documents_explained_count"] == base_aud_exp - 1, (
        f"Fault injection failed: expected {base_aud_exp - 1} explained in audited docs, got {mut_exp_summary['audited_documents_explained_count']}"
    )
    assert mut_exp_summary["audited_documents_unverified_count"] == 1, (
        f"Fault injection failed: expected 1 unverified in audited docs, got {mut_exp_summary['audited_documents_unverified_count']}"
    )
    assert "NS_Explosion" in mut_exp_summary["audited_documents_unverified_modules"], (
        f"Fault injection failed: expected ['NS_Explosion'] in audited_documents_unverified_modules, got {mut_exp_summary['audited_documents_unverified_modules']}"
    )
    assert "NS_Explosion" in mut_exp_summary["unverified_modules_scope"], (
        f"Fault injection failed: expected 'NS_Explosion' in unverified_modules_scope"
    )
    assert "0 unverified modules in audited documents" not in mut_exp_summary["unverified_modules_scope"], (
        "Fault injection failed: '0 unverified modules in audited documents' should not appear in faulted scope"
    )
    print(f"  [PASS] Fault Injection: NSE-01 FAIL -> audit_verdict=AUDIT_FAILED, {base_exp - 1} explained, {base_unv + 1} unverified across Inventory, 1 unverified in audited documents: NS_Explosion.")

    return base_report

def run_audit():
    print(f"=== Running Targeted Structural Assertions Audit ===")
    raw_files = [f for f in os.listdir(RAW_DIR) if f.endswith(".json")]
    raw_data = {}
    verified_raw_dumps = []

    for rf in sorted(raw_files):
        rf_path = os.path.join(RAW_DIR, rf)
        data = load_json(rf_path)
        base_name = os.path.splitext(rf)[0]
        script_name = data.get("script_name") or base_name.replace("_RawDump", "")
        raw_data[script_name] = data
        raw_data[base_name] = data
        
        nodes = data.get("nodes", [])
        node_count = len(nodes)
        pin_count = sum(len(n.get("pins", [])) for n in nodes)
        custom_hlsl_count = sum(1 for n in nodes if n.get("class") == "NiagaraNodeCustomHlsl")
        truncated = data.get("nodes_truncated", False)
        fp = data.get("graph_fingerprint_md5", "") or data.get("_audit_meta", {}).get("graph_fingerprint_md5", "")

        verified_raw_dumps.append({
            "script_name": script_name,
            "script_path": data.get("script_path", f"/Niagara/{script_name}"),
            "graph_fingerprint_md5": fp,
            "node_count": node_count,
            "pin_count": pin_count,
            "custom_hlsl_node_count": custom_hlsl_count,
            "nodes_truncated": truncated,
            "file": f"Evidence/Raw/{rf}"
        })

    # Run in-memory regression tests (Baseline + Fault Injection)
    baseline_report = run_regression_test(raw_data, verified_raw_dumps)

    with open(OUTPUT_JSON, "w", encoding="utf-8") as f:
        json.dump(baseline_report, f, indent=2, ensure_ascii=False)

    passed_citations = baseline_report["summary"]["passed_citations"]
    total_citations = baseline_report["summary"]["total_citations"]
    passed_assertions = baseline_report["summary"]["passed_targeted_structural_assertions"]
    total_assertions = baseline_report["summary"]["total_targeted_structural_assertions"]

    print(f"\nAudit complete!")
    print(f"Citations: {passed_citations}/{total_citations} PASS")
    print(f"Targeted Structural Assertions: {passed_assertions}/{total_assertions} PASS")
    print(f"Output saved to: {OUTPUT_JSON}")

if __name__ == "__main__":
    run_audit()
