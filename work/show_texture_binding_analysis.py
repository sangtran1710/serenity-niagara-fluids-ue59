import json
j=json.load(open('work/create_texture_binding_analysis.out',encoding='utf8')); print(j['result']['content'][0]['text'][:4000])
