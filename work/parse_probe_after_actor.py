import json
s=open('work/probe08_after_actor_capture.out').read(); j=json.loads(s); t=j['result']['content'][0]['text']; x=json.loads(t); print(json.dumps(x,indent=2)[:12000])
