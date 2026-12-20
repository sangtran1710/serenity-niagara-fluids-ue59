import json,hashlib,os
out='Deliverables/H4_Validation';
for f in ['get_niagara_compile_diagnostics.json','get_niagara_stack_issues.json','inspect_niagara_system.json','probe_niagara_simcache.json','read_niagara_gpu_sim_cache.json','verify_niagara_runtime_contracts.json']:
 p=os.path.join(out,f); print(f,hashlib.sha256(open(p,'rb').read()).hexdigest())
for f in ['get_niagara_compile_diagnostics.json','get_niagara_stack_issues.json','inspect_niagara_system.json']:
 j=json.load(open(os.path.join(out,f)))['result']['structuredContent']; print(f,{k:j.get(k) for k in ['compile_healthy','outstanding_compilation','error_script_count','warning_script_count','issue_count','error_count','warning_count','unattributed_emitter_paths','owned_emitter_object_count']})
