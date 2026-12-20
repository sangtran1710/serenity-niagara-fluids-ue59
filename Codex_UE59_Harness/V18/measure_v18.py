"""Verify the decoded clip, ROI and two GPU snapshots. No asset mutations."""
from pathlib import Path
from collections import deque
import cv2
import json
import numpy as np

root = Path(__file__).resolve().parents[2]
out = root / 'Deliverables/V18'
work = root / '_tmp_work/V18'
report = {}

def readback(mode,file='cache.json'):
    cache = json.loads((work/mode/file).read_text())
    a = np.asarray(cache.pop('samples'))
    g = a[a[:,1]>100]
    p = a[a[:,1]<100]
    visible = p[p[:,6]>.25]
    def bins(points):
        return np.floor(points[:,2:4]/5).astype(int)
    bed = {}
    for key,row in zip(bins(g),g):
        bed.setdefault(tuple(key),[]).append(row[4])
    shared = {}
    for key,row in zip(bins(visible),visible):
        key=tuple(key)
        if key in bed:
            shared.setdefault(key,[]).append(row)
    gaps = [(max(r[4] for r in rows)-max(bed[key]),key)
            for key,rows in shared.items() if len(rows)>=4 and len(bed[key])>=2]
    height,key=max(gaps)
    cache.update(stride=23,bed_age_range_s=[float(g[:,0].min()),float(g[:,0].max())],
                 bed_alpha_min=float(g[:,6].min()),plume_count=cache['instances']-cache['bed'],
                 plume_alpha_medians_30ms={str(t):float(np.median(p[np.abs(p[:,0]-t)<.03,6]))
                                          for t in [3.,3.8,4.6,5.4,6.1]},
                 plume_sprite_size_cm=[float(p[:,7].min()),float(p[:,7].max())],
                 returning_above_25cm=int(((visible[:,4]>25)&(visible[:,5]<-2)).sum()),
                 rising_above_25cm=int(((visible[:,4]>25)&(visible[:,5]>2)).sum()),
                 peak_height_over_bed_cm=round(float(height),2),
                 peak_bin_lower_xy_cm=[int(i*5) for i in key],
                 overlapping_bins_over_75cm=sum(bool(v>75) for v,k in gaps))
    return cache

def roi(image):
    return image[140:940,110:700]

def shadows(image):
    rgb=roi(image).max(2)
    return dict(zero=int((rgb==0).sum()),dark=int((rgb<=5).sum()),p05=int(np.percentile(rgb,5)))

for mode in ('grey','color'):
    report[mode]=readback(mode)
    report[mode]['front']=shadows(cv2.imread(str(out/(mode+'_front.png'))))

for frame in (119,239):
    report['color_frame_%04d'%frame]=readback('color','cache_%04d.json'%frame)

def temporal(path):
    stream=cv2.VideoCapture(str(path))
    history=deque(maxlen=10)
    names=['roi','calm']
    delta={name:{1:[],10:[]} for name in names}
    measured=[]
    while True:
        ok,frame=stream.read()
        if not ok: break
        measured.append(shadows(frame))
        regions=[roi(frame).copy(),frame[795:895,132:232].copy()]
        for k in [1,10]:
            if len(history)>=k:
                for name,current,previous in zip(names,regions,history[-k]):
                    delta[name][k].append(float(cv2.absdiff(current,previous).mean()))
        history.append(regions)
    stream.release()
    assert len(measured)==360
    result={}
    for name,values in delta.items():
        d1,d10=[np.mean(values[k]) for k in (1,10)]
        result[name]=dict(d1=round(float(d1),4),d10=round(float(d10),4),
                          ratio=round(float(d1/d10),4))
    result['worst_zero']=max(x['zero'] for x in measured)
    result['lowest_p05']=min(x['p05'] for x in measured)
    return result

for version in ('V17','V18'):
    report[version]=temporal(out.parent/version/(version+'_3x4_60fps.mp4'))
(out/'checks.json').write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(report,indent=2))
