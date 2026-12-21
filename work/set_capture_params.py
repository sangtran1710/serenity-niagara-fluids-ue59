import requests,json
u='http://127.0.0.1:19090/mcp'; s=requests.Session(); r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'setparams','version':'1'}}}); s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id']; s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def call(p,t,v):
 a={'label':'Research08_CaptureActor','param_name':p,'param_type':t,'value':v,'analysis_id':'analysis-F25C98C04624BBECC8C0AFA0D4F8C178'}
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':'set_niagara_parameter','arguments':a}}}); print(p,r.text[:500])
for p,v in [('User.GrainSize',1.03),('User.BoxHalfExtentX',120.0),('User.BoxHalfExtentY',120.0),('User.HeroFormationScale',1.0),('User.FadeOutDurationScale',1.0),('User.FloorZ',0.0),('User.GroundDepthWave',1.15),('User.MesoCurlStrength',1.0),('User.CurtainThinness',1.0),('User.MineralGrainContrast',0.36),('User.ColorMode',2.0),('User.DrawBounds',False)]:
 call(p,'bool' if isinstance(v,bool) else 'float',v)
