#include "Vdash_host.h"
#include <cstdio>
#include <cstdint>
#include <cstdlib>
static Vdash_host h;
static void tick(){ h.clk=1; h.eval(); h.clk=0; h.eval(); }
static void wr(int a,uint32_t v){ h.wr=1; h.rd=0; h.addr=a; h.wdata=v; tick(); h.wr=0; }
static uint32_t rdv(int a){ h.wr=0; h.rd=1; h.addr=a; h.eval(); return h.rdata; }
int main(){
  h.reset=1; h.clk=0; h.eval(); tick(); h.reset=0; tick();
  // CTRL readback with all config bits, start=0
  uint32_t ctl = (1u<<1)|(1u<<2)|(1u<<3)|(1u<<4)|(1u<<5)|(1u<<6)|(1u<<7)|(0xAu<<8)|(0x9u<<12)|(1u<<16)|(1u<<17)|(0x2Bu<<18)|(0x15u<<24);
  wr(0x00, ctl);
  uint32_t got=rdv(0x00);
  printf("CTRL write=%08x read=%08x %s\n",ctl,got,(got==ctl)?"MATCH":"MISMATCH");
  // matrix + object register readback
  int bad=0;
  for(int i=0;i<16;i++){ uint32_t v=(0x12345u+i*777u)&0x3ffffu; wr(0x50+i,v); uint32_t r=rdv(0x50+i); if(r!=v){bad++; printf("mat %d wrote %05x read %05x\n",i,v,r);} }
  for(int i=0;i<9;i++){ uint32_t v=(0x2abcdu+i*1234u)&0x3ffffu; wr(0x60+i,v); uint32_t r=rdv(0x60+i); if(r!=v){bad++; printf("obj %d wrote %05x read %05x\n",i,v,r);} }
  printf("matrix/object readback mismatches=%d\n",bad);
  // shader program pointer
  wr(0x70,0x3e); printf("shptr set 3e read %02x\n",rdv(0x70)&0x3f);
  wr(0x74,0x123456); printf("after prog write shptr read %02x\n",rdv(0x70)&0x3f);
  wr(0x78,0x1f); printf("shidx write 1f read %02x (valid range 0..19)\n",rdv(0x78)&0x1f);
  // rd ignored?
  h.wr=0; h.rd=0; h.addr=0x00; h.eval(); printf("CTRL read with rd=0: %08x\n",h.rdata);
  // verify clip_en is tied 0 / no register bit: run a triangle with CTRL all bits set including unknown? nothing to observe here.
  return 0;
}
