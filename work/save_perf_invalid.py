import json,re,pathlib
p=pathlib.Path('work/perf_timings8000_now.out').read_text()
vals=[]
for m in re.finditer(r'"frameMs":\s*([0-9.]+),\s*"gameThreadMs":\s*([0-9.]+),\s*"renderThreadMs":\s*([0-9.]+),\s*"rhiThreadMs":\s*([0-9.]+),\s*"gpuMs":\s*([0-9.]+)',p): vals.append({'frameMs':float(m.group(1)),'gameThreadMs':float(m.group(2)),'renderThreadMs':float(m.group(3)),'rhiThreadMs':float(m.group(4)),'gpuMs':float(m.group(5))})
out={'samples':vals,'sample_count':len(vals),'authoritative':False,'gate':'UNVERIFIED','reason':'Stats bridge reports quantized 333.333 ms frame and gameThreadMs 1490 ms in editor harness. This is the known invalid harness/runtime context and cannot certify Research_08 performance.'}
pathlib.Path('Codex_UE59_Harness/CurlContinuum_Research_07/performance_invalid_harness_20261221.json').write_text(json.dumps(out,indent=2))
