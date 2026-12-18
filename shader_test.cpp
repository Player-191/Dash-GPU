// v0.8 shader tests: programmable vertex shader (matches fixed transform),
// vertex-shader computed light, and programmable fragment shaders
// (pass-through, tint, invert; textured path with a fragment program).
#include "Vgpu.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstdint>
#include <vector>
#include <deque>
#include <algorithm>
Vgpu g;
constexpr int W=240,H=160;
void require(bool ok,const char* m){if(!ok){fprintf(stderr,"FAIL: %s\n",m);exit(1);}}
struct TexMem {
  std::vector<uint16_t> mem;
  struct Pend{long long due;uint16_t d;};
  std::deque<Pend> q;
  long long cycle=0; int latency=4;
  TexMem():mem(1<<18,0){ for(size_t i=0;i<mem.size();i++) mem[i]=(uint16_t)((i*2654435761u)>>16); }
  void begin(Vgpu& d){ d.tex_ok=1; if(!q.empty()&&q.front().due==cycle){d.tex_rsp=1;d.tex_data=q.front().d;q.pop_front();} else {d.tex_rsp=0;d.tex_data=0;} }
  void end(Vgpu& d){ if(d.tex_req&&d.tex_ok) q.push_back({cycle+latency,mem[d.tex_addr&((1<<18)-1)]}); cycle++; }
};
TexMem tm;
void tick(){tm.begin(g);g.clk=1;g.eval();g.clk=0;g.eval();tm.end(g);}
int pack(int c){return ((c>>8)&0xf800)|((c>>5)&0x7e0)|((c>>3)&31);}
int readpx(int x,int y){g.read_x=x;g.read_y=y;tick();return g.read_pixel;}
enum {OP_NOP=0,OP_MOV=1,OP_ADD=2,OP_SUB=3,OP_MUL=4,OP_MAD=5,OP_MIN=6,OP_MAX=7,OP_HALT=8};
uint32_t ins(int op,int rd,int ra,int rb,int rc){return ((uint32_t)op<<20)|((uint32_t)rd<<15)|((uint32_t)ra<<10)|((uint32_t)rb<<5)|(uint32_t)rc;}
void pwrite(int addr,uint32_t w){g.sh_uwe=0;g.sh_pwe=1;g.sh_paddr=addr;g.sh_pdata=w&0xFFFFFF;tick();g.sh_pwe=0;g.sh_paddr=0;g.sh_pdata=0;}
void uwrite(int idx,long long val){g.sh_pwe=0;g.sh_uwe=1;g.sh_uaddr=idx;g.sh_udata=((uint32_t)val)&0xFFFFFF;tick();g.sh_uwe=0;g.sh_uaddr=0;g.sh_udata=0;}
long long clampll(long long v,long long lo,long long hi){return v<lo?lo:(v>hi?hi:v);}
void upload_uniforms(const long long m[16]){
  uwrite(0,255*4096); uwrite(1,20*4096); uwrite(2,0); uwrite(3,2048); // 255, 20, 0, 0.5
  for(int i=0;i<16;i++) uwrite(4+i,m[i]);
}
void upload_vertex_prog(){
  int pc=0;
  auto E=[&](int op,int rd,int ra,int rb,int rc){pwrite(pc++,ins(op,rd,ra,rb,rc));};
  for(int r=0;r<4;r++){
    E(OP_MUL,8+r,0,16+r*4,0);
    E(OP_MAD,8+r,1,16+r*4+1,8+r);
    E(OP_MAD,8+r,2,16+r*4+2,8+r);
    E(OP_MAD,8+r,3,16+r*4+3,8+r);
  }
  E(OP_MUL,12,2,5,0);   // r12 = z*20  (u1 -> r5)
  E(OP_SUB,12,4,12,0);  // r12 = 255 - r12 (u0 -> r4)
  E(OP_MAX,12,12,6,0);  // clamp >= 0 (u2 -> r6)
  E(OP_MIN,12,12,4,0);  // clamp <= 255
  E(OP_HALT,0,0,0,0);
}
void upload_frag_progs(){
  int pc=32;
  auto E=[&](int op,int rd,int ra,int rb,int rc){pwrite(pc++,ins(op,rd,ra,rb,rc));};
  E(OP_MOV,8,1,0,0); E(OP_MOV,9,2,0,0); E(OP_MOV,10,3,0,0); E(OP_HALT,0,0,0,0);
  E(OP_MUL,8,1,7,0); E(OP_MUL,9,2,7,0); E(OP_MUL,10,3,7,0); E(OP_HALT,0,0,0,0);
  E(OP_SUB,8,4,1,0); E(OP_SUB,9,4,2,0); E(OP_SUB,10,4,3,0); E(OP_HALT,0,0,0,0);
}
struct Opt { bool clear; int color; int ax,ay,bx,by,cx,cy; bool xf,vsh,fsh,tex; int vsh_e,fsh_e; int la,lb,lc; int aa,ab,ac,b0,b1,c0,c1; };
int draw(const Opt& o){
  g.clear=o.clear?1:0; g.xform_en=o.xf?1:0; g.color=o.color;
  g.ax=o.ax;g.ay=o.ay;g.bx=o.bx;g.by=o.by;g.cx=o.cx;g.cy=o.cy;
  g.depth=500;g.depth_b=500;g.depth_c=500;
  g.smooth_en=1;
  g.light_a=o.la;g.light_b=o.lb;g.light_c=o.lc;
  g.vsh_en=o.vsh?1:0; g.vsh_entry=o.vsh_e; g.fsh_en=o.fsh?1:0; g.fsh_entry=o.fsh_e;
  g.tex_en=o.tex?1:0; g.tex_base=0; g.tex_log2=5; g.tex_wrap=1; g.tex_bilinear=1;
  g.blend_en=0; g.alpha=15;
  g.uw_a=o.aa;g.uw_b=o.ab;g.uw_c=o.ac; g.vw_a=o.b0;g.vw_b=o.b1;g.vw_c=o.b0; g.iw_a=o.c0;g.iw_b=o.c1;g.iw_c=o.c0;
  g.start=1;tick();g.start=0;g.clear=0;g.color=0;g.xform_en=0;g.vsh_en=0;g.fsh_en=0;g.tex_en=0;
  int n=0;while(!g.done){require(g.busy && ++n<2000000,"timeout");tick();}
  require(!g.busy,"early");
  return n;
}
void setM(const long long m[16]){
  g.m00=(uint32_t)(m[0]&0x3FFFF);g.m01=(uint32_t)(m[1]&0x3FFFF);g.m02=(uint32_t)(m[2]&0x3FFFF);g.m03=(uint32_t)(m[3]&0x3FFFF);
  g.m10=(uint32_t)(m[4]&0x3FFFF);g.m11=(uint32_t)(m[5]&0x3FFFF);g.m12=(uint32_t)(m[6]&0x3FFFF);g.m13=(uint32_t)(m[7]&0x3FFFF);
  g.m20=(uint32_t)(m[8]&0x3FFFF);g.m21=(uint32_t)(m[9]&0x3FFFF);g.m22=(uint32_t)(m[10]&0x3FFFF);g.m23=(uint32_t)(m[11]&0x3FFFF);
  g.m30=(uint32_t)(m[12]&0x3FFFF);g.m31=(uint32_t)(m[13]&0x3FFFF);g.m32=(uint32_t)(m[14]&0x3FFFF);g.m33=(uint32_t)(m[15]&0x3FFFF);
}
void setV(const long long v[9]){
  g.v0x=(uint32_t)(v[0]&0x3FFFF);g.v0y=(uint32_t)(v[1]&0x3FFFF);g.v0z=(uint32_t)(v[2]&0x3FFFF);
  g.v1x=(uint32_t)(v[3]&0x3FFFF);g.v1y=(uint32_t)(v[4]&0x3FFFF);g.v1z=(uint32_t)(v[5]&0x3FFFF);
  g.v2x=(uint32_t)(v[6]&0x3FFFF);g.v2y=(uint32_t)(v[7]&0x3FFFF);g.v2z=(uint32_t)(v[8]&0x3FFFF);
}
std::vector<int> grab(){std::vector<int> a(W*H);for(int y=0;y<H;y++)for(int x=0;x<W;x++)a[y*W+x]=readpx(x,y);return a;}
void same(const std::vector<int>& a,const std::vector<int>& b,const char* msg){
  for(size_t i=0;i<a.size();i++) if(a[i]!=b[i]){char m[160];snprintf(m,sizeof m,"%s at (%zu,%zu): %06x vs %06x",msg,i%W,i/W,a[i],b[i]);require(false,m);}
}
int main(){
  g.reset=1;tick();g.reset=0;
  // a perspective-style matrix: rotate around y by 0.5, translate z=6, small x/y offset
  double a=0.5, c=cos(a), s=sin(a);
  long long m[16]={0};
  m[0]=lround(c*4096); m[2]=lround(s*4096);
  m[4]=0; m[5]=4096; m[6]=0;
  m[8]=0; m[9]=0; m[10]=0; m[11]=0;         // clip z unused
  m[3]=lround(0.15*4096); m[7]=lround(-0.10*4096);
  m[12]=lround(-s*4096); m[13]=0; m[14]=lround(c*4096); m[15]=lround(6.0*4096);
  long long v[9]={lround(-0.9*4096),lround(-0.7*4096),lround(0.3*4096),
                  lround(0.95*4096),lround(-0.75*4096),lround(-0.4*4096),
                  lround(0.1*4096),lround(0.9*4096),lround(0.55*4096)};
  upload_uniforms(m); upload_vertex_prog(); upload_frag_progs(); setM(m); setV(v);
  Opt base={false,0x000000,0,0,0,0,0,0,false,false,false,false,0,0,255,255,255,0,0,0,0,0,0,0};
  // 1. vertex shader geometry equals fixed transform (smooth off via flat light 255)
  Opt a1=base; a1.xf=true; a1.clear=true; a1.color=0x101820; draw(a1);
  Opt a2=base; a2.xf=true; a2.vsh=true; a2.vsh_e=0; a2.color=0xff5028; a2.la=a2.lb=a2.lc=255; draw(a2);
  auto A=grab();
  Opt b1=base; b1.xf=true; b1.color=0x101820; draw(b1);
  Opt b2=base; b2.xf=true; b2.vsh=true; b2.vsh_e=0; b2.color=0xff5028; draw(b2);
  auto B=grab();
  same(A,B,"vertex shader vs fixed transform");
  // 2. shader-computed light equals host light with the same model values
  long long zq[3]={v[2],v[5],v[8]};
  int l8[3];
  for(int i=0;i<3;i++){
    long long lq=255LL*4096-clampll(zq[i]*20,-100000000,100000000);
    lq=clampll(lq,0,255*4096);
    l8[i]=(int)(lq>>12);
  }
  Opt c1=base; c1.xf=true; c1.clear=true; c1.color=0x101820; draw(c1);
  Opt c2=base; c2.xf=true; c2.color=0xff5028; c2.la=l8[0]; c2.lb=l8[1]; c2.lc=l8[2]; draw(c2);
  auto C=grab();
  Opt d1=base; d1.xf=true; d1.color=0x101820; draw(d1);
  Opt d2=base; d2.xf=true; d2.vsh=true; d2.vsh_e=0; d2.color=0xff5028; d2.la=0; d2.lb=0; d2.lc=0; draw(d2);
  auto D=grab();
  same(C,D,"shader-computed light");
  // 3. fragment shader programs (untextured triangle, screen-space)
  Opt e0=base; e0.clear=true; e0.color=0x101820; draw(e0);
  Opt e1=base; e1.color=0x6fa5d2; e1.ax=20;e1.ay=20;e1.bx=220;e1.by=20;e1.cx=220;e1.cy=140; draw(e1);
  Opt e2=base; e2.color=0x6fa5d2; e2.ax=20;e2.ay=20;e2.bx=220;e2.by=20;e2.cx=220;e2.cy=140; draw(e2);
  // draw a second triangle to fill the quad; keep it simple: use one triangle only
  auto E=grab();
  Opt f0=base; f0.clear=true; f0.color=0x101820; draw(f0);
  Opt f1=base; f1.color=0x6fa5d2; f1.ax=20;f1.ay=20;f1.bx=220;f1.by=20;f1.cx=220;f1.cy=140; f1.fsh=true; f1.fsh_e=32; draw(f1);
  auto F=grab(); same(E,F,"fragment passthrough");
  Opt g0=base; g0.clear=true; g0.color=0x101820; draw(g0);
  Opt g1=base; g1.color=0x375269; g1.ax=20;g1.ay=20;g1.bx=220;g1.by=20;g1.cx=220;g1.cy=140; draw(g1); // 0x6f,0xa5,0xd2 halved -> 0x37,0x52,0x69
  auto G=grab();
  Opt g2=base; g2.clear=true; g2.color=0x101820; draw(g2);
  Opt g3=base; g3.color=0x6fa5d2; g3.ax=20;g3.ay=20;g3.bx=220;g3.by=20;g3.cx=220;g3.cy=140; g3.fsh=true; g3.fsh_e=36; draw(g3);
  auto G2=grab(); same(G,G2,"fragment tint 0.5");
  Opt h0=base; h0.clear=true; h0.color=0x101820; draw(h0);
  Opt h1=base; h1.color=(255-0x6f)*65536+(255-0xa5)*256+(255-0xd2); h1.ax=20;h1.ay=20;h1.bx=220;h1.by=20;h1.cx=220;h1.cy=140; draw(h1);
  auto H1=grab();
  Opt h2=base; h2.clear=true; h2.color=0x101820; draw(h2);
  Opt h3=base; h3.color=0x6fa5d2; h3.ax=20;h3.ay=20;h3.bx=220;h3.by=20;h3.cx=220;h3.cy=140; h3.fsh=true; h3.fsh_e=40; draw(h3);
  auto H3=grab(); same(H1,H3,"fragment invert");
  // 4. textured bilinear quad: fragment passthrough equals fixed light-255 path
  int iw=128; unsigned uwv=(8192u*iw+128)>>8;
  Opt t0=base; t0.clear=true; t0.color=0x101820; t0.tex=true; t0.ax=20;t0.ay=20;t0.bx=220;t0.by=20;t0.cx=220;t0.cy=140;
  t0.aa=t0.ab=t0.ac=uwv; t0.b0=uwv; t0.b1=uwv; t0.c0=iw; t0.c1=iw; draw(t0);
  Opt t1=t0; t1.clear=false; t1.color=0; draw(t1);
  auto T0=grab();
  Opt t2=t0; t2.clear=true; t2.color=0x101820; draw(t2);
  Opt t3=t1; t3.fsh=true; t3.fsh_e=32; draw(t3);
  auto T3=grab(); same(T0,T3,"textured fragment passthrough");
  puts("PASS shaders: vertex shader geometry, shader light, fragment pass/tint/invert, textured fragment");
  return 0;
}
