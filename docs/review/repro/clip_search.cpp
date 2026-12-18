#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <random>
#include <vector>
using namespace std;
static const int W=240,H=160,WMIN=256;
static inline int32_t s32(int64_t v){ uint32_t u=(uint32_t)v; return (int32_t)u; }
static inline int32_t s24(int64_t v){ uint32_t u=(uint32_t)v & 0xffffffu; return (u&0x800000)?(int32_t)(u|0xff000000u):(int32_t)u; }
static inline int64_t tdiv(int64_t a,int64_t b){ int64_t q=llabs(a)/llabs(b); return ((a<0)!=(b<0))?-q:q; }
struct V3{int32_t X,Y,W;};
static V3 hv_cross(const V3&A,const V3&B){
  int64_t dA=(int64_t)A.W-WMIN, dB=(int64_t)B.W-WMIN, den=dA-dB;
  int64_t tq=tdiv(dA*65536,den), lb=tdiv(tq*B.W,256);
  int64_t X=A.X+(((int64_t)B.X-A.X)*tq>>16);
  int64_t Y=A.Y+(((int64_t)B.Y-A.Y)*tq>>16);
  return {(int32_t)s32(X),(int32_t)s32(Y),WMIN};
}
static int near_clip(V3 in[3], V3 out[2][3]){
  int inn[3]; for(int i=0;i<3;i++) inn[i]=in[i].W>=WMIN;
  int n=0; V3 p[4];
  for(int i=0;i<3;i++){ int j=(i+1)%3;
    if(inn[i]){ p[n++]=in[i]; if(!inn[j]) p[n++]=hv_cross(in[i],in[j]); }
    else if(inn[j]) p[n++]=hv_cross(in[i],in[j]);
  }
  if(n<3) return 0;
  if(n==3){ out[0][0]=p[0]; out[0][1]=p[1]; out[0][2]=p[2]; return 1; }
  if(n==4){ out[0][0]=p[0]; out[0][1]=p[1]; out[0][2]=p[2]; out[1][0]=p[0]; out[1][1]=p[2]; out[1][2]=p[3]; return 2; }
  return 0;
}
struct P2{int32_t x,y;};
static P2 proj(V3 v){
  int64_t mx=llabs((int64_t)v.X), my=llabs((int64_t)v.Y);
  int64_t nx=mx*(W*128), ny=my*(H*128);
  int64_t Wv=v.W; if(Wv<=0) Wv=1;
  int64_t qx=(nx+(Wv>>1))/Wv, qy=(ny+(Wv>>1))/Wv;
  int64_t s8x=(int64_t)W*128 + (v.X<0?-qx:qx);
  int64_t s8y=(int64_t)H*128 - (v.Y<0?-qy:qy);
  P2 r; r.x=s24((s8x+128)>>8); r.y=s24((s8y+128)>>8); return r;
}
static inline int32_t s24p(int32_t v){ return s24(v); }
static inline int32_t dist(P2 v,int plane){
  switch(plane){case 0:return v.x; case 1:return s24((W-1)-v.x); case 2:return v.y; default:return s24((H-1)-v.y);}
}
static P2 cross2(P2 A,P2 B,int32_t dA,int32_t dB,int plane){
  int64_t den=(int64_t)dA-dB, dx=(int64_t)B.x-A.x, dy=(int64_t)B.y-A.y;
  int64_t xn=A.x + tdiv(dx*dA,den), yn=A.y + tdiv(dy*dA,den);
  if(plane==0) xn=0; if(plane==1) xn=W-1; if(plane==2) yn=0; if(plane==3) yn=H-1;
  return {(int32_t)s24(xn),(int32_t)s24(yn)};
}
struct Tri{P2 v[3];};
static int clip_sv(const Tri&t,int plane, Tri out[2]){
  int32_t d[3]; bool in[3]; for(int i=0;i<3;i++){ d[i]=dist(t.v[i],plane); in[i]=d[i]>=0; }
  P2 p[4]; int n=0;
  for(int i=0;i<3;i++){ int j=(i+1)%3;
    if(in[i]){ p[n++]=t.v[i]; if(!in[j]) p[n++]=cross2(t.v[i],t.v[j],d[i],d[j],plane); }
    else if(in[j]) p[n++]=cross2(t.v[i],t.v[j],d[i],d[j],plane);
  }
  if(n<3) return 0;
  if(n==3){ out[0]={{p[0],p[1],p[2]}}; return 1; }
  if(n==4){ out[0]={{p[0],p[1],p[2]}}; out[1]={{p[0],p[2],p[3]}}; return 2; }
  return 0;
}
static int viewport_count(const Tri start[], int nstart, int *overflow){
  vector<Tri> tris(start,start+nstart); int cs[4];
  for(int plane=0;plane<4;plane++){
    vector<Tri> nt;
    for(auto &t:tris){ Tri o[2]; int k=clip_sv(t,plane,o); for(int i=0;i<k;i++) nt.push_back(o[i]); if(nt.size()>12) *overflow=1; }
    tris.swap(nt); cs[plane]=tris.size();
  }
  return tris.size();
}
int main(int argc,char**argv){
  int maxit = argc>1?atoi(argv[1]):2000000;
  mt19937_64 rng(12345);
  int best=0;
  for(int it=0;it<maxit;it++){
    V3 in[3];
    // strategy: 2 inside, 1 outside (near clip -> quad) OR all inside (viewport-only)
    int mode=rng()%3;
    for(int i=0;i<3;i++){
      int64_t X=(int64_t)(rng()%16000001)-8000000;
      int64_t Y=(int64_t)(rng()%16000001)-8000000;
      int64_t W;
      if(mode==0) W=(int64_t)(rng()%2000)+256; // all inside
      else if(i==0) W=(int64_t)(rng()%3000)-2500; // outside one
      else W=(int64_t)(rng()%3000)+256;
      if(mode==2 && i==0) W=(int64_t)(rng()%3000)+256; // random
      in[i]={(int32_t)X,(int32_t)Y,(int32_t)W};
    }
    V3 nh[2][3]; int nn=near_clip(in,nh); if(!nn) continue;
    Tri ts[2]; for(int k=0;k<nn;k++) for(int i=0;i<3;i++) ts[k].v[i]=proj(nh[k][i]);
    int ov=0; int c=viewport_count(ts,nn,&ov);
    if(c>best){ best=c; printf("best %d near %d mode %d in=%d,%d,%d %d,%d,%d %d,%d,%d\n",c,nn,mode,in[0].X,in[0].Y,in[0].W,in[1].X,in[1].Y,in[1].W,in[2].X,in[2].Y,in[2].W); fflush(stdout); }
    if(ov || c>12){ printf("FOUND >12 c=%d nn=%d mode=%d\n",c,nn,mode); for(int i=0;i<3;i++) printf("%d %d %d\n",in[i].X,in[i].Y,in[i].W); return 0; }
  }
  printf("done best=%d\n",best); return 0;
}
