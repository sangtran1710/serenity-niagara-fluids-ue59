"""Three rows in source order. Same times and aspect ratios, no color edits."""
from pathlib import Path
import cv2
import numpy as np

root = Path(__file__).resolve().parents[2]
out = root / 'Deliverables/V18'
sources = [root/'References/TARGET_01_DanceOfSerenity_MasterVideoRef_CleanCrop.mp4',
           out.parent/'V17/V17_3x4_60fps.mp4', out/'V18_3x4_60fps.mp4']
times = (0, 90, 180, 270, 359)
rows = []
for path in sources:
    stream = cv2.VideoCapture(str(path))
    assert stream.get(cv2.CAP_PROP_FPS) == 60
    frames = []
    for i in times:
        assert stream.set(cv2.CAP_PROP_POS_FRAMES, i)
        ok, image = stream.read()
        assert ok
        width = round(416*image.shape[1]/image.shape[0])
        tile = np.zeros((416,416,3),np.uint8)
        left = (416-width)//2
        tile[:,left:left+width] = cv2.resize(image,(width,416),interpolation=cv2.INTER_AREA)
        if frames:
            frames.append(np.full((416,2,3),96,np.uint8))
        frames.append(tile)
    stream.release()
    if rows:
        rows.append(np.full((2,416*len(times)+2*(len(times)-1),3),96,np.uint8))
    rows.append(np.hstack(frames))
assert cv2.imwrite(str(out/'TARGET_01_V17_V18_timeline.png'),np.vstack(rows))
