// C++ bus-level test for the dash_host register wrapper.
#include "Vdash_host.h"
#include <cstdio>
#include <cstdint>
Vdash_host h;
void require(bool ok,const char* m){if(!ok){fprintf(stderr,"FAIL: %s\n",m);exit(1);}}
int pack(int c){return ((c>>8)&0xf800)|((c>>5)&0x7e0)|((c>>3)&31);}
void tick(){h.clk=1;h.eval();h.clk=0;h.eval();}
void wr(int a,uint32_t v){h.wr=1;h.rd=0;h.addr=a;h.wdata=v;tick();h.wr=0;}
uint32_t rdv(int a){h.wr=0;h.rd=1;h.addr=a;h.eval();return h.rdata;}
bool wait_done(){
  for(int i=0;i<200000;i++){
    uint32_t s=rdv(0x48);
    if(s&2) return (s&1)==0;
    tick();
  }
  return false;
}
int main(){
  h.reset=1;h.clk=0;h.eval();tick();h.reset=0;tick();
  // clear to 0x204060
  wr(0x00,0x3);
  require(wait_done(),"clear done");
  require(rdv(0x44)==0,"cleared pixel zero");
  // untextured triangle (10,10)-(120,10)-(60,90), colour 0xff0000
  wr(0x04,0xff0000);
  wr(0x10,10|(10<<10)); wr(0x14,500); wr(0x18,0); wr(0x1C,0);
  wr(0x20,120|(10<<10)); wr(0x24,500); wr(0x28,0); wr(0x2C,0);
  wr(0x30,60|(90<<10)); wr(0x34,500); wr(0x38,0); wr(0x3C,0);
  wr(0x00,0xF01);
  require(wait_done(),"triangle done");
  uint32_t st=rdv(0x48);
  require((st&3)==2,"status done sticky and idle");
  wr(0x40,50|(30<<10)); tick();
  uint32_t px=rdv(0x44)&0xffff;
  require(px==0xF800,"inside pixel red");
  wr(0x40,5|(150<<10)); tick();
  require((rdv(0x44)&0xffff)==0x0000,"outside pixel clear");
  // config readback
  wr(0x00,0xF01);
  uint32_t ctl=rdv(0x00);
  require(((ctl>>8)&15)==15 && ((ctl>>3)&1)==0 && ((ctl>>2)&1)==0,"ctrl readback");
  require(wait_done(),"second done");
  // hardware transform + clipper through the bus: big triangle clipped to viewport
  wr(0x04,0x101820); wr(0x00,0x3); require(wait_done(),"clear2");
  long long m[16]={0}; m[0]=4096; m[5]=4096; m[14]=4096; m[15]=6144;
  for(int i=0;i<16;i++) wr(0x50+i,(uint32_t)(m[i]&0x3FFFF));
  long long v[9]={-4915,-3277,2048, 4915,-3277,819, 0,4096,1638};
  for(int i=0;i<9;i++) wr(0x60+i,(uint32_t)(v[i]&0x3FFFF));
  wr(0x04,0xff5028);
  wr(0x00,0x80000F81u);
  require(wait_done(),"clip draw done");
  wr(0x40,120|(80<<10)); tick();
  require((rdv(0x44)&0xffff)==pack(0xff5028),"clipped triangle centre");
  wr(0x40,0|(0<<10)); tick();
  require((rdv(0x44)&0xffff)==pack(0x101820),"clipped triangle corner clear");
  puts("PASS dash_host register bus: clear, triangle, status, readback, xform+clip");
  return 0;
}
