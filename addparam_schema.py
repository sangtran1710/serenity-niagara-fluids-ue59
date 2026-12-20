import json
x=json.load(open('niagara_describe.json')); d=json.loads(x['result']['content'][0]['text']); q=next(t for t in d['tools'] if t['name']=='add_user_parameter'); print(json.dumps(q['input_schema'],indent=2))
