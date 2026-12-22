import json

j = json.load(open('work/describe_niagara_fresh.out', encoding='utf8'))
t = json.loads(j['result']['content'][0]['text'])
for x in t['tools']:
    if any(k in x['name'].lower() for k in ['parameter','component','texture']):
        print('\n', x['name'], x['description'])
        print(json.dumps(x['input_schema'], ensure_ascii=False)[:3000])
