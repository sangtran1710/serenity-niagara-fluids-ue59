import json
x=json.load(open('niagara_describe.json')); sc=json.loads(x['result']['content'][0]['text']); q=next(t for t in sc['tools'] if t['name']=='assemble_system_from_spec'); print(json.dumps(q['input_schema'],indent=2))
