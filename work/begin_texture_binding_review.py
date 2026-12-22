import requests

u = 'http://127.0.0.1:19090/mcp'
s = requests.Session()
r = s.post(u, json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}})
s.headers['Mcp-Session-Id'] = r.headers.get('Mcp-Session-Id')
s.post(u, json={'jsonrpc':'2.0','method':'notifications/initialized'})
args = {
    'system_path':'/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_08',
    'placement_mode':'world',
    'transform':{'translation':{'x':0,'y':0,'z':0},'rotation':{'pitch':0,'yaw':0,'roll':0},'scale3D':{'x':1,'y':1,'z':1}},
    'analysis_id':'analysis-8E3D260A4088ECAE6984A49F3DC6AC5E'
}
r = s.post(u, json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'VFXReview','tool_name':'begin_vfx_review_session','arguments':args}}})
open('work/begin_texture_binding_review.out','w',encoding='utf8').write(r.text)
