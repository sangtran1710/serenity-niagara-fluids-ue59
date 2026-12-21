import requests,json,base64
from pathlib import Path
u='http://127.0.0.1:8000/mcp'; s=requests.Session()
r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'capturepie','version':'1'}}})
print('init',r.status_code,r.headers.get('Mcp-Session-Id'))
s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id'); s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
a={'toolset_name':'SceneCaptureToolset.SceneCaptureToolset','tool_name':'CaptureGameViewport','arguments':{'world':{'refPath':'/Temp/UEDPIE_0_Untitled_1.Untitled_1'},'maxResolution':640}}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':a}})
print(r.status_code); print(r.text[:1000]); Path('work/capture_pie_640.out').write_text(r.text)
try:
 j=r.json();
 for c in j.get('result',{}).get('content',[]):
  if c.get('type')=='image':
   data=base64.b64decode(c['data']); Path('Codex_UE59_Harness/CurlContinuum_Research_07/pie_capture_640.png').write_bytes(data); print('image',len(data))
except Exception as e: print('parse',e)
