from PIL import Image,ImageDraw,ImageFilter,ImageFont
import numpy as np, math, random, pathlib
P=pathlib.Path(__file__).parent
rng=np.random.default_rng(77); random.seed(77)
def metal(w,h,base,radial=False):
 y,x=np.mgrid[:h,:w]; nx=(x-w/2)/(w/2); ny=(y-h/2)/(h/2); r=np.hypot(nx,ny); theta=np.arctan2(ny,nx)
 v=(rng.normal(0,5,(h,w))+rng.normal(0,2,(h,1)))
 if radial: v+=19*np.cos(theta*2+.6)+9*np.cos(r*420)+5*np.sin(r*910)+15*(1-r)
 else: v+=24*np.exp(-((nx+.12)**2+ny**2)*2)-18*r+6*np.sin(x*.006+y*.002)
 return Image.fromarray(np.uint8(np.clip(np.array(base)[None,None,:]+v[:,:,None],0,255)), 'RGB').convert('RGBA')
def aged(im,amount=1):
 d=ImageDraw.Draw(im,'RGBA'); w,h=im.size
 for i in range(int(w*h/1400*amount)):
  x=random.randrange(w); y=random.randrange(h); n=random.choice([1,1,2,3]); d.ellipse((x,y,x+n,y+n),fill=random.choice([(91,55,26,100),(232,202,157,120),(54,32,18,80)]))
 for i in range(int(95*amount)):
  x=random.randrange(w); y=random.randrange(h); n=random.randrange(3,60); d.line((x,y,x+n,y+random.randrange(-10,11)), fill=(235,216,185,90),width=1)
 return im
im=aged(metal(3200,1800,(159,132,107)),1.6); d=ImageDraw.Draw(im); d.rounded_rectangle((12,12,3187,1787),radius=52,outline='#32271f',width=22); d.rounded_rectangle((29,29,3170,1770),radius=40,outline='#e3ba8c',width=5)
for x,y in [(67,67),(3133,67),(67,1733),(3133,1733)]:
 d.ellipse((x-25,y-25,x+25,y+25),fill='#30251c',outline='#e0b48b',width=4); d.line((x-13,y-13,x+13,y+13),fill='#b5a28d',width=6); d.line((x-13,y+13,x+13,y-13),fill='#b5a28d',width=6)
bottom=aged(metal(3100,420,(52,43,35))); mask=Image.new('L',bottom.size); ImageDraw.Draw(mask).rounded_rectangle((0,0,3099,419),radius=32,fill=255); im.paste(bottom,(50,1325),mask); d=ImageDraw.Draw(im); d.rounded_rectangle((50,1325,3150,1745),radius=32,outline='#d3b18d',width=5); im.save(P/'panel.png')
for name,base in [('knob',(79,65,52)),('large',(153,128,100)),('reel',(140,108,76))]:
 s=768 if name=='large' else 512; im=aged(metal(s,s,base,True),.4); d=ImageDraw.Draw(im); c=s//2
 if name=='reel':
  for a in range(0,360,120): d.pieslice((35,35,s-35,s-35),a+12,a+89,fill='#271e19')
  d.ellipse((c-55,c-55,c+55,c+55),fill='#b79976',outline='#31241b',width=8);d.ellipse((c-19,c-19,c+19,c+19),fill='#291f19')
 for i,col in [(3,'#211a15'),(10,'#b79672'),(17,'#403026'),(24,'#d7b48a')]:d.ellipse((i,i,s-1-i,s-1-i),outline=col,width=5)
 mask=Image.new('L',(s,s)); ImageDraw.Draw(mask).ellipse((1,1,s-2,s-2),fill=255); im.putalpha(mask);im.save(P/(name+'.png'))
im=Image.new('RGBA',(3200,480));d=ImageDraw.Draw(im)
for x in range(0,3200,3):
 decay=math.exp(-x/580); amp=(random.random()**2)*220*decay+random.random()*5;d.line((x,240-amp,x,240+amp),fill=(34,27,21,210),width=3)
for x in range(2000,3200,5):
 for j in range(5):
  y=random.randrange(480); p=(x-1900)/1300
  if random.random()<p:d.ellipse((x,y,x+random.randrange(2,12),y+random.randrange(2,9)),fill=(34,27,21,170))
for x in range(2300,3200,145):
 for y in (10,430):d.rounded_rectangle((x,y,x+53,y+39),radius=7,fill=(227,195,160,130))
im.save(P/'wave.png')
im=metal(1200,320,(29,22,17));d=ImageDraw.Draw(im);d.rounded_rectangle((3,3,1196,316),radius=26,outline='#c39a6f',width=6);d.rounded_rectangle((15,15,1184,304),radius=21,outline='#120e0b',width=12); im.save(P/'window.png')
im=metal(600,150,(42,32,24));d=ImageDraw.Draw(im);d.rounded_rectangle((3,3,596,146),radius=16,outline='#b58c61',width=5);d.rounded_rectangle((12,12,587,137),radius=12,outline='#130f0a',width=3);im.save(P/'button.png')
