// Plays pure tones through the pad cutter: everything that is not the tone is dirt.
#include "../Source/Engine/Analysis.h"
#include <cmath>
#include <cstdio>
#include <algorithm>
using namespace faceb;
// SNR of tones after renderPad : least squares fit of the expected frequencies
static double resid(const std::vector<float>&y,double sr,std::vector<double> f){ size_t a=y.size()/4,n=y.size()/2; double tot=0,left=0; const size_t W=4096; for(size_t w=a;w+W<a+n;w+=W){ std::vector<double> r(y.begin()+w,y.begin()+w+W); for(double v:r) tot+=v*v; for(int it=0;it<30;++it) for(double q:f){ double c=0,s=0; for(size_t i=0;i<W;++i){double p=6.283185307*q*i/sr; c+=r[i]*cos(p); s+=r[i]*sin(p);} c*=2./W; s*=2./W; for(size_t i=0;i<W;++i){double p=6.283185307*q*i/sr; r[i]-=c*cos(p)+s*sin(p);} } for(double v:r) left+=v*v; } return 10*log10(tot/left); }
int main(){ double worst=1e9; Record r; r.grid.bpm=90; double b=44100*60/90.; for(int i=0;i<50;++i) r.grid.beats.push_back(i*b); size_t N=(size_t)(50*b);
 std::vector<double> f={220,554.37,1318.5}; for(int k=0;k<4;++k)for(int c=0;c<2;++c){ auto&x=r.stems[k][c]; x.resize(N); for(size_t i=0;i<N;++i){ double v=0; for(double q:f) v+=.1*sin(6.283185307*q*i/44100.); x[i]=(float)(v/4);} } r.mix=r.stems[0];
 Chop c; c.startBeat=8; c.beats=8;
 for(double sr:{44100.,48000.}) for(double bpm:{90.,91.,100.,120.,75.,140.}) for(double st:{0.,-3.,4.}){ RenderSettings s; s.bpm=bpm;s.sampleRate=sr;s.semitones=st; auto p=renderPad(r,c,s); std::vector<float> m(p.length); for(int i=0;i<p.length;++i) for(int k=0;k<4;++k) m[i]+=p.stems[k][0][i]; auto g=f; for(auto&q:g) q*=pow(2,st/12); double q_=0; float pk=0; for(float v:m) pk=std::max(pk,std::abs(v)); printf("sr %.0f bpm %.0f st %.0f : clean %.1f dB peak %.3f\n",sr,bpm,st,(q_=resid(m,sr,g)),pk); worst=std::min(worst,q_);}  printf("worst %.1f dB\n%s\n",worst,worst>45?"PURE":"FAIL: dirty"); return worst>45?0:1; }
