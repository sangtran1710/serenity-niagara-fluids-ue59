import json
raw=open('work/create_tip_analysis_continuation.out',encoding='utf-8').read(); o=json.loads(raw); x=o['result']['content'][0]['text']; d=json.loads(x); print(d.get('analysis_id'))
