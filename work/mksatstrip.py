from PIL import Image
from pathlib import Path
p=Path('_tmp_work/FastTrack_CopyOnly/color'); ids=[0,119,239,359]; imgs=[Image.open(p/f'frame_{i:04d}.png').convert('RGB').resize((270,360)) for i in ids]; out=Image.new('RGB',(1080,360),(0,0,0)); [out.paste(im,(j*270,0)) for j,im in enumerate(imgs)]; out.save('_tmp_work/FastTrack_CopyOnly/candidate_saturation_strip.jpg',quality=92)
