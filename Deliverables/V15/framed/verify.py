from PIL import Image
from pathlib import Path
import json,hashlib
results={}
for p in sorted(Path('.').glob('*/*/frame_0000.png')):
 d=p.parent.parent
 def read(name): return json.loads((d/name).read_text())['result']['structuredContent']
 assert (d/'applied.hlsl').read_bytes()==(Path('..')/d/'applied.hlsl').read_bytes()
 im=Image.open(p).convert('RGB')
 w,h=im.size
 borders=[im.crop(box).getextrema() for box in [(0,0,w,1),(0,h-1,w,h),(0,0,1,h),(w-1,0,w,h)]]
 issues=read('41_get_niagara_stack_issues.json')
 digest=hashlib.sha256(p.read_bytes()).hexdigest()
 results[str(p)]=dict(rgb_max=max(y for b in borders for x,y in b),compile_healthy=read('40_compile_niagara_system.json')['compile_healthy'],errors=issues['error_count'],warnings=issues['warning_count'],sha256=digest,original_match=digest==hashlib.sha256((Path('..')/p).read_bytes()).hexdigest())
assert len(results)==8
print([(k,v['warnings'],v['original_match']) for k,v in results.items()])
Path('checks.json').write_text(json.dumps(results,indent=2))
