from pathlib import Path
p=Path('Deliverables/V13/build_v13.py');s=p.read_text()
s=s.replace("if 'OutLife' not in g: g+='\\nOutLife=1.01;'", "")
s=s.replace("{'name':'OutLife','type':'float','target_parameter':'Particles.Lifetime'}", "")
s=s.replace("{\'name\':\'OutLife\',\'type\':\'float\',\'target_parameter\':\'Particles.Lifetime\'},", "")
s=s.replace("{\'name\':\'OutColor\',\'type\':\'color\',\'target_parameter\':\'Particles.Color\'},{\'name\':\'OutLife\',\'type\':\'float\',\'target_parameter\':\'Particles.Lifetime\'}", "{\'name\':\'OutColor\',\'type\':\'color\',\'target_parameter\':\'Particles.Color\'}")
# If still stale, replace exact substring
s=s.replace(",{'name':'OutLife','type':'float','target_parameter':'Particles.Lifetime'}","")
p.write_text(s)
print('OutLife count',s.count('OutLife'))
