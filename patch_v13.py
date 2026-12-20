from pathlib import Path
p=Path('Deliverables/V13/build_v13.py')
s=p.read_text()
s=s.replace("{'name':'OutLife','type':'float','target_parameter':'Particles.Lifetime'},",'')
s=s.replace("for i,n,code in [(8,'GroundCarrierSpawnV13',g),(9,'HeroCurlSpawnV13',h)]:", "for i,n,code in [(8,'GroundCarrierSpawnV13',g)]:")
s=s.replace("c(3,'create_niagara_emitter'", "c(3,'create_niagara_emitter'")
# Disable second emitter sections if still present by replacing add Hero lines with no-op
s=s.replace("c(5,'add_niagara_emitter',{'asset_path':asset,'source_emitter_path':ep+'.NE_DenseGroundCarrier_HeroCurlScratchV13','emitter_name':'HeroCurlCPU','save_asset':False,'analysis_id':an})", "# hero is represented in the single carrier HLSL")
s=s.replace("for i,e in [(10,'GroundCarrierCPU'),(11,'HeroCurlCPU')]:", "for i,e in [(10,'GroundCarrierCPU')]:")
s=s.replace("for i,e in [(12,'GroundCarrierCPU'),(13,'HeroCurlCPU')]:", "for i,e in [(12,'GroundCarrierCPU')]:")
# repair HLSL assignment to use supplied file literal
h=Path('field.hlsl') if Path('field.hlsl').exists() else Path('Deliverables/V13/field.hlsl')
code=h.read_text().replace("'''","\\'\\'\\'").replace('\n',' ')
import re
s=re.sub(r"g='''.*?''';", "g='''"+code+"''';", s, count=1, flags=re.S)
p.write_text(s)
print('patched',len(s))
