import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def call(name,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Knowledge','tool_name':name,'arguments':args}}});
 try: return r.json()['result'].get('structuredContent',r.json())
 except: return r.text
q=call('search_playbook',{'query':'Niagara GPU 3D curl noise divergence-free advection particle simulation stage vorticity confinement alpha fade texture sampling','scope':'all','max_results':8}); print(json.dumps(q,ensure_ascii=True,indent=2)[:12000]); open('work/search_playbook.json','w').write(json.dumps(q))
