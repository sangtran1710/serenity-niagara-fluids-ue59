from PIL import Image,ImageOps,ImageDraw
import glob,os
fs=glob.glob('Deliverables/Reference_Video_Thumbs/*'); ims=[]
for f in fs:
 im=Image.open(f).convert('RGB'); im.thumbnail((220,260)); c=Image.new('RGB',(240,300),'white'); c.paste(im,((240-im.width)//2,10)); ImageDraw.Draw(c).text((5,275),os.path.basename(f)[:32],fill='black'); ims.append(c)
out=Image.new('RGB',(240*3,300*((len(ims)+2)//3)),'#ddd')
for i,im in enumerate(ims): out.paste(im,((i%3)*240,(i//3)*300))
out.save('Deliverables/Reference_Video_Thumbs/contact.jpg')
