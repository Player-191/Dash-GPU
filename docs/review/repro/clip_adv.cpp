#include "Vclip.h"
#include <cstdio>
#include <cstdlib>
#include <cstdint>
static Vclip c;
static void tick(){ c.clk=1; c.eval(); c.clk=0; c.eval(); }
static uint32_t wout(int idx){ return c.o_tri[idx]; }
int main(int argc,char**argv){
  c.reset=1; c.start=0; tick(); c.reset=0; tick();
  int64_t v[9];
  for(int i=0;i<9;i++) v[i]= (i+1<argc)? atoll(argv[i+1]) : 0;
  c.x0=(uint32_t)(v[0]&0xffffffffu); c.y0=(uint32_t)(v[1]&0xffffffffu); c.w0=(uint32_t)(v[2]&0xffffffffu);
  c.x1=(uint32_t)(v[3]&0xffffffffu); c.y1=(uint32_t)(v[4]&0xffffffffu); c.w1=(uint32_t)(v[5]&0xffffffffu);
  c.x2=(uint32_t)(v[6]&0xffffffffu); c.y2=(uint32_t)(v[7]&0xffffffffu); c.w2=(uint32_t)(v[8]&0xffffffffu);
  // attrs args optional 10.. : 5 fields per vertex, packed as {light,depth,iw,vw,uw}
  for(int k=0;k<3;k++){ c.a0[k]=0; c.a1[k]=0; c.a2[k]=0; }
  if(argc>=16){
    for(int vi=0;vi<3;vi++){
      uint64_t light=atoll(argv[10+vi*5]), depth=atoll(argv[11+vi*5]), iw=atoll(argv[12+vi*5]), vw=atoll(argv[13+vi*5]), uw=atoll(argv[14+vi*5]);
      auto &a = vi==0? c.a0 : (vi==1? c.a1 : c.a2);
      a[0]=(uint32_t)((uw&0xffffu)|((vw&0xffffu)<<16));
      a[1]=(uint32_t)((iw&0xffffu)|((depth&0xffffu)<<16));
      a[2]=(uint32_t)(light&0xffffu);
    }
  }
  c.start=1; tick(); c.start=0;
  int cycles=1;
  while(!c.done && cycles<1000){ tick(); cycles++; }
  printf("cycles=%d done=%d busy=%d ntri=%d\n",cycles,(int)c.done,(int)c.busy,(int)c.ntri);
  for(int t=0;t<(int)c.ntri && t<16;t++){
    printf("tri %d:\n",t);
    for(int vi=0;vi<3;vi++){
      int base=t*12+vi*4;
      uint32_t w0=wout(base), w1=wout(base+1), w2=wout(base+2), w3=wout(base+3);
      uint32_t sy=w0&0xffffffu, sx=((w0>>24)&0xffu)|((w1&0xffffu)<<8);
      if(sy&0x800000) sy|=0xff000000u; if(sx&0x800000) sx|=0xff000000u;
      uint32_t uw=w1>>16, vw=w2&0xffff, iw=w2>>16, depth=w3&0xffff, light=w3>>16;
      printf("  v%d xy=(%d,%d) attr light=%u depth=%u iw=%u vw=%u uw=%u\n",vi,(int)sx,(int)sy,light,depth,iw,vw,uw);
    }
  }
  return 0;
}
