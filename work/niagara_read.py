import requests,json
u='http://127.0.0.1:8000/mcp'; s=requests.Session(); r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'x','version':'1'}}}); s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id']; s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
asset={'refPath':'/Game/VFX/SonatFlow/Research/NS_FastTrack_UnifiedField_CrestRibbon_Test.NS_FastTrack_UnifiedField_CrestRibbon_Test'}
for tool in ['GetSystemCompileState','GetStackIssues']:
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'NiagaraToolsets.NiagaraToolset_System','tool_name':tool,'arguments':{'system':asset}}}})
 print(tool,r.text[:12000]); open('work/'+tool+'.json','w').write(r.text)
