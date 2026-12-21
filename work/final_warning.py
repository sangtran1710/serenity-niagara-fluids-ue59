import requests,json
u='http://127.0.0.1:19090/mcp'; s=requests.Session(); r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}}); s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id']; s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
asset='/Game/VFX/SonatFlow/Research/NS_FastTrack_UnifiedField_CrestRibbon_Test'
for tool,args in [('apply_stack_issue_fix',{'asset_path':asset,'list_only':True,'analysis_id':'analysis-E87476994CC8BE724694388DE351D36B'}),('get_niagara_stack_issues',{'asset_path':asset})]:
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}}); print(tool,r.text[:5000])
