from pathlib import Path
p=Path('create_analysis_v4c.py')
s=p.read_text()
old="r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Knowledge','tool_name':'create_visual_analysis','arguments':args}}});open('p25n_analysis_new.json','w').write(r.text);print(r.text[:10000])"
new="r=s.post(u,json={'jsonrpc':'2.0','id':2,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Knowledge','tool_name':'create_visual_analysis','arguments':args}}});open('analysis_v4.json','w').write(r.text);print(r.text[:10000])"
p.write_text(s.replace(old,new))
