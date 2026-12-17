// v0.7 performance baseline: cycle counts for the v0.6 GPU RTL.
#include "Vgpu.h"
#include <cstdio>
#include <cstdlib>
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
  long long cycle=0;
  long long reqs=0;
  int latency=4;
  TexMem():mem(1<<18,0){
    for(size_t i=0;i<mem.size();i++) mem[i]=(uint16_t)(i*2654435761u>>16);
  }
  void begin(Vgpu& d){
    d.tex_ok=1;
    if(!q.empty()&&q.front().due==cycle){d.tex_rsp=1;d.tex_data=q.front().d;q.pop_front();}
    else {d.tex_rsp=0;d.tex_data=0;}
  }
  void end(Vgpu& d){
    if(d.tex_req&&d.tex_ok){q.push_back({cycle+latency,mem[d.tex_addr&((1<<18)-1)]});reqs++;}
    cycle++;
  }
};
TexMem tm;
void tick(){tm.begin(g);g.clk=1;g.eval();g.clk=0;g.eval();tm.end(g);}
void reset(){g.reset=1;tick();g.reset=0;tick();}
void defaults(){
  g.tex_en=0;g.blend_en=0;g.smooth_en=0;g.depth=500;g.color=0;
  g.alpha=15;g.tex_base=0;g.tex_log2=5;g.tex_wrap=1;g.tex_bilinear=0;
  g.uw_a=g.uw_b=g.uw_c=0;g.vw_a=g.vw_b=g.vw_c=0;g.iw_a=g.iw_b=g.iw_c=255;
  g.light_a=g.light_b=g.light_c=255;g.depth_b=g.depth_c=500;
}
long clear(int col){
  defaults();
  g.clear=1;g.color=col;g.start=1;tick();g.start=0;g.color=0;g.clear=0;
  long n=1; while(!g.done){require(g.busy,"busy");tick();n++;}
  require(!g.busy,"early"); return n;
}
long tri(int col,int ax,int ay,int bx,int by,int cx,int cy){
  g.clear=0;g.color=col;g.ax=ax;g.ay=ay;g.bx=bx;g.by=by;g.cx=cx;g.cy=cy;
  g.start=1;tick();g.start=0;g.color=0;
  long n=1; while(!g.done){require(g.busy,"busy");tick();n++;}
  require(!g.busy,"early"); return n;
}
long rect(int col,int x0,int y0,int x1,int y1){
  return tri(col,x0,y0,x1,y0,x1,y1)+tri(col,x0,y0,x1,y1,x0,y1);
}
void tex_setup(int base,int log2,int bil,unsigned uw,unsigned vw,unsigned iw){
  g.tex_en=1;g.tex_base=base;g.tex_log2=log2;g.tex_wrap=1;g.tex_bilinear=bil;
  g.smooth_en=1;g.depth=500;g.depth_b=500;g.depth_c=500;
  g.light_a=255;g.light_b=255;g.light_c=255;
  g.uw_a=uw;g.uw_b=uw;g.uw_c=uw;g.vw_a=vw;g.vw_b=vw;g.vw_c=vw;
  g.iw_a=iw;g.iw_b=iw;g.iw_c=iw;
}
int main(){
  reset();
  long c0=clear(0x102030);
  const int RX0=20,RY0=20,RX1=220,RY1=140;
  long px=(long)(RX1-RX0)*(RY1-RY0);
  // untextured filled quad (fast path, bbox fully covered)
  long c1=rect(0xff0000,RX0,RY0,RX1,RY1);
  // nearest textured quad: w=2 -> iw=128; u,v = 0..32 texels in 8.8 -> U=8192
  unsigned iw=128, uw=(8192u*iw+128)>>8, vw=uw;
  defaults(); tex_setup(0,5,0,uw,vw,iw);
  auto texrect=[&](){g.ax=RX0;g.ay=RY0;g.bx=RX1;g.by=RY0;g.cx=RX1;g.cy=RY1;
    long a=tri(0,RX0,RY0,RX1,RY0,RX1,RY1); return a+tri(0,RX0,RY0,RX1,RY1,RX0,RY1);};
  long c2=texrect();
  defaults(); tex_setup(0,5,1,uw,vw,iw);
  long c3=texrect();
  long req_before=tm.reqs;
  defaults(); tex_setup(0,5,1,uw,vw,iw);
  long c4=texrect();
  long bil_reqs=tm.reqs-req_before;
  // bilinear over opaque: depth 500 fails against 400
  defaults();
  rect(0x00ff00,RX0,RY0,RX1,RY1); // fast, depth 500
  g.depth=400;
  rect(0x0000ff,RX0,RY0,RX1,RY1); // fast pass, nearer
  defaults(); tex_setup(0,5,1,uw,vw,iw); g.depth=500;g.depth_b=500;g.depth_c=500;
  long c5=texrect(); // bilinear, fails depth everywhere
  // untextured blend pass
  defaults(); g.blend_en=1;g.alpha=8;g.smooth_en=0;
  long c6=rect(0x336699,RX0,RY0,RX1,RY1);
  // small triangles: 1000 triangles of 4x4 pixels
  defaults();
  long cs=0; int ntri=1000;
  for(int i=0;i<ntri;i++){
    int x=10+(i*7)%200, y=10+(i*11)%130;
    cs+=tri(0x123456,x,y,x+4,y,x+4,y+4);
  }
  printf("events: clear cycles=%ld (expect %d)\n",c0,W*H);
  printf("untextured 200x120: cycles=%ld pixels=%ld cyc/px=%.3f\n",c1,px,(double)c1/px);
  printf("nearest textured:   cycles=%ld pixels=%ld cyc/px=%.3f\n",c2,px,(double)c2/px);
  printf("bilinear textured:  cycles=%ld pixels=%ld cyc/px=%.3f reqs=%ld (%.2f per pixel)\n",c3,px,(double)c3/px,bil_reqs,(double)bil_reqs/px);
  printf("second bilinear (same rect): cycles=%ld\n",c4);
  printf("bilinear depth-failed over nearer quad: cycles=%ld (%.2f cyc/px)\n",c5,(double)c5/px);
  printf("untextured alpha blend: cycles=%ld (%.3f cyc/px)\n",c6,(double)c6/px);
  printf("1000 small 4x4 right tris: cycles=%ld px=%d cyc/px=%.2f per-tri=%.1f\n",cs,ntri*8,(double)cs/(ntri*8),(double)cs/ntri);
  // 1000 small nearest and bilinear textured triangles (32x32 texture, w=2)
  for(int mode=0;mode<2;mode++){
    defaults(); tex_setup(0,5,mode,uw,vw,iw);
    long ct=0;
    for(int i=0;i<ntri;i++){
      int x=10+(i*7)%200, y=10+(i*11)%130;
      ct+=tri(0,x,y,x+4,y,x+4,y+4);
    }
    printf("1000 small 4x4 %s tris: cycles=%ld per-tri=%.1f\n",mode?"bilinear":"nearest",ct,(double)ct/ntri);
  }
  return 0;
}
