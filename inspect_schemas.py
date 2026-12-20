import json
j=json.load(open('niagara_tools.json')); t=json.loads(j['result']['content'][0]['text'])
for nm in ['create_niagara_emitter','create_niagara_system','add_niagara_emitter','add_niagara_module','add_niagara_renderer','set_niagara_renderer_property','set_niagara_module_input','set_niagara_module_input_source','set_niagara_renderer_binding','set_niagara_user_parameter_default','configure_niagara_user_parameter_interface']:
 x=next(x for x in t['tools'] if x['name']==nm)
 print('\n###',nm); print(json.dumps(x,indent=2)[:12000])
