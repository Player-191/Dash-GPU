#include "Vclip.h"
#include "Vclip___024root.h"
#include <cstdio>
#include <cstdlib>
#include <cstdint>
static Vclip c;
static void tick(){ c.clk=1; c.eval(); c.clk=0; c.eval(); }
static void dump(const char*name, const VlWide<144>& lc, int n){
  printf("%s cnt=%d:",name,n);
  for(int t=0;t<n && t<12;t++){
    int base=t*12; printf(" t%d[",t);
    for(int vi=0;vi<3;vi++){
      int b=base+vi*4; uint32_t w0=lc[b],w1=lc[b+1];
      uint32_t sy=w0&0xffffffu, sx=((w0>>24)&0xffu)|((w1&0xffffu)<<8);
      if(sy&0x800000) sy|=0xff000000u; if(sx&0x800000) sx|=0xff000000u;
      printf("%s(%d,%d)",vi?",":"",(int)sx,(int)sy);
    }
    printf("]");
  }
  printf("\n");
}
int main(int argc,char**argv){
  c.reset=1; c.start=0; tick(); c.reset=0; tick();
  int64_t v[9]; for(int i=0;i<9;i++) v[i]=atoll(argv[i+1]);
  c.x0=(uint32_t)v[0]; c.y0=(uint32_t)v[1]; c.w0=(uint32_t)v[2];
  c.x1=(uint32_t)v[3]; c.y1=(uint32_t)v[4]; c.w1=(uint32_t)v[5];
  c.x2=(uint32_t)v[6]; c.y2=(uint32_t)v[7]; c.w2=(uint32_t)v[8];
  for(int k=0;k<3;k++){c.a0[k]=c.a1[k]=c.a2[k]=0;}
  c.start=1; tick(); c.start=0;
  auto rp=c.rootp; int cyc=1;
  while(!c.done && cyc<25){
    int st=rp->clip__DOT__st, pi=rp->clip__DOT__pi, idx=rp->clip__DOT__idx, lc=rp->clip__DOT__lc, ln=rp->clip__DOT__ln;
    printf("cyc %d st=%d pi=%d idx=%d lc=%d ln=%d | ",cyc,st,pi,idx,lc,ln);
    dump("lcur",rp->clip__DOT__lcur,lc);
    printf("           "); dump("lnext",rp->clip__DOT__lnext,ln);
    tick(); cyc++;
  }
  printf("done ntri=%d\n",(int)c.ntri);
  return 0;
}
