import requests
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'audit','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
script='''import unreal
paths=["/Game/VFX/SonatFlow/Research/T_SonatFlow_SerenityMasterPalette_V16b","/Niagara/DefaultAssets/DefaultSpriteMaterial"]
out=[]
for p in paths:
 a=unreal.load_asset(p)
 row={"path":p,"loaded":bool(a),"class":a.get_class().get_name() if a else None}
 if a:
  row["dir"]=[x for x in dir(a) if any(k in x.lower() for k in ["size","compression","mip","texture","material","expression","blend"])][:80]
  for prop in ["size_x","size_y","compression_settings","mip_gen_settings","srgb","lod_group","num_mips","blend_mode","shading_model"]:
   try: row[prop]=str(a.get_editor_property(prop))
   except Exception as e: row[prop]="ERR:"+str(e)
 out.append(row)
out'''
a={'script':{'content':script,'language':'Python'}}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a}}})
print(r.text)
