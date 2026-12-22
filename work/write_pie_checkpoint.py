import json,re,base64
from pathlib import Path

def parse(fn):
 j=json.loads(Path(fn).read_text()); txt=j.get('result',{}).get('content',[{}])[0].get('text','')
 try: return json.loads(txt)
 except: return {'raw':txt}
cap=parse('work/capture_pie_640.out'); rec=parse('work/record_pie_6s.out'); rt=parse('work/inspect_pie_runtime.out'); inj=parse('work/inject_pie_asset.out'); ex=parse('work/check_exist.py') if False else None
out={'capture':cap,'record':rec,'pie_runtime':rt,'inject_attempt':inj,'asset_registry_note':'Standard UE MCP Python reported does_asset_exist=false and AssetRegistry /Game empty for Research_08 while VFXForge bridge :19090 remained unavailable.'}
Path('Codex_UE59_Harness/CurlContinuum_Research_07/pie_bridge_capture_checkpoint.json').write_text(json.dumps(out,indent=2))
print(json.dumps(out,indent=2)[:12000])
