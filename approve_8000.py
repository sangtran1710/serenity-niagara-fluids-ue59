import json, requests
u='http://127.0.0.1:8000/mcp'; s=requests.Session(); i=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'p25n-approve','version':'1.0'}}}); s.headers['Mcp-Session-Id']=i.headers['Mcp-Session-Id']; s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def call(i,ts,tool,args): return s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':ts,'tool_name':tool,'arguments':args}}}).json()
a=json.load(open('.tmp_analysis.json'))['result']['structuredContent']; out=call(5,'Knowledge','approve_visual_analysis',{'analysis_id':a['analysis_id'],'selected_hypothesis_id':'P25N_UPGRADE'}); print(json.dumps(out)[:6000]); open('.tmp_approved.json','w').write(json.dumps(out,indent=2))
print(json.dumps(call(6,'Niagara','describe_toolset',{}))[:3000])

