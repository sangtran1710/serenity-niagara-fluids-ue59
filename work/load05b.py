import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
script="""import unreal\nprint('scan',unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous(['/Game/VFX/SonatFlow/Research'], True))\na=unreal.load_asset('/Game/VFX/SonatFlow/Research/NS_CurlContinuum_Research_05.NS_CurlContinuum_Research_05')\nprint('asset',a)\n"""
a={'script':script,'analysis_id':'analysis-EBB6D6CF48A6C6BE45778FBD2D145744'}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Python','tool_name':'execute_python','arguments':a}}});print(r.text[:7000])
