import json
j=json.load(open('work/sample_clean_now.out',encoding='utf8')); t=json.loads(j['result']['structuredContent']['emitters'][0]['stages'][0]['modules'][0] if False else j['result']['content'][0]['text']);
for i in t['emitters'][0]['stages'][0]['modules'][0]['inputs']:
 if 'Texture' in i['name'] or 'Color' in i['name'] or 'Output' in i['name'] or 'Sample' in i['name']:
  print(i['name'],i.get('is_hidden'),i.get('is_module_input'),i.get('source'),i.get('value'))
