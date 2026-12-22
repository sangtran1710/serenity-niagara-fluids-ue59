import requests
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'loadtool','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
a={'toolset_name':'EditorToolset.LevelToolset','tool_name':'EditorToolset.LevelToolset.LoadLevel','arguments':{'levelPath':'/Game/VFX/SonatFlow/Research/L_SonatFlow_ResearchStudio','unsavedChangesPolicy':'Discard'}}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':a}});print(r.text);open('work/load_level_tool.out','w').write(r.text)

