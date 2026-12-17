#include "Vgpu.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <algorithm>
#include <vector>
#include <deque>
#include <cstdint>
Vgpu g;
struct P{int x,y;};
constexpr int W=240,H=160;
void require(bool ok,const char* msg){
  if(!ok){fprintf(stderr,"FAIL: %s\n",msg);exit(1);}
}
// External texture memory model: one request port, serialised in-order
// responses with a fixed latency. Requests sampled at the end of a clock
// are answered at the start of the tick LAT ticks later.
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
  while(!g.done){require(g.busy && ++cycles<4000000,"timeout");tick();}
  require(!g.busy,"early done");
  return cycles;
}
void wipe(int c){require(issue(true,c)==W*H,"clear length");}
void tri(int col,P a,P b,P c){issue(false,col,a,b,c);}
void quad(int col,P a,P b,P c,P d){tri(col,a,b,c);tri(col,c,d,a);}
int readpx(int x,int y){g.read_x=x;g.read_y=y;tick();return g.read_pixel;}
void tests(){
  wipe(0x39a7c3);
  quad(0xff6530,{27,9},{255,9},{255,230},{27,230});
  quad(0x173af7,{11,11},{54,11},{54,59},{11,59});
  for(int y=0;y<256;y++)for(int x=0;x<256;x++){
    int c=x>=11 && x<54 && y>=11 && y<59 ? 0x173af7 :
          x>=27 && y>=9 ? 0xff6530 : 0x39a7c3;
    require(readpx(x,y)==(x<W && y<H ? pack(c):0),"frame or clipping");
  }
  g.clear=1;g.start=1;tick();g.start=0;tick();g.reset=1;tick();g.reset=0;
  require(!g.busy && !g.done,"abort clear");
  wipe(0xabcdef);
  for(int i=0;i<W*H;i++)require(readpx(i%W,i/W)==pack(0xabcdef),"recovery");
  puts("PASS 65536 read addresses and 38400 post-reset pixels");
}
void depth_tests(){
  wipe(0x000000);
  g.depth=12;
  quad(0x00ff00,{50,25},{130,25},{130,110},{50,110});
  g.depth=200;
  quad(0xff0000,{20,40},{170,40},{170,140},{20,140});
  g.depth=12;
  quad(0x0000ff,{90,12},{115,12},{115,95},{90,95});
  for(int y=0;y<H;y++)for(int x=0;x<W;x++){
    int c=x>=90 && x<115 && y>=12 && y<95 ? 0x0000ff :
          x>=50 && x<130 && y>=25 && y<110 ? 0x00ff00 :
          x>=20 && x<170 && y>=40 && y<140 ? 0xff0000 : 0;
    require(readpx(x,y)==pack(c),"depth test or equal-depth tie");
  }
  wipe(0);
  g.depth=0;
  tri(0xffffff,{239,159},{240,159},{240,160});
  g.depth=255;
  tri(0xff0000,{239,159},{240,159},{240,160});
  require(readpx(239,159)==65535,"last comparison not committed");
  wipe(0);
  tri(0xff0000,{239,159},{240,159},{240,160});
  require(readpx(239,159)==pack(0xff0000),"clear did not restore depth");
  puts("PASS depth order, ties, pipeline drain, far plane, depth clear");
}
void scene(int dx=0,int dy=0){
  wipe(0xffb680);
  auto sun=[](int i){double a=i*3.141592653589793/16;
    return P{167+int(round(26*cos(a))),59+int(round(26*sin(a)))};};
  for(int i=0;i<32;i++) tri(0xffedaf,{167,59},sun(i),sun(i+1));
  tri(0xbc6572,{0,103},{58,29},{156,103});
  tri(0x87436b,{58,29},{81,103},{156,103});
  tri(0xcd7370,{100,103},{212,48},{255,103});
  tri(0x924569,{212,48},{174,103},{255,103});
  tri(0x623663,{0,47},{0,111},{124,111});
  tri(0x432c59,{85,111},{240,111},{240,75});
  quad(0x32708a,{0,101},{240,101},{240,160},{0,160});
  for(int i=0;i<8;i++){
    int x=145+i*2+(i%3)*4,y=102+i*6;
    tri(0xffcc87,{x,y},{195-i*2,y},{x+7,y+3});
  }
  quad(0x182444,{0,97},{120,160},{0,160},{0,130});
  tri(0x182444,{240,115},{240,160},{167,160});
  for(int x:{16,41,222,235}){
    int y=x<100?98+x/2:123, h=x%3*9+27;
    for(int k=0;k<3;k++)tri(0x182444,{x,y-h+k*9},{x-6-k*2,y-h/2+k*9+8},{x+6+k*2,y-h/2+k*9+8});
    quad(0x182444,{x-1,y-18},{x+2,y-18},{x+2,y+9},{x-1,y+9});
  }
  tri(0xffedd2,{114+dx,79+dy},{96+dx,112+dy},{114+dx,112+dy});
  tri(0xff8758,{117+dx,91+dy},{117+dx,112+dy},{130+dx,112+dy});
  quad(0x182444,{91+dx,114+dy},{133+dx,114+dy},{125+dx,120+dy},{99+dx,120+dy});
}
void export_frame(const char *path){
  FILE *f=fopen(path,"wb");require(f,"open output");
  fprintf(f,"P6\n%d %d\n255\n",W,H);
  for(int y=0;y<H;y++)for(int x=0;x<W;x++){
    int v=readpx(x,y);
    fputc((v>>11)*255/31,f);fputc(((v>>5)&63)*255/63,f);fputc((v&31)*255/31,f);
  }
  require(!fclose(f),"write output");
}
#include "cube_test.inc"
#include "lighting.inc"
#include "texture.inc"
#ifdef DASH_DEMO
#include "demo.inc"
#else
int main(){g.reset=1;tick();g.reset=0;tests();depth_tests();scene();export_frame("sunset.ppm");cube_test();crossing();planet(-1,"left.ppm");planet(1,"right.ppm");texture_tests();}
#endif
