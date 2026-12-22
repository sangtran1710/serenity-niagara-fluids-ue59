p='work/create_capture_analysis.py'
s=open(p).read(); s=s.replace("'hypotheses':[{'id':'real_world_actor_binding'", "'hypotheses':[{'id':'real_world_actor_binding'")
# replace closing of hypotheses list before rejection
old="'failure_risks':['Actor may render off-camera or world may lack lighting','Capture tool may still require explicit component path']}],'rejection_criteria'"
new="'failure_risks':['Actor may render off-camera or world may lack lighting','Capture tool may still require explicit component path']},{'id':'no_mutation_control','representation':'leave the saved asset untouched and record the capture as unavailable if the world binding remains empty','rationale':'Prevents a false visual pass and preserves the known-good Research_08 checkpoint when bridge/world setup is insufficient.','implementation_steps':['Inspect the active world for existing components','If no valid actor is found, do not edit the asset','Record zero-coverage capture as failed evidence'],'expected_strengths':['zero asset risk','honest gate classification'],'failure_risks':['visual and performance gates remain unresolved']}],'rejection_criteria'"
s=s.replace(old,new)
open(p,'w').write(s)
