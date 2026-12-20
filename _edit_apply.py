from pathlib import Path
p=Path('apply_p25n_live.py'); s=p.read_text(encoding='utf-8')
s=s.replace('    for mod_name, node_name in [\n        ("SP_P4_ApplyColorMode", "ApplyColorMode_HLSL"),\n        ("SP_P23_CurlVeilApplyColor", "P23CurlVeilApplyColor"),\n    ]:', '    for mod_name, node_name in [\n        ("SP_P4_ApplyColorMode", "ApplyColorMode_HLSL"),\n        ("SP_P23_CurlVeilApplyColor", "P23CurlVeilApplyColor"),\n    ]:')
# inject per-module code expression
s=s.replace('"hlsl_code": app_c,\n            "inputs": [','"hlsl_code": (app_c if mod_name == "SP_P4_ApplyColorMode" else app_c.replace("float a_tex = saturate(ColorMode - 1.0);", "float a_tex = 0.35 * saturate(ColorMode - 1.0);").replace("float4 c_gray = float4(0.49, 0.49, 0.49, 1.0);", "float4 c_gray = float4(0.42, 0.42, 0.42, 1.0);")),\n            "inputs": [')
p.write_text(s,encoding='utf-8')
