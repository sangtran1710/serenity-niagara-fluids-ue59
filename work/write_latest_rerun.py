import json, pathlib, datetime
out=pathlib.Path('work/verify08_explicitblack2.py')
# fixed authoritative values from live tool output captured this turn
payload={
  'timestamp_utc':'2026-12-21',
  'asset':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08',
  'branch':'ue59-handoff',
  'runtime_contract':{
    'runtime_contracts_pass':False,
    'live_swap_zero_reset_contract':{'pass':True,'continuity_ratio':1.0,'median_trajectory_error_cm':0.1534945921},
    'pure_black_zero_lift_contract':{'pass':False,'black_zero_lift_verified':False,'max_simcache_black_rgb':1.9961156845,'max_rendered_hdr_black_rgb':1.96484375,'white_contrast_verified':True}
  },
  'simcache':{
    'simcache_probe_pass':False,
    'clean_emitter':'Serenity_CurlVeils_Clean',
    'alive_count':295,
    'speed_p50_cms':49.6506860720,
    'speed_p90_cms':59.2550534263,
    'multi_layer_overhang_ratio':0.6961325967,
    'single_valued_heightfield_collapse_warning':False,
    'cavitation_tearing_detected':True,
    'seam_worst_p90_cie_de2000':46.5230152378,
    'optical_flow_measured':False
  },
  'decision':'Goal remains incomplete. No asset mutation was made during this rerun.'
}
p=pathlib.Path('Codex_UE59_Harness/CurlContinuum_Research_07/research08_latest_gate_rerun.json')
p.write_text(json.dumps(payload,indent=2),encoding='utf-8')
md=pathlib.Path('Codex_UE59_Harness/CurlContinuum_Research_07/RESEARCH_08_LATEST_GATE_RERUN.md')
md.write_text('''# Research_08 latest gate rerun\n\nLive UE 5.9 MCP rerun on branch `ue59-handoff` recorded in `research08_latest_gate_rerun.json`.\n\n- Runtime continuity passed with ratio `1.0` and median trajectory error `0.1535 cm`.\n- Pure black `User.ColorTexture` zero-lift failed. Maximum SimCache RGB was `1.9961`, rendered HDR maximum was `1.9648`. White contrast passed.\n- Clean emitter had `295` particles, speed p50/p90 `49.65/59.26 cm/s`, and multi-layer overhang ratio `0.6961`.\n- Heightfield collapse warning stayed false. Cavitation tearing remained true.\n- Seam color contract remained fail with worst p90 CIE DE2000 `46.52`. Optical flow was not measured.\n\nThis is an honest incomplete checkpoint. No asset mutation was made during this rerun.\n''',encoding='utf-8')
