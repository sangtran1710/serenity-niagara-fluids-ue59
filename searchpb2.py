import requests,json,sys
sys.stdout.reconfigure(encoding='utf-8')
u='http://127.0.0.1:19091/mcp';s=requests.Session();h={'Content-Type':'application/json','Accept':'application/json'};r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'search','version':'1'}}});h['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,headers=h,json={'jsonrpc':'2.0','method':'notifications/initialized'})
for q in ['Niagara Simulation Stage GPU particles volumetric curl cross section','granular particle bed continuous medium crevice shadow camera depth']:
 a={'toolset_name':'Knowledge','tool_name':'search_playbook','arguments':{'query':q,'max_results':5}}
 r=s.post(u,headers=h,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':a}});print(q);print(r.text[:15000])

