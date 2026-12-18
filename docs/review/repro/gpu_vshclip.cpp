#include "Vgpu.h"
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <vector>
static Vgpu g;
constexpr int W=240,H=160;
static void tick(){ g.clk=1; g.eval(); g.clk=0; g.eval(); }
static void die(const char*m){ fprintf(stderr,"FAIL: %s\n",m); exit(1); }
static uint32_t ins(int op,int rd,int ra,int rb,int rc){ return ((uint32_t)op<<20)|((uint32_t)rd<<15)|((uint32_t)ra<<10)|((uint32_t)rb<<5)|(uint32_t)rc; }
static void pwrite(int addr,uint32_t w){ g.sh_uwe=0; g.sh_pwe=1; g.sh_paddr=addr; g.sh_pdata=w&0xffffff; tick(); g.sh_pwe=0; g.sh_paddr=0; g.sh_pdata=0; }
static void uwrite(int idx,long long val){ g.sh_pwe=0; g.sh_uwe=1; g.sh_uaddr=idx; g.sh_udata=((uint32_t)val)&0xffffff; tick(); g.sh_uwe=0; g.sh_uaddr=0; g.sh_udata=0; }
static int readpx(int x,int y){ g.read_x=x; g.read_y=y; tick(); return g.read_pixel; }
static std::vector<int> grab(){ std::vector<int> a(W*H); for(int y=0;y<H;y++)for(int x=0;x<W;x++) a[y*W+x]=readpx(x,y); return a; }
static void upload_vertex_prog(){
  int pc=0;
  auto E=[&](int op,int rd,int ra,int rb,int rc){ pwrite(pc++,ins(op,rd,ra,rb,rc)); };
  for(int r=0;r<4;r++){
    E(4,8+r,0,16+r*4,0);
    E(5,8+r,1,16+r*4+1,8+r);
    E(5,8+r,2,16+r*4+2,8+r);
    E(5,8+r,3,16+r*4+3,8+r);
  }
  E(4,12,2,5,0); E(3,12,4,12,0); E(6,12,12,6,0); E(7,12,12,4,0); E(8,0,0,0,0);
}
static void upload_uniforms(const long long m[16]){
  uwrite(0,255*4096); uwrite(1,20*4096); uwrite(2,0); uwrite(3,2048);
  for(int i=0;i<16;i++) uwrite(4+i,m[i]);
}
static void setM(const long long m[16]){
  g.m00=(uint32_t)(m[0]&0x3FFFF);g.m01=(uint32_t)(m[1]&0x3FFFF);g.m02=(uint32_t)(m[2]&0x3FFFF);g.m03=(uint32_t)(m[3]&0x3FFFF);
  g.m10=(uint32_t)(m[4]&0x3FFFF);g.m11=(uint32_t)(m[5]&0x3FFFF);g.m12=(uint32_t)(m[6]&0x3FFFF);g.m13=(uint32_t)(m[7]&0x3FFFF);
  g.m20=(uint32_t)(m[8]&0x3FFFF);g.m21=(uint32_t)(m[9]&0x3FFFF);g.m22=(uint32_t)(m[10]&0x3FFFF);g.m23=(uint32_t)(m[11]&0x3FFFF);
  g.m30=(uint32_t)(m[12]&0x3FFFF);g.m31=(uint32_t)(m[13]&0x3FFFF);g.m32=(uint32_t)(m[14]&0x3FFFF);g.m33=(uint32_t)(m[15]&0x3FFFF);
}
static void setV(const long long v[9]){
  g.v0x=(uint32_t)(v[0]&0x3FFFF);g.v0y=(uint32_t)(v[1]&0x3FFFF);g.v0z=(uint32_t)(v[2]&0x3FFFF);
  g.v1x=(uint32_t)(v[3]&0x3FFFF);g.v1y=(uint32_t)(v[4]&0x3FFFF);g.v1z=(uint32_t)(v[5]&0x3FFFF);
  g.v2x=(uint32_t)(v[6]&0x3FFFF);g.v2y=(uint32_t)(v[7]&0x3FFFF);g.v2z=(uint32_t)(v[8]&0x3FFFF);
}
static void draw(bool clear,int col,bool xf,bool vsh,bool clp,bool hold_clp,int la,int lb,int lc,bool smooth){
  g.clear=clear?1:0; g.xform_en=xf?1:0; g.color=col;
  g.ax=0;g.ay=0;g.bx=0;g.by=0;g.cx=0;g.cy=0;
  g.depth=500;g.depth_b=500;g.depth_c=500;g.smooth_en=smooth?1:0;
  g.light_a=la;g.light_b=lb;g.light_c=lc;
  g.vsh_en=vsh?1:0; g.vsh_entry=0; g.fsh_en=0; g.fsh_entry=0;
  g.tex_en=0; g.tex_base=0; g.tex_log2=5; g.tex_wrap=0; g.tex_bilinear=0;
  g.blend_en=0; g.alpha=15; g.clip_en=clp?1:0;
  g.uw_a=0;g.uw_b=0;g.uw_c=0;g.vw_a=0;g.vw_b=0;g.vw_c=0;g.iw_a=0;g.iw_b=0;g.iw_c=0;
  g.start=1; tick(); g.start=0; g.clear=0; g.color=0;
  if(!hold_clp){ g.xform_en=0; g.vsh_en=0; g.clip_en=0; }
  int n=0; while(!g.done){ if(!g.busy && ++n>1000000) die("timeout/early"); if(++n>3000000) die("timeout"); tick(); }
  if(g.busy) die("busy after done");
  g.xform_en=0; g.vsh_en=0; g.clip_en=0;
}
int main(){
  g.reset=1; tick(); g.reset=0;
  long long m[16]={0};
  m[0]=4096; m[5]=4096; m[10]=4096; m[15]=512; // x=vx,y=vy,w=vx+512
  m[12]=4096; // m30=1.0 -> w = vx + 512
  long long v[9]={-1024,0,0, 1024,-512,0, 1024,512,0};
  upload_uniforms(m); upload_vertex_prog(); setM(m); setV(v);
  // fixed xform + clip, hold config
  draw(true,0x101820,false,false,false,true,255,255,255,false);
  draw(false,0x37b6ff,true,false,true,true,255,255,255,false);
  auto A=grab();
  // vsh + clip, hold config
  draw(true,0x101820,false,false,false,true,255,255,255,false);
  draw(false,0x37b6ff,true,true,true,true,255,255,255,false);
  auto B=grab();
  int mis=0; int drawnA=0,drawnB=0; int bg=((0x101820>>8)&0xf800)|((0x101820>>5)&0x7e0)|((0x101820>>3)&31);
  for(int i=0;i<W*H;i++){ if(A[i]!=B[i]) mis++; if(A[i]!=bg) drawnA++; if(B[i]!=bg) drawnB++; }
  printf("vsh+clip vs fixed+clip (held): mismatches=%d drawnA=%d drawnB=%d\n",mis,drawnA,drawnB);
  // deassert style (clip_test style): fixed vs vsh (clip_en cleared after start)
  draw(true,0x101820,false,false,false,true,255,255,255,false);
  draw(false,0x37b6ff,true,false,true,false,255,255,255,false);
  auto C=grab();
  draw(true,0x101820,false,false,false,true,255,255,255,false);
  draw(false,0x37b6ff,true,true,true,false,255,255,255,false);
  auto D=grab();
  mis=0; for(int i=0;i<W*H;i++) if(C[i]!=D[i]) mis++;
  printf("vsh+clip vs fixed+clip (deasserted): mismatches=%d\n",mis);
  // samples
  for(int i=0;i<W*H && i<3;i++){}
  return 0;
}
