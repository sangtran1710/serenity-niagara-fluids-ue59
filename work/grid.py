import json,urllib.request
u='http://127.0.0.1:19090/mcp'; h={'Content-Type':'application/json','Accept':'application/json'}; r=urllib.request.urlopen(urllib.request.Request(u,data=json.dumps({'jsonrpc':'2.0','id':0,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'stock-advection-test','version':'1'}}}).encode(),headers=h,method='POST')); h['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id'); urllib.request.urlopen(urllib.request.Request(u,data=b'{"jsonrpc":"2.0","method":"notifications/initialized"}',headers=h,method='POST'))
def c(t,a):
 b={'jsonrpc':'2.0','id':1,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':t,'arguments':a}}}; return json.loads(urllib.request.urlopen(urllib.request.Request(u,data=json.dumps(b).encode(),headers=h,method='POST')).read())
asset='/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_07'
stock='/Game/VFX/SonatFlow/Research/NS_Grid3D_StockReference'
aid='analysis-EBB6D6CF48A6C6BE45778FBD2D145744'
def n(t,path=asset,**kw):
 d=c(t,dict(asset_path=path,**kw))['result']['structuredContent']
 assert d['success'],str(d)[:400]
 return d
def edit(t,**kw):return n(t,analysis_id=aid,save_asset=False,**kw)
def probe(label,path=asset):
 d=n('probe_niagara_simcache',path,dt=1/60,warmup_ticks=60,random_seed_offset=42,isolated_preview=True,check_optical_aperture=False)
 open('work/'+label+'.json','w').write(json.dumps(d,indent=2))
 print(label,[(i['emitter_name'],round(i['speed_p50_cms'],2),round(i['speed_p90_cms'],2)) for i in d['emitters']])
