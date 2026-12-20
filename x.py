import json
j=json.load(open('mcp_list.json'))
print([x['name'] for x in j['result']['tools']])
