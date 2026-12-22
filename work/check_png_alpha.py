from PIL import Image
import glob, numpy as np
p='SerenityFlowUE59/Saved/Forge/Effects/CurlContinuum_Research_08/Captures/01_TransientFrontControl/12_Frame.png'; im=Image.open(p); print(im.mode,im.getbands())
