import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
p='/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_07'
e='Serenity_CurlVeils'
def c(t,ts='Niagara',**k):
 o=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':ts,'tool_name':t,'arguments':dict(asset_path=p,**k)}}}).json()
 return o.get('result',{}).get('structuredContent',o)
def w(t,**k):
 o=c(t,analysis_id='analysis-EBB6D6CF48A6C6BE45778FBD2D145744',save_asset=True,**k)
 print(t,o.get('success'),str(o.get('error_message',o))[:190])
 assert o.get('success')
def diag(label):
 o=c('get_niagara_compile_diagnostics','VFXReview')
 json.dump(o,open('work/'+label+'.json','w'),indent=2)
 print(o['error_script_count'],o['warning_script_count'],set(m['message'][:85] for a in o['scripts'] for m in a['compile_messages']['messages'] if m['severity']=='error'))
