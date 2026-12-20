# Scratch mutation report 20261220_193358

- Asset: /Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratch.NS_DenseGroundCarrier_HeroCurlScratch
- Operation: Created copy-only scratch Niagara System through UE 5.9 MCP wrapper NiagaraToolsets.NiagaraToolset_System.CreateNiagaraSystem using template /Game/VFX/SonatFlow/Research/NS_H4_CPU_CurlField.NS_H4_CPU_CurlField.
- Result: GetSystemSummary confirms two enabled CPU emitters CurlFieldCPU and GroundFieldCPU, each with NiagaraSpriteRendererProperties.
- Renderer inspection: both use /Game/VFX/SonatFlow/Materials/MI_SonatFlow_LitGrainSprite.MI_SonatFlow_LitGrainSprite, SubImageSize=(1,1), SubImageBlend=true. No CutoutTexture field was observed in returned renderer data.
- Compile: GetSystemCompileState returned ggregateStatus=UpToDate, HasErrors=false, HasWarnings=false, all six scripts UpToDate.
- Visual captures: none. This scratch copy has not been rendered or compared against TARGET_01. It is not an art pass.
- Limitation: requested playbook files were absent at specified paths, and this protocol exposes no direct capture tool in the current wrapper. No master asset was modified. No commit or push.
