#include "../Source/Engine.h"
#include <iostream>
int main(){for(double sr:{44100.,48000.,96000.}){TapeEngine e;e.prepare(sr);for(int n=0;n<sr*2;n++){float x=std::sin(n*0.1f)*.5f;e.tick(n<sr?0:1);for(int c=0;c<2;c++){float y=e.process(c,x,1,1,1,1,0,1,1);if(!std::isfinite(y)||std::abs(y)>4)return 1;if(n<sr && n>e.latency && std::abs(y-std::sin((n-e.latency)*.1f)*.5f)>0.0001)return 2;}}}std::cout<<"Finite output and preserved-state delayed identity passed\n";}
