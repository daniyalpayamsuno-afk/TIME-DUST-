from PIL import Image,ImageDraw,ImageFont
from pathlib import Path
import math
p=Path(__file__).parent
im=Image.open(p/'panel.png').resize((1600,900));d=ImageDraw.Draw(im)
def font(s):return ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSerif.ttf',s)
def txt(t,x,y,s,c='#291d14'):d.text((x,y),t,font=font(s),fill=c,anchor='mm')
def put(n,x,y,w,h):
 a=Image.open(p/(n+'.png')).resize((w,h),Image.Resampling.LANCZOS);im.paste(a,(x,y),a)
def button(t,x,y,w,h):put('button',x,y,w,h);txt(t,x+w/2,y+h/2,18,'#f3d9b8')
def knob(x,y,r,v,n):
 put(n,x-r,y-r,r*2,r*2);a=math.pi*1.25+math.pi*1.5*v
 for j in range(31):
  b=math.pi*1.25+math.pi*1.5*j/30;d.line((x+math.sin(b)*r*1.07,y-math.cos(b)*r*1.07,x+math.sin(b)*r*1.15,y-math.cos(b)*r*1.15),fill='#35271d',width=2 if j%5==0 else 1)
 d.line((x+math.sin(a)*r*.60,y-math.cos(a)*r*.60,x+math.sin(a)*r*.88,y-math.cos(a)*r*.88),fill='#ffb052',width=4)
put('wave',18,212,1564,240);txt('D.A PRODUCTION',172,80,26);txt('T I M E  D U S T',745,58,68);txt('P R O G R E S S I V E   T A P E   D E T E R I O R A T I O N',745,115,17)
for t,x,y,w,h in [('PRESET BROWSER',120,153,320,55),('<',490,153,85,55),('Eroded Horizon',575,153,510,55),('>',1085,153,85,55),('A / B',1200,61,120,44),('Undo',1330,61,75,44),('Redo',1410,61,75,44),('Menu',1490,61,75,44),('STATIC',80,738,200,55),('120 s',320,738,155,55)]:button(t,x,y,w,h)
knob(800,425,176,.5,'large');txt('AGE',800,457,33);txt('50 %',800,491,25)
for x,t,v in zip([85,270,455,1010,1195,1380],['DUST','DRIFT','LOSS','WARMTH','TONE','MIX'],[.2,.25,.2,.3,.5,1]):
 knob(x+72,512,62,v,'knob');txt(t,x+72,599,25);txt('0' if t=='TONE' else f'{int(v*100)} %',x+72,630,22)
put('window',500,682,620,165);put('reel',548,692,145,145);put('reel',918,692,145,145);txt('MODE',180,708,23,'#f4d8b7');txt('EVOLVE TIME',395,708,23,'#f4d8b7');txt('OUTPUT',1227,708,23,'#f4d8b7');txt('0.0 dB',1227,766,24,'#f4d8b7');knob(1397,767,66,.667,'knob')
for c in range(2):
 for n in range(20):d.rounded_rectangle((1500+c*17,835-n*7,1512+c*17,840-n*7),radius=1,fill='#ffb14f' if n<12 else '#251a11')
im.convert('RGB').save(p.parent/'Documentation'/'Assembled-preview.jpg',quality=95)
