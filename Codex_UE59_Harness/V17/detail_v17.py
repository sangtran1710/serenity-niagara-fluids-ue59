"""Native-resolution review. Fixed coordinates for the temporal rows."""
from pathlib import Path
import cv2
import numpy as np

root=Path(__file__).resolve().parents[2]
out=root/'Deliverables/V17'
def load(name):
    return cv2.imread(str(out/(name+'.png')))
def box(a,x,y):
    return a[y:y+260,x:x+300].copy()
def row(panels):
    bar=np.full((260,2,3),102,np.uint8)
    return np.hstack([panels[0],bar,panels[1],bar,panels[2],bar,panels[3]])
frames=[cv2.imread(str(root/'_tmp_work/V17/color'/('frame_%04d.png'%i))) for i in [60,120,180,240]]
tip=row([box(f,241,95) for f in frames])
shadow=row([box(f,380,300) for f in frames])
pair=row([box(load('grey_side'),225,327),box(load('color_side'),225,327),
          box(load('grey_front'),378,315),box(load('color_front'),378,315)])
divider=np.full((2,tip.shape[1],3),102,np.uint8)
cv2.imwrite(str(out/'Tip_Shadow_1to1.png'),np.vstack([tip,divider,shadow,divider,pair]))
