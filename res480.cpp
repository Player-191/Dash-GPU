// 640 x 480 parameter test: same RTL compiled with -GW=640 -GH=480.
#include "Vgpu.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
#include <deque>
#include <cstdint>
#include <algorithm>
Vgpu g;
#ifndef DASH_W
#define DASH_W 640
#endif
#ifndef DASH_H
#define DASH_H 480
#endif
constexpr int W=DASH_W,H=DASH_H;
struct P{int x,y;};
void require(bool ok,const char* msg){ if(!ok){fprintf(stderr,"FAIL: %s\n",msg);exit(1);} }
struct TexMem {
  std::vector<uint16_t> mem;
  struct Pend { long long due; uint16_t d; };
  std::deque<Pend> q;
  long long cycle=0;
  int latency=4;
  TexMem():mem(1<<18,0){}
  void load(int base,const std::vector<uint16_t>& tex){
    for(size_t i=0;i<tex.size();i++) mem[base+i]=tex[i];
  }
  void begin(Vgpu& d){
    d.tex_ok=1;
    if(!q.empty() && q.front().due==cycle){ d.tex_rsp=1; d.tex_data=q.front().d; q.pop_front(); }
    else { d.tex_rsp=0; d.tex_data=0; }
  }
  void end(Vgpu& d){
    if(d.tex_req && d.tex_ok) q.push_back({cycle+latency, mem[d.tex_addr & ((1<<18)-1)]});
    cycle++;
  }
};
TexMem tm;
void tick(){tm.begin(g);g.clk=1;g.eval();g.clk=0;g.eval();tm.end(g);}
int pack(int c){return ((c>>8)&0xf800)|((c>>5)&0x7e0)|((c>>3)&31);}
int issue(bool clear,int col,P a={},P b={},P c={}){
  require(!g.busy,"command while busy");
  g.clear=clear;g.color=col;g.ax=a.x;g.ay=a.y;g.bx=b.x;g.by=b.y;g.cx=c.x;g.cy=c.y;
  g.start=1;tick();g.start=0;g.color=0;
  int cycles=0;
  while(!g.done){require(g.busy && ++cycles<8000000,"timeout");tick();}
  require(!g.busy,"early done");
  return cycles;
}
void wipe(int c){require(issue(true,c)==W*H,"clear length W*H");}
int readpx(int x,int y){g.read_x=x;g.read_y=y;tick();return g.read_pixel;}
#include "texture.inc"
int main(){
  g.reset=1;tick();g.reset=0;
  g.tex_en=0; g.blend_en=0; g.smooth_en=0; g.depth=1000;
  require(issue(true,0x204060)==W*H,"clear length 307200");
  require(issue(false,0xff0000,{100,100},{600,100},{350,400})<4000000,"wide draw");
  require(readpx(400,200)==pack(0xff0000),"wide pixel");
  require(readpx(W-1,H-1)==pack(0x204060),"corner clear");
  require(readpx(50,300)==pack(0x204060),"outside triangle clear");
  puts("PASS parameter resolution clear, clipping and wide untextured draw");
  texture_tests();
  return 0;
}
