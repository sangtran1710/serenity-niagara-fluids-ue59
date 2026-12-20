import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'knowledge','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(i,name,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Knowledge','tool_name':name,'arguments':args}}}); open(f'k{i}.json','w').write(r.text); return r.json()
queries=['Niagara Ribbon Construction','Build Gameplay Trail Ribbon VFX','H2 ribbon carrier field camera ward tips','formation scale hierarchy ribbon continuous granular carrier']
refs=[]
for i,q in enumerate(queries,2):
 d=c(i,'search_playbook',{'query':q,'scope':'all','max_results':8}); print(q, json.dumps(d.get('result',{}).get('structuredContent',{}),indent=2)[:5000]);
 try: refs += [x.get('source_id') for x in d['result']['structuredContent']['results'] if x.get('source_id')]
 except: pass
refs=list(dict.fromkeys(refs)); print('REFS',refs)
if refs:
 d=c(20,'read_playbook_context',{'source_ids':refs[:8],'max_characters':24000}); print('READ',json.dumps(d.get('result',{}).get('structuredContent',{}),indent=2)[:3000])
