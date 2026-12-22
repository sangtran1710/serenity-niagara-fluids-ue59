import requests, json

u = 'http://127.0.0.1:19090/mcp'
s = requests.Session()
r = s.post(u, json={'jsonrpc':'2.0','id':1,'method':'initialize','params':{'protocolVersion':'2025-03-26','capabilities':{},'clientInfo':{'name':'x','version':'1'}}})
s.headers['Mcp-Session-Id'] = r.headers.get('Mcp-Session-Id')
s.post(u, json={'jsonrpc':'2.0','method':'notifications/initialized'})

args = {
    'domain':'niagara',
    'request_summary':'Bind the already-audited Research_08 palette texture to one transient research actor component to test whether the existing User.ColorTexture path becomes visibly readable, without changing the saved system or any production asset.',
    'observations':[
        'Research_08 contains a User.ColorTexture NiagaraDataInterfaceTexture and SampleTexture module, while the active level actor override is null or undecodable.',
        'The existing palette is a 2048x2048 sRGB Texture2D with default compression and mip generation.',
        'The current renderer is Niagara DefaultSpriteMaterial, additive and unlit, with no explicit cutout or atlas override.',
        'Prior VFXReview captures had real GPU counts but only studio/grid pixels and no readable granular silhouette.'
    ],
    'constraints':[
        'Research_08 only. save_asset=false for actor-level test.',
        'Do not change material, texture, mesh, renderer, emitter topology, FastTrack, or Research_06.',
        'Use only the existing audited palette texture. Roll back or destroy the transient actor if visibility does not improve.',
        'Preserve the saved 24000 control, compile status, heightfield result, and runtime black/white contract.'
    ],
    'knowledge_refs':[
        'knowledge://E:/FX Art Insane/serenity-niagara-fluids-ue59/SerenityFlowUE59/Plugins/VFXForge/Docs/NiagaraResearch58/Architecture/05_NiagaraParametersAndCollectionsArchitecture.md',
        'knowledge://E:/FX Art Insane/serenity-niagara-fluids-ue59/SerenityFlowUE59/Plugins/VFXForge/Docs/NiagaraProductionPlaybook.md'
    ],
    'visual_structure':{
        'silhouette':'Layered granular bed with readable hero folds and camera-ward tips, evaluated only from a neutral studio view.',
        'topology':'One existing GPU particle continuum with the current sprite renderer and no topology changes.',
        'spatial_organization':'Calm bed below layered hero and meso curls, with micro grains filling fold interiors.',
        'motion_model':'Existing saved curl-advection trajectory, unchanged during this actor-only test.',
        'value_structure':'Neutral studio-lit midtones with visible grain silhouette and no grid-only frame.',
        'color_structure':'Spawn-locked User.ColorTexture palette, with black/white contract remaining the authoritative runtime check.',
        'layer_decomposition':['calm bed','hero folds','meso curls','micro grain'],
        'representation_constraints':['No resource swaps','No material or renderer edits','No system save','No simulation reset claim from a still'],
        'performance_constraints':['Keep SpawnRate 24000','No extra emitter','No added draw cost']
    },
    'hypotheses':[
        {
            'id':'bind_existing_palette_transient',
            'representation':'Transient component User.ColorTexture override using the existing audited palette texture.',
            'rationale':'The user parameter and SampleTexture module already exist. The level override is null, so an instance binding is the cheapest discriminating test for whether the prior grid-only capture was caused by an unbound texture.',
            'implementation_steps':['Create or reuse a transient research actor only.','Bind the existing palette texture to User.ColorTexture with save_asset=false.','Capture front and side frames in the active studio world.','Inspect PNG coverage, silhouette, and component state.','Destroy transient actor or restore prior override if no improvement.'],
            'expected_strengths':['Tests the suspected missing instance binding without changing the asset.','Keeps the saved 24000 control and runtime contract intact.'],
            'failure_risks':['DefaultSpriteMaterial may remain visually unsuitable.','World bounds or tick state may still hide the particle silhouette.']
        },
        {
            'id':'leave_binding_unchanged',
            'representation':'No actor binding, retain the current null override as control.',
            'rationale':'Avoids any temporary change if the binding tool cannot prove exact readback or if capture coverage remains zero.',
            'implementation_steps':['Capture current actor state.','Retain null override.','Record the visual gate as unresolved.'],
            'expected_strengths':['Zero mutation risk.'],
            'failure_risks':['Does not discriminate the missing-binding hypothesis.']
        },
        {
            'id':'actor_tick_only_control',
            'representation':'Transient actor with ticking enabled but no texture binding.',
            'rationale':'Separates visibility caused by simulation ticking from visibility caused by the texture override.',
            'implementation_steps':['Enable actor/component ticking on transient actor only.','Capture the same view and times.','Compare against the texture-binding candidate.'],
            'expected_strengths':['Discriminates world/tick setup from color binding.'],
            'failure_risks':['Still may render only grid if renderer/material path is the primary issue.']
        }
    ],
    'rejection_criteria':['Any saved Research_08 asset mutation','Any FastTrack or Research_06 change','Compile or runtime contract regression','No measurable silhouette improvement over the current grid-only capture','Non-audited texture or renderer assignment']
}

refs = args['knowledge_refs']
for i, ref in enumerate(refs):
    read_args = {'source_ids': [ref], 'max_characters': 6000}
    s.post(u, json={'jsonrpc':'2.0','id':10+i,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Knowledge','tool_name':'read_playbook_context','arguments':read_args}}})
r = s.post(u, json={'jsonrpc':'2.0','id':3,'method':'tools/call','params':{'name':'call_tool','arguments':{'toolset_name':'Knowledge','tool_name':'create_visual_analysis','arguments':args}}})
open('work/create_texture_binding_analysis.out','w',encoding='utf8').write(r.text)
print(r.status_code, len(r.text))
