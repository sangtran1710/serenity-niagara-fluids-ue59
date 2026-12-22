import json
j=json.load(open('work/describe_knowledge.out')); j2=json.loads(j['result']['content'][0]['text'])
for t in j2['tools']:
 print('\nTOOL',t['name'],t['description'])
 print(json.dumps(t['input_schema'],indent=2)[:5000])
