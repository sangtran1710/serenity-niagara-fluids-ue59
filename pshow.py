import json
j=json.load(open('clone_renderer_props.json'));t=json.loads(j['result']['content'][0]['text']);r=t['emitters'][0]['renderers'][0]
for p in r['properties']:
 if p['name'] in ['RibbonIdBinding','RibbonLinkOrderBinding','RibbonWidthBinding','Material']: print(json.dumps(p,indent=2))
