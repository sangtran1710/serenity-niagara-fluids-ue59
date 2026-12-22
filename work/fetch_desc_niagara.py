import requests

u = 'http://127.0.0.1:19090/mcp'
s = requests.Session()
r = s.post(u, json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}})
s.headers['Mcp-Session-Id'] = r.headers.get('Mcp-Session-Id')
s.post(u, json={'jsonrpc':'2.0','method':'notifications/initialized'})
r = s.post(u, json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'describe_toolset','arguments':{'toolset_name':'Niagara'}}})
open('work/describe_niagara_fresh.out','w',encoding='utf8').write(r.text)
