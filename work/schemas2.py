import json
x=json.load(open('work/niagara_desc.json'))['result']['structuredContent']
for t in x['tools']:
 if t['name'] in ['create_niagara_emitter','add_niagara_emitter','create_niagara_scratch_pad_module','assemble_system_from_spec']:
  print('\n',t['name'],json.dumps(t.get('input_schema',{}),indent=2))
