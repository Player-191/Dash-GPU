#include "Vgpu.h"
#include <cstdio>
#include <cstdint>
#include <cstdlib>
static Vgpu g;
constexpr int W=1280,H=720;
static void tick(){ g.clk=1; g.eval(); g.clk=0; g.eval(); }
static int pack(int c){return ((c>>8)&0xf800)|((c>>5)&0x7e0)|((c>>3)&31);}
static int readpx(int x,int y){ g.read_x=x; g.read_y=y; tick(); return g.read_pixel; }
static void setv(int i,int x,int y,int z){
  uint32_t ux=x&0x3ffffu, uy=y&0x3ffffu, uz=z&0x3ffffu;
  switch(i){case 0:g.v0x=ux;g.v0y=uy;g.v0z=uz;break;case 1:g.v1x=ux;g.v1y=uy;g.v1z=uz;break;default:g.v2x=ux;g.v2y=uy;g.v2z=uz;}
}
int main(){
  g.reset=1; tick(); g.reset=0;
  g.m00=131071; g.m01=0; g.m02=131071; g.m03=0;
  g.m10=0; g.m11=4096; g.m12=0; g.m13=0;
  g.m20=0; g.m21=0; g.m22=0; g.m23=0;
  g.m30=0; g.m31=0; g.m32=0; g.m33=256;
  setv(0,100000,-200,109711);
  setv(1,100000,0,109718);
  setv(2,100000,200,109723);
  g.clear=1; g.start=1; tick(); g.start=0; g.clear=0;
  int n=0; while(!g.done){ if(!g.busy && ++n>5000000){fprintf(stderr,"timeout busy=%d\n",(int)g.busy);return 1;} if(++n>5000000) return 1; tick(); }
  g.clear=1;g.color=0x101820;g.start=1;tick();g.start=0;g.clear=0;g.color=0;
  n=0; while(!g.done){ if(!g.busy && ++n>5000000) return 1; if(++n>5000000) return 1; tick(); }
  // draw triangle with xform+clip; color 0x37b6ff
  g.clear=0; g.color=0x37b6ff; g.xform_en=1; g.clip_en=1; g.smooth_en=0; g.depth=500; g.tex_en=0; g.blend_en=0;
  g.start=1; tick(); g.start=0;
  n=0; while(!g.done){ if(!g.busy && ++n>5000000) return 1; if(++n>5000000) return 1; tick(); }
  g.xform_en=0;g.clip_en=0;g.color=0;
  int bg=pack(0x101820), fg=pack(0x37b6ff); int cnt=0, minx=W,maxx=-1,miny=H,maxy=-1;
  for(int y=0;y<H;y++)for(int x=0;x<W;x++){ int p=readpx(x,y); if(p==fg){cnt++; if(x<minx)minx=x;if(x>maxx)maxx=x;if(y<miny)miny=y;if(y>maxy)maxy=y;} }
  printf("draw pixels=%d bbox=(%d,%d)-(%d,%d) (expected 0: true screen x ~16,777,xxx outside 1280 viewport)\n",cnt,minx,miny,maxx,maxy);
  return 0;
}
