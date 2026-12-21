import requests,time,json,statistics
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'perfplay','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def call(ts,tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':ts,'tool_name':tool,'arguments':args}}}); return r.json()
start=call('EditorToolset.EditorAppToolset','StartPIE',{'options':{'bSimulate':False,'playMode':'PlayMode_Play','warmupSeconds':3.0}})
time.sleep(3); rows=[]
for i in range(120):
 d=call('PerfToolset.StatsToolset','GetFrameTimings',{})
 try: rows.append(d['result']['structuredContent']['returnValue'])
 except: pass
 time.sleep(0.016)
stop=call('EditorToolset.EditorAppToolset','StopPIE',{})
vals=[x.get('frameMs',0) for x in rows if isinstance(x,dict) and x.get('frameMs',0)>0]
p90=statistics.quantiles(vals,n=10)[8] if len(vals)>=10 else 0
out={'mode':'PlayMode_Play','start':start,'stop':stop,'sample_count':len(vals),'frame_ms_p50':statistics.median(vals) if vals else 0,'frame_ms_p90':p90,'frame_ms_max':max(vals) if vals else 0,'hitch_over_50ms':sum(v>50 for v in vals),'fps_p50':1000/statistics.median(vals) if vals else 0,'fps_p90':1000/p90 if p90 else 0,'raw':rows}
open('work/performance_pie_play_120.out','w').write(json.dumps(out,indent=2));print(json.dumps({k:v for k,v in out.items() if k not in ['raw','start','stop']},indent=2))
