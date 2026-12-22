from pathlib import Path
s=Path('work/desc_SceneCaptureToolset.out').read_text()
for k in ['CaptureGameViewport','RecordViewport','ListWorlds','ListViews','CaptureScreenshot','CaptureViewport']:
 print(k,k in s)
import re
for m in re.finditer(r'\\"name\\":\\"([^\"]+)',s):
 n=m.group(1)
 if any(k.lower() in n.lower() for k in ['viewport','capture','record','world','view']): print(n)
