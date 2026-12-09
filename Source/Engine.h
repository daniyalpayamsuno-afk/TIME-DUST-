#pragma once
#include <cmath>
#include <algorithm>
#include <array>
#include <vector>
#include <cstdint>
struct TapeEngine {
 struct Channel {std::vector<float> line; int pos=0; float lp=0, bass=0, noise=0, drop=1, target=1, drift=0; int remaining=0; uint32_t rng=1;};
 std::array<Channel,2> ch; double sr=48000, phase=0; float age=0; int latency=0;
 static float random(Channel& c){c.rng ^= c.rng<<13; c.rng ^= c.rng>>17; c.rng ^= c.rng<<5; return float(c.rng)/4294967295.f;}
 void prepare(double rate){sr=rate; latency=int(sr*.018); phase=0; age=0; for(int i=0;i<2;++i){ch[i]=Channel{};ch[i].rng=1234567u+987654u*i;ch[i].line.assign(int(sr*.07)+8,0);}}
 void tick(float a){age+=(a-age)*float(1-std::exp(-1/(sr*.035))); phase+=1/sr; if(phase>10000)phase-=10000;}
 float process(int i,float x,float dust,float drift,float loss,float warmth,float tone,float mix,float gain){auto& c=ch[i]; const float a=age; c.line[c.pos]=x; auto read=[&](float d){float p=float(c.pos)-d; while(p<0)p+=float(c.line.size()); int k=int(p); float f=p-k; return c.line[k%c.line.size()]*(1-f)+c.line[(k+1)%c.line.size()]*f;}; float dry=read(float(latency)); c.drift+=.0006f*(random(c)*2-1-c.drift); float speed=drift*a*a*float(.0028*std::sin(phase*6.283*.48+i*.13)+.00031*std::sin(phase*6.283*6.8)+.004*c.drift); float y=read(float(latency)+float(sr)*speed); c.pos=(c.pos+1)%int(c.line.size()); float fc=std::min(float(sr*.45), 20000.f*std::pow(.085f,a*a)*std::pow(2.f,tone)); float alpha=1-std::exp(-6.2831853f*fc/float(sr)); c.lp+=alpha*(y-c.lp); c.bass+=(1-std::exp(-6.2831853f*140/float(sr)))*(c.lp-c.bass); y=c.lp+.16f*a*warmth*c.bass; float drive=1+3*a*warmth; y=std::tanh(y*drive)/drive; y*=1+.45f*a*warmth; if(c.remaining>0){if(--c.remaining==0)c.target=1;}else if(random(c)<float((.2+6*a*a*a)*loss*a/sr)){c.target=1-.92f*loss*a*(.4f+.6f*random(c));c.remaining=int(sr*(.018+.25*random(c)));} c.drop+=(c.target-c.drop)*float(1-std::exp(-1/(sr*.008))); c.noise+=.35f*(random(c)*2-1-c.noise); y=y*c.drop+(c.noise+.3f*(random(c)*2-1))*.012f*dust*a*a; return (dry+(y-dry)*mix*std::min(1.f,a*12))*gain; }
};
