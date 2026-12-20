import requests,json,os
u='http://127.0.0.1:19090/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2024-11-05','capabilities':{},'clientInfo':{'name':'diagv2','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id'];s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized','params':{}})
asset='/Game/VFX/SonatFlow/Research/NS_H2_Carrier_Field_V2'; os.makedirs('Deliverables/H2_Carrier_Field_V2_Probe',exist_ok=True)
for i,tool,args in [(2,'get_niagara_compile_diagnostics',{'asset_path':asset}),(3,'get_niagara_stack_issues',{'asset_path':asset})]:
 r=s.post(u,json={'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':('VFXReview' if tool=='get_niagara_compile_diagnostics' else 'Niagara'),'tool_name':tool,'arguments':args}}}); open(f'Deliverables/H2_Carrier_Field_V2_Probe/{tool}.json','w').write(r.text); print(tool,r.text[:2000])

