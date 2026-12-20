import json
x=json.load(open('niagara_tools.json'))
d=json.loads(x['result']['content'][0]['text'])
for t in d['tools']:
 if 'user_parameter' in t['name'] or 'system_parameter' in t['name'] or 'module_input' in t['name']:
  print(t['name'], json.dumps(t['input_schema'].get('properties',{}),indent=1)[:1800])
