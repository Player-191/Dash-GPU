#include "Vshader_core.h"
#include <cstdio>
#include <cstdint>
#include <cstdlib>
static Vshader_core s;
static void tick(){ s.clk=1; s.eval(); s.clk=0; s.eval(); }
static void reset(){ s.reset=1; s.start=0; s.pwe=0; s.uwe=0; tick(); s.reset=0; tick(); }
static uint32_t ins(int op,int rd,int ra,int rb,int rc){ return ((uint32_t)op<<20)|((uint32_t)rd<<15)|((uint32_t)ra<<10)|((uint32_t)rb<<5)|(uint32_t)rc; }
static void pwrite(int a,uint32_t w){ s.pwe=1; s.paddr=a; s.pdata=w&0xffffff; tick(); s.pwe=0; }
static void uwrite(int a,int v){ s.uwe=1; s.uaddr=a; s.udata=(uint32_t)v&0xffffff; tick(); s.uwe=0; }
static int run(int entry,int in0,int maxcyc=100){ s.start=1; s.entry=entry; s.in0=in0; s.in1=0; s.in2=0; s.in3=4096; tick(); s.start=0; int n=0; while(!s.done && n<maxcyc){ tick(); n++; } return n; }
int main(){
  reset();
  // Test 1: uaddr 28..31 alias outputs R8..R11
  uwrite(28,0x123456); uwrite(29,0x234567); uwrite(30,0x345678); uwrite(31,0x0abcde);
  printf("after u28..u31: o0=%06x o1=%06x o2=%06x o3=%06x o4=%06x\n",(unsigned)s.o0&0xffffff,(unsigned)s.o1&0xffffff,(unsigned)s.o2&0xffffff,(unsigned)s.o3&0xffffff,(unsigned)s.o4&0xffffff);
  // Test 2: uaddr 20..23 alias R0..R3? write before start overwritten; read via program mov?
  reset();
  // program entry0: mov r8,r0; mov r9,r1; mov r10,r2; halt
  pwrite(0,ins(1,8,0,0,0)); pwrite(1,ins(1,9,1,0,0)); pwrite(2,ins(1,10,2,0,0)); pwrite(3,ins(8,0,0,0,0));
  // write u20..u22 before start, then start (start overwrites R0..R3 with inputs)
  uwrite(20,0x111111); uwrite(21,0x222222); uwrite(22,0x333333);
  run(0,0x444444); printf("u20..22 before start, in0=444444: o0=%06x o1=%06x o2=%06x\n",(unsigned)s.o0&0xffffff,(unsigned)s.o1&0xffffff,(unsigned)s.o2&0xffffff);
  // Test 3: pwe while busy alters future instruction
  reset();
  for(int i=0;i<8;i++) pwrite(i,ins(0,0,0,0,0));
  pwrite(8,ins(8,0,0,0,0));
  // start; after 1 tick busy, rewrite pc4 to HALT -> should finish early at pc4 instead of pc8
  s.start=1; s.entry=0; s.in0=1; tick(); s.start=0;
  int n=1; while(!s.done && n<50){ if(n==2){ pwrite(4,ins(8,0,0,0,0)); } else tick(); n++; }
  printf("program rewrite while busy: done=%d after ~%d cycles (unmodified would be 10)\n",(int)s.done,n);
  // Test 4: uwe while busy changes operand before use
  reset();
  // pc0: mul r8, r0, u4; halt  (multiply by uniform q4)
  pwrite(0,ins(4,8,0,4,0)); pwrite(1,ins(8,0,0,0,0));
  uwrite(4,4096); // factor 1.0
  // start; while busy before pc0 executes? start edge sets pc=0; next edge executes pc0 using prog; at same edge uwe could write u4 before read? combinational A/B read regs before edge; uwe writes regs at edge, instruction uses old regs? pc0 executes at first busy edge; need write u4 at edge after start before pc0? At start edge busy=1; regs[uridx]<=udata only if uwe high at start edge; could set uwe during start edge? Let's do a NOP first then mul.
  reset();
  pwrite(0,ins(0,0,0,0,0)); // nop
  pwrite(1,ins(4,8,0,16,0)); // mul r8, r0, u4 (u4 -> R16)
  pwrite(2,ins(8,0,0,0,0));
  uwrite(4,4096); s.start=1; s.entry=0; s.in0=4096; tick(); s.start=0;
  // after start edge: busy=1, next edge executes pc0 nop; pulse uwe at next edge so pc1 sees new u4
  s.uwe=1; s.uaddr=4; s.udata=8192; tick(); s.uwe=0; // this edge executes pc0 and updates R16
  n=1; while(!s.done && n<20){ tick(); n++; }
  printf("uniform write u4 while busy: done=%d o0=%06x (expected 000000 if old R16=0, 002000 if updated to 8192)\n",(int)s.done,(unsigned)s.o0&0xffffff);
  // out-of-range uniform u20 alias R0 during busy changes shader input
  reset();
  pwrite(0,ins(0,0,0,0,0)); pwrite(1,ins(1,8,0,0,0)); pwrite(2,ins(8,0,0,0,0)); // nop; mov r8,r0; halt
  s.start=1; s.entry=0; s.in0=0x111111; tick(); s.start=0;
  s.uwe=1; s.uaddr=20; s.udata=0x222222; tick(); s.uwe=0; // u20 aliases R0; set during busy
  n=1; while(!s.done && n<20){ tick(); n++; }
  printf("u20 (out of range) during busy -> o0=%06x (in0 was 111111)\n",(unsigned)s.o0&0xffffff);
  // Test 5: start while busy ignored
  reset();
  for(int i=0;i<10;i++) pwrite(i,ins(0,0,0,0,0)); pwrite(10,ins(8,0,0,0,0));
  pwrite(20,ins(8,0,0,0,0)); // halt entry 20
  s.start=1; s.entry=0; s.in0=1; tick(); s.start=0;
  s.start=1; s.entry=20; tick(); s.start=0; // start while busy
  n=1; while(!s.done && n<50){ tick(); n++; }
  printf("start while busy: done=%d cycles=%d (if ignored ~12; if restarted ~3)\n",(int)s.done,n);
  // Test 6: HALT at pc63
  reset(); pwrite(63,ins(8,0,0,0,0)); int n6=run(63,0); printf("HALT at pc63: done=%d cycles=%d\n",(int)s.done,n6);
  // Test 7: NOP at pc63 wraps to 0; HALT at 0
  reset(); pwrite(0,ins(8,0,0,0,0)); pwrite(63,ins(0,0,0,0,0)); int n7=run(63,0); printf("NOP pc63 wraps to HALT pc0: done=%d cycles=%d\n",(int)s.done,n7);
  return 0;
}
