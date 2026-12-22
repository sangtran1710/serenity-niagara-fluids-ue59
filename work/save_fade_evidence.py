import shutil,json,pathlib,glob
root=pathlib.Path('.'); ev=root/'Codex_UE59_Harness'/'CurlContinuum_Research_07'; src=root/'SerenityFlowUE59'/'Saved'/'Forge'/'Effects'/'CurlContinuum_Research_08'/'Captures'/'03_TransientFadeSweep'
shutil.copy2(src/'sequence_manifest.json',ev/'vfxreview_fade_sweep_sequence_manifest.json')
for f in ['01_Frame.png','08_Frame.png','12_Frame.png','15_Frame.png']: shutil.copy2(src/f,ev/'vfxreview_fade_'+f)
# calculate alpha summary
from PIL import Image
rows=[]
for f in sorted(src.glob('*.png')):
 a=__import__('numpy').array(Image.open(f)); rows.append({'file':f.name,'alpha_mean':float(a[:,:,3].mean()),'alpha_nonzero':float((a[:,:,3]>0).mean()),'alpha_gt10':float((a[:,:,3]>10).mean())})
(ev/'vfxreview_fade_alpha_analysis.json').write_text(json.dumps({'capture_id':'3286A8D74916B3D68FD30988548BA18A','rows':rows,'conclusion':'UNVERIFIED because capture PNG alpha is opaque 255 for every pixel. This is composited frame alpha, not Niagara particle alpha.'},indent=2))
