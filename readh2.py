import requests,json
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'readh2','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
refs=['knowledge://E:/FX Art Insane/serenity-niagara-fluids-ue59/SerenityFlowUE59/Plugins/VFXForge/Knowledge/01_NiagaraFluids_Grid3D_FLIP_and_HLSL_Physics.md','knowledge://E:/FX Art Insane/serenity-niagara-fluids-ue59/SerenityFlowUE59/Plugins/VFXForge/Knowledge/02_Volumetric_Curl_Veils_Buttress_and_Gallery_Lighting.md']
for name,args in [('read_playbook_context',{'source_ids':refs,'max_characters':18000})]:
 r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Knowledge','tool_name':name,'arguments':args}}}); print(r.text[:6000])
