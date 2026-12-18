#include "Vgpu.h"
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cmath>
#include <vector>
#include <algorithm>
static Vgpu g;
constexpr int W=240,H=160;
static void tick(){ g.clk=1; g.eval(); g.clk=0; g.eval(); }
static void die(const char*m){ fprintf(stderr,"FAIL: %s\n",m); exit(1); }
static uint32_t ins(int op,int rd,int ra,int rb,int rc){ return ((uint32_t)op<<20)|((uint32_t)rd<<15)|((uint32_t)ra<<10)|((uint32_t)rb<<5)|(uint32_t)rc; }
static void pwrite(int addr,uint32_t w){ g.sh_uwe=0; g.sh_pwe=1; g.sh_paddr=addr; g.sh_pdata=w&0xffffff; tick(); g.sh_pwe=0; g.sh_paddr=0; g.sh_pdata=0; }
static int readpx(int x,int y){ g.read_x=x; g.read_y=y; tick(); return g.read_pixel; }
static std::vector<int> grab(){ std::vector<int> a(W*H); for(int y=0;y<H;y++)for(int x=0;x<W;x++) a[y*W+x]=readpx(x,y); return a; }
static void draw(bool clear,int col,int ax,int ay,int bx,int by,int cx,int cy,bool xf,bool vsh,bool fsh,int fsh_e,int la,int lb,int lc,int smooth){
  g.clear=clear?1:0; g.xform_en=xf?1:0; g.color=col;
  g.ax=ax;g.ay=ay;g.bx=bx;g.by=by;g.cx=cx;g.cy=cy;
  g.depth=500;g.depth_b=500;g.depth_c=500;g.smooth_en=smooth?1:0;
  g.light_a=la;g.light_b=lb;g.light_c=lc;
  g.vsh_en=vsh?1:0; g.vsh_entry=0; g.fsh_en=fsh?1:0; g.fsh_entry=fsh_e;
  g.tex_en=0; g.tex_base=0; g.tex_log2=5; g.tex_wrap=0; g.tex_bilinear=0;
  g.blend_en=0; g.alpha=15; g.clip_en=0;
  g.uw_a=0;g.uw_b=0;g.uw_c=0;g.vw_a=0;g.vw_b=0;g.vw_c=0;g.iw_a=0;g.iw_b=0;g.iw_c=0;
  g.start=1; tick(); g.start=0; g.clear=0; g.color=0; g.xform_en=0; g.vsh_en=0; g.fsh_en=0;
  int n=0; while(!g.done){ if(!g.busy && ++n>1000000) die("timeout/early"); if(++n>2000000) die("timeout"); tick(); }
  if(g.busy) die("busy after done");
}
int main(){
  g.reset=1; tick(); g.reset=0;
  // fragment program entry 32: mov r8,r0; mov r9,r0; mov r10,r0; halt  (output light as gray)
  int pc=32; pwrite(pc++,ins(1,8,0,0,0)); pwrite(pc++,ins(1,9,0,0,0)); pwrite(pc++,ins(1,10,0,0,0)); pwrite(pc++,ins(8,0,0,0,0));
  // fixed path reference: white triangle, smooth light ramp
  draw(true,0x101820,0,0,0,0,0,0,false,false,false,0,0,0,0,false);
  draw(false,0xffffff,20,20,220,20,220,140,false,false,false,0,0,255,0,true);
  auto ref=grab();
  // same with fragment shader pass-through of light
  draw(true,0x101820,0,0,0,0,0,0,false,false,false,0,0,0,0,false);
  draw(false,0xffffff,20,20,220,20,220,140,false,false,true,32,0,255,0,true);
  auto got=grab();
  int mis=0; for(int i=0;i<W*H;i++) if(ref[i]!=got[i]) mis++;
  printf("FSH light vs fixed: mismatches=%d / %d\n",mis,W*H);
  int shown=0;
  for(int y=0;y<H && shown<12;y++) for(int x=0;x<W && shown<12;x++){
    int i=y*W+x; if(ref[i]!=got[i]){ printf("  (%d,%d): fixed=%04x fsh=%04x\n",x,y,ref[i],got[i]); shown++; }
  }
  // row sample around middle
  printf("row y=50 x=30..50 fixed:"); for(int x=30;x<=50;x++) printf(" %04x",ref[50*W+x]); printf("\n");
  printf("row y=50 x=30..50 fsh  :"); for(int x=30;x<=50;x++) printf(" %04x",got[50*W+x]); printf("\n");
  printf("row y=50 x=51..71 fsh  :"); for(int x=51;x<=71;x++) printf(" %04x",got[50*W+x]); printf("\n");
  // count unique values
  std::vector<int> uv=got; std::sort(uv.begin(),uv.end()); uv.erase(std::unique(uv.begin(),uv.end()),uv.end());
  printf("unique colours fsh=%zu (fixed=",uv.size());
  std::vector<int> ur=ref; std::sort(ur.begin(),ur.end()); ur.erase(std::unique(ur.begin(),ur.end()),ur.end());
  printf("%zu)\n",ur.size());
  return 0;
}
