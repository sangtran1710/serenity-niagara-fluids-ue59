import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'playbook','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def call(i,n,a):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Knowledge','tool_name':n,'arguments':a}}}); print(n,r.text[:12000]); return r
r=call(2,'search_playbook',{'query':'UE 5.9 Niagara Simulation Stage GPU particle centerline curl volume divergence free under-buttress granular continuum','scope':'all','max_results':8})
open('p25n_playbook_search.json','w').write(r.text)
