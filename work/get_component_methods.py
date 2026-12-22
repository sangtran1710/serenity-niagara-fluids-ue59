import requests

u = 'http://127.0.0.1:8000/mcp'
s = requests.Session()
r = s.post(u, json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}})
s.headers['Mcp-Session-Id'] = r.headers.get('Mcp-Session-Id')
s.post(u, json={'jsonrpc':'2.0','method':'notifications/initialized'})
script = '''import unreal
rows=[]
for a in unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors():
 c=a.get_component_by_class(unreal.NiagaraComponent)
 if c and c.get_asset() and ('Research_08' in c.get_asset().get_name() or 'VFXForgeReview_CB410583' in a.get_actor_label()):
  rows.append({'actor':a.get_path_name(),'label':a.get_actor_label(),'comp':c.get_path_name(),'methods':[x for x in dir(c) if any(k in x.lower() for k in ['variable','texture','override','user','reset','tick'])]})
rows'''
a = {'script': {'content': script, 'language':'Python'}}
r = s.post(u, json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'editor_toolset.toolsets.python_scripting.PythonScriptingTools','tool_name':'execute_python','arguments':a}}})
open('work/component_methods.out','w',encoding='utf8').write(r.text)
