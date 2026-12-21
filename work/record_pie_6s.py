import requests,json,shutil
from pathlib import Path
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'recordpie2','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
a={'toolset_name':'SceneCaptureToolset.SceneCaptureToolset','tool_name':'RecordViewport','arguments':{'options':{'source':'GameViewport','world':{'refPath':'/Temp/UEDPIE_0_Untitled_1.Untitled_1'},'maxResolution':640,'frameRate':60,'maxDurationSeconds':6},'durationSeconds':6}}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':a}});print(r.status_code);print(r.text[:5000]);Path('work/record_pie_6s.out').write_text(r.text)
try:
 j=r.json(); txt=j['result']['content'][0]['text']; d=json.loads(txt); rv=d.get('returnValue',{}); fp=rv.get('filesystemPath'); print('fp',fp)
 if fp and Path(fp).exists(): shutil.copy2(fp,'Codex_UE59_Harness/CurlContinuum_Research_07/pie_grid_only_6s.mp4')
except Exception as e: print(e)
