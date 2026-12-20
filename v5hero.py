import requests,json
u='http://127.0.0.1:19091/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'cpu','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
def c(i,tool,args):
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Niagara','tool_name':tool,'arguments':args}}}).json(); print(tool,r.get('result',{}).get('structuredContent',{})); return r
an='analysis-E3BCF60846A1D0C1E58D45940D3F94DD'; base='/Game/VFX/SonatFlow/Research/'; sys=base+'NS_DenseGroundCarrier_HeroCurlScratchV5_Hero'; ep=base+'NE_DenseGroundCarrier_HeroCurlScratchV5_Hero';
c(2,'create_niagara_system',{'asset_path':sys,'save_asset':False,'analysis_id':an}); c(3,'create_niagara_emitter',{'asset_path':ep,'add_default_modules_and_renderer':True,'save_asset':False,'analysis_id':an}); c(4,'add_niagara_emitter',{'asset_path':sys,'source_emitter_path':ep+'.NE_DenseGroundCarrier_HeroCurlScratchV5_Hero','emitter_name':'HeroCurlCPU','save_asset':False,'analysis_id':an});


