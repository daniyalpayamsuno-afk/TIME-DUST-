import json,pathlib
p=pathlib.Path(__file__).parent
cats=['Subtle Analog Aging','Lo-Fi & Nostalgia','Cinematic & Ambient','Damaged Archives','Experimental & Extreme']
names=[['Preserved Master','Silk Tape','Studio 1974','Velvet Vocal','Soft Piano','Warm Bass','Gentle Reel','Analog Strings','Golden Transients','Sunday Session'],['Dusty Memories','Old Cassette','Lost Analog','Midnight Keys','Tape Lullaby','Faded Strings','Analog Drizzle','Bedroom 1988','Rainy Mixtape','Nostalgic Keys'],['Eroded Horizon','Cinematic Archive','Warped Pad','Distant Cinema','Frozen Memory','Fading Orchestra','Moonlit Reel','Echoes of Summer','Dream Corridor','Silent Landscape'],['Worn Out Reel','Broken Broadcast','Abandoned Studio','Magnetic Scars','Forgotten Speech','Cracked Master','Tape Fatigue','Weathered Piano','Archive 1968','Last Recording'],['Decayed Signal','Time Collapse','Unstable Orbit','Dust Storm','Magnetic Ruins','Pitch Fracture','Disintegrating Loop','Ghost Transmission','End of Tape','Total Erosion']]
# age,dust,drift,loss,warmth,tone,mix,output,mode,time
rows=[]
for k,cat in enumerate(cats):
 for j,name in enumerate(names[k]):
  age=[[0,12,18,22,15,20,25,24,17,29],[35,52,43,48,38,55,61,44,58,50],[50,62,69,55,66,72,48,60,78,57],[74,85,78,89,80,93,76,82,88,91],[94,100,92,98,96,99,95,97,100,100]][k][j]
  dust=[5,18,33,50,68][k]+(j*13%31); drift=[6,20,35,48,65][k]+(j*17%34);loss=[2,10,15,48,65][k]+(j*19%30);warmth=15+(j*23+k*11)%76;tone=(-.1*k)+((j*7%11)-5)*.11;mix=100 if j%4 else 65;out=-round(k*.7+(j%3)*.4,1); mode=1 if (k>=2 and j in [3,6,9]) else 0;time=30+j*25
  if name=='Preserved Master':age=0;mix=100;out=0
  if name=='Eroded Horizon':age,dust,drift,loss,warmth,tone,mix,out,mode,time=50,20,25,20,30,0,100,0,0,120
  vals=[age/100,dust/100,drift/100,loss/100,warmth/100,round(tone,2),mix/100,out,mode,time]
  rows.append(dict(name=name,category=cat,values=vals))
(p/'factory.json').write_text(json.dumps(rows,indent=2));(p.parent/'Source'/'Factory.h').write_text('#pragma once\nstruct FactoryPreset { const char* name; const char* category; float v[10]; };\nstatic constexpr FactoryPreset factory[] = {\n'+''.join('{"%s","%s",{%s}},\n'%(r['name'],r['category'],','.join(str(v) for v in r['values'])) for r in rows)+'};\n')
