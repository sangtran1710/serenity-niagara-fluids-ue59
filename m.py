import json,glob
for f in glob.glob('Deliverables/*Carrier*/*Manifest.json')+glob.glob('Deliverables/ThreeRibbon_Test2/*Manifest.json'):
 j=json.load(open(f)); print(f,j.get('summary_metrics'))
