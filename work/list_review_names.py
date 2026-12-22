import json
j=json.load(open('work/describe_vfxreview.out'))
text=j['result']['content'][0]['text']
j2=json.loads(text)
for t in j2['tools']:
 print(t['name'])
