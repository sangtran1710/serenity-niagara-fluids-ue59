from PIL import Image
import glob, numpy as np, pathlib
for p in glob.glob('SerenityFlowUE59/Saved/Forge/Effects/CurlContinuum_Research_08/Captures/03_TransientFadeSweep/*.png'):
 a=np.array(Image.open(p)); al=a[:,:,3]; rgb=a[:,:,:3]
 print(pathlib.Path(p).name,'alpha_mean',al.mean(),'alpha_nonzero',float((al>0).mean()),'alpha_gt10',float((al>10).mean()),'rgbmean',rgb.mean())
