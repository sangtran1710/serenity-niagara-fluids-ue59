import requests

u='http://127.0.0.1:19090/mcp'
s=requests.Session()
r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}})
s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id')
s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
args={'review_session_id':'CB410583428C7B54D9AC1E8F1B0D215B'}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'VFXReview','tool_name':'end_vfx_review_session','arguments':args}}})
open('work/end_texture_binding_review.out','w',encoding='utf8').write(r.text)
