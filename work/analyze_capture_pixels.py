from PIL import Image
import glob, numpy as np, json, pathlib
for d in ['01_TransientFrontControl','02_TransientFrontTight']:
 print(d)
 for p in glob.glob(f'SerenityFlowUE59/Saved/Forge/Effects/CurlContinuum_Research_08/Captures/{d}/*.png'):
  a=np.array(Image.open(p).convert('RGB')); print(pathlib.Path(p).name, 'mean',a.mean((0,1)).round(2),'nonblack',float((a.max(2)>10).mean()),'bright',float((a.max(2)>100).mean()))
