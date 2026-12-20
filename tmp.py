import json
j=json.load(open('niagara_tools.json')); t=json.loads(j['result']['content'][0]['text'])
names=['get_niagara_stack_issues','remove_niagara_module','inspect_niagara_script_graph','set_niagara_module_enabled','get_niagara_module_inputs']
for x in t['tools']:
 if x['name'] in names: print('\n',x['name'],json.dumps(x,indent=2))
