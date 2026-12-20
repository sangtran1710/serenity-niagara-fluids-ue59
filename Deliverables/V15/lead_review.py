from pathlib import Path
from PIL import Image,ImageOps
import json,hashlib
root=Path(__file__).resolve().parent
repo=root.parents[1]
frame=root/'framed'
def read(p): return json.loads(p.read_text(encoding="utf-8-sig"))
def panel(images):
 w=sum(i.width for i in images)+2*(len(images)-1)
 h=max(i.height for i in images)
 out=Image.new('RGB',(w,h),(94,94,94))
 x=0
 for i in images:
  out.paste(ImageOps.pad(i,(i.width,h),color='black'),(x,0))
  x+=i.width+2
 return out
def get(path):return Image.open(path).convert('RGB')
def thumb(im,h):return im.resize((round(im.width*h/im.height),h),Image.Resampling.LANCZOS)
frames={}
for p in sorted(frame.glob('*/*/frame_0000.png')):
 folder=p.parent.parent
 m=read(p.with_name('CaptureManifest.json'))
 assert 'HeroCurlScratchV15.' in m['asset_path']
 assert m['frames'][0]['sha256'].lower()==hashlib.sha256(p.read_bytes()).hexdigest()
 def response(file):return read(folder/file)['result']['structuredContent']
 c=response('40_compile_niagara_system.json')
 s=response('41_get_niagara_stack_issues.json')
 assert c['compile_healthy'] and not c['outstanding_compilation'] and s['complete'] and not s['issue_count']
 assert all(script['status']=='NCS_UpToDate' for script in c['scripts'])
 im=get(p)
 w,h=im.size
 assert not any(im.crop(box).getbbox() for box in [(0,0,w,1),(0,h-1,w,h),(0,0,1,h),(w-1,0,w,h)])
 frames[(folder.name,p.parent.name)]=im
assert len(frames)==8
rows=[]
for tone in ['color','grey']:
 rows.append(panel([thumb(frames[(tone+'_'+fmt,view)],350) for fmt in ['portrait','square'] for view in ['front','side']]))
out=Image.new('RGB',(rows[0].width,702),(94,94,94))
out.paste(rows[0]);out.paste(rows[1],(0,352));out.save(frame/'matrix.png')
ref=get(root.parent/'V13/master_394.png')
cloth=get(next((repo/'References').rglob('*DUrV0NWksl9_Cover.jpg')))
f=frames['color_portrait','front']
panel([thumb(ref,540),thumb(f,540),thumb(cloth,540)]).save(root/'Compare_Ref_vs_Render.png')
panel([ref.crop((524,240,844,560)),f.crop((332,190,652,510)),cloth.crop((248,180,568,500))]).save(root/'Compare_Detail_1to1.png')
print('verified',len(frames))
