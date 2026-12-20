import requests,json,os
s=requests.Session()
url='http://127.0.0.1:%d/mcp'%int(os.environ.get('FORGE_PORT','19091'))
def rpc(method,params,i):
 j={'jsonrpc':'2.0','method':method,'params':params}
 if i:j['id']=i
 r=s.post(url,json=j,timeout=300)
 r.raise_for_status()
 if method=='initialize':s.headers['Mcp-Session-Id']=r.headers['Mcp-Session-Id']
 if not i:return
 res=r.json()['result']
 if res.get('isError'):raise Exception(res.get('structuredContent',res))
 return res.get('structuredContent',res)
rpc('initialize',{'protocolVersion':'2025-11-25','capabilities':{},'clientInfo':{'name':'V18Checkpoint','version':'1'}},1)
rpc('notifications/initialized',{},None)
def call(toolset,t,args):
 return rpc('tools/call',{'name':'call_tool','arguments':{'toolset_name':toolset,'tool_name':t,'arguments':args}},2)
def ue(code):
 return call('Python','execute_python',dict(script=code,analysis_id=aid))
from pathlib import Path
D=Path(__file__).resolve().parents[2]/'_tmp_work'
D.mkdir(exist_ok=True)
base='/Game/VFX/SonatFlow/Research/'
mat='/Game/VFX/SonatFlow/Materials/M_SonatFlow_LitGrainSprite'
tex=base+'T_SonatFlow_SerenityMasterPalette_V17'
master=base+'NS_Research_P25_IntegratedSerenityMaster'
aid=(D/'aid18.txt').read_text() if (D/'aid18.txt').exists() else None
def write(k,d):
 (D/(k+'.json')).write_text(json.dumps(d,indent=1))
 return d
def py(code):print(ue('import unreal\n'+code)['output'])
