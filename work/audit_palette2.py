import requests
u='http://127.0.0.1:8000/mcp';s=requests.Session();r=s.post(u,json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'audit','version':'1'}}});s.headers['Mcp-Session-Id']=r.headers.get('Mcp-Session-Id');s.post(u,json={'jsonrpc':'2.0','method':'notifications/initialized'})
script='''import unreal
tex=unreal.load_asset("/Game/VFX/SonatFlow/Research/T_SonatFlow_SerenityMasterPalette_V16b")
mat=unreal.load_asset("/Niagara/DefaultAssets/DefaultSpriteMaterial")
out={}
for name,obj in [("tex",tex),("mat",mat)]:
 row={"class":obj.get_class().get_name()}
 for fn in ["blueprint_get_size_x","blueprint_get_size_y","get_base_material","get_blend_mode","get_physical_material"]:
  try: row[fn]=str(getattr(obj,fn)())
  except Exception as e: row[fn]="ERR:"+str(e)
 if name=="mat":
  try:
   ex=unreal.MaterialEditingLibrary.get_material_expressions(obj)
   row["expressions"]=[e.get_class().get_name() for e in ex]
  except Exception as e: row["expressions"]="ERR:"+str(e)
 out[name]=row
out'''
a={'script':{'content':script,'language':'Python'}}
r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a}}})
print(r.text)
