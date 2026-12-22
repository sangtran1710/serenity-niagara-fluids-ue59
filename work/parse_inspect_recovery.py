import json
j=json.load(open('work/inspect_latest.json'))
print(j.keys()); print(j.get('result',{}).keys()); print(str(j)[:2000])
