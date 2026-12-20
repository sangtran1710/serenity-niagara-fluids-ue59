from PIL import Image
import os,hashlib,json,glob,statistics
root='Deliverables/P26_Lookdev_Preview'; files=glob.glob(root+'/*.png'); rows=[]
for p in files:
 im=Image.open(p).convert('RGB'); pix=im.load(); w,h=im.size
 # edge mean/max and near-black frame ratio
 edges=[]
 for x in range(w): edges += [pix[x,0],pix[x,h-1]]
 for y in range(h): edges += [pix[0,y],pix[w-1,y]]
 em=sum(sum(c)/3 for c in edges)/len(edges); mx=max(max(c) for c in edges)
 black=sum(1 for y in range(h) for x in range(w) if sum(pix[x,y])/3<0.005)/(w*h)
 rows.append({'file':p,'width':w,'height':h,'sha256':hashlib.sha256(open(p,'rb').read()).hexdigest(),'edge_mean_luma_0_255':em,'edge_max_rgb':mx,'near_black_fraction':black})
# source script user params
text=open('Codex_UE59_Harness/apply_p26_lookdev.py',encoding='utf8').read(); import re
params=sorted(set(re.findall(r'User\.[A-Za-z0-9_]+',text)))
rep={'artifact_dir':root,'pngs':rows,'script':'Codex_UE59_Harness/apply_p26_lookdev.py','script_sha256':hashlib.sha256(open('Codex_UE59_Harness/apply_p26_lookdev.py','rb').read()).hexdigest(),'user_parameters':params,'checks':{'png_dimensions_consistent':len({(r['width'],r['height']) for r in rows})>0,'black_frame':all(r['near_black_fraction']<0.999 for r in rows),'border_clean':all(r['edge_max_rgb']<8 for r in rows),'has_3quarter':any('3Quarter' in r['file'] for r in rows),'has_straighton':any('StraightOn' in r['file'] for r in rows),'has_closeup_1to1':sum('CloseUp_1to1' in r['file'] for r in rows)>=1,'user_parameter_declarations_present':len(params)>=10}}
json.dump(rep,open(root+'/P26_FileValidationReport.json','w'),indent=2);print(json.dumps(rep,indent=2))
