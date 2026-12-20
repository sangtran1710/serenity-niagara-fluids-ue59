from pathlib import Path
p=Path('create_analysis_same2.py'); s=p.read_text()
s=s.replace("src=open('create_analysis_v4c.py').read(); ns={}; exec(src[:src.rfind(\"r=s.post\")],ns); args=ns['args']", "import ast\nsrc=open('create_analysis_v4c.py').read(); args=ast.literal_eval(src.split('args=',1)[1].split('\\nr=s.post',1)[0])")
# note this file still creates own read session and has same session after parse
p.write_text(s)
