import json
j=json.load(open('H4_CurlVisual.json')); t=j['result']['structuredContent']; n=[x for x in t['nodes'] if 'CustomHlsl' in x.get('class','')][0]
h=n['custom_hlsl']
h=h.replace('float rr=(3+18*sc)*(0.18+0.82*(1-t))*sqrt(e);','float cross=(e-0.5)*2.0; float rr=(5+24*sc)*(0.30+0.70*(1-t))*sqrt(e);')
h=h.replace('float cy2=cy+cos(ang)*rr; float cz2=max(6,cz+sin(ang)*rr*0.7);','float cy2=cy+cos(ang)*rr + cross*(2.8+5.5*sc)*(1.0-t); float cz2=max(6,cz+sin(ang)*rr*0.7 + cross*(2.4+4.5*sc)*(1.0-t));')
h=h.replace('float sz=lerp((2.2+2.6*sc)*(1-0.35*t),3.0+2.2*sc*(1-0.4*q),g);','float tipT=smoothstep(0.58,0.98,t); float sz=lerp((3.4+3.8*sc)*(1-0.15*t),4.2+3.2*sc*(1-0.18*q),g); sz*=lerp(1.0,0.16,tipT);')
# preserve pin mappings from graph links known
inputs=[{'name':'UID','type':'int','source_parameter':'Particles.UniqueID'},{'name':'Age','type':'float','source_parameter':'Particles.Age'},{'name':'Lifetime','type':'float','source_parameter':'Particles.Lifetime'}]
outputs=[{'name':'OutPosition','type':'position','target_parameter':'Particles.Position'},{'name':'OutSpriteSize','type':'vec2','target_parameter':'Particles.SpriteSize'},{'name':'OutColor','type':'color','target_parameter':'Particles.Color'}]
open('h4_refine_payload.json','w').write(json.dumps({'hlsl':h,'inputs':inputs,'outputs':outputs}));print(h)
