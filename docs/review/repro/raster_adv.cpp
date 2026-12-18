#include "Vraster.h"
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <vector>
#include <algorithm>
static Vraster d;
static void tick(){ d.clk=1; d.eval(); d.clk=0; d.eval(); }
struct P{int x,y;};
static const int N=2048;
static std::vector<char> seen;
static int cases=0; static long long pixels=0;
static void die(const char*m){ fprintf(stderr,"FAIL case %d: %s\n",cases,m); exit(1); }
static void test(P a,P b,P c){
  ++cases;
  d.ax=a.x; d.ay=a.y; d.bx=b.x; d.by=b.y; d.cx=c.x; d.cy=c.y;
  d.color=0x13beef; d.ready=1; d.start=1; tick(); d.start=0; d.color=0;
  d.ax=d.ay=d.bx=d.by=d.cx=d.cy=0;
  seen.assign(N*N,0);
  long long cnt=0;
  for(int n=0; !d.done; n++){
    if(n>6000000 || !d.busy){ fprintf(stderr,"FAIL case %d timeout/stall n=%d busy=%d\n",cases,n,(int)d.busy); exit(1); }
    d.ready=1; d.eval();
    if(d.valid && d.ready){
      if(d.x>=N||d.y>=N) die("coord out of range");
      if(d.rgb!=0x13beef) die("rgb");
      if(seen[d.y*N+d.x]) die("duplicate");
      seen[d.y*N+d.x]=1; pixels++; cnt++;
    }
    tick();
  }
  if(d.busy) die("busy after done");
  // reference over bounding box of vertices clamped 0..2047; check entire box + 1 margin
  int x0=std::min({a.x,b.x,c.x}), x1=std::max({a.x,b.x,c.x});
  int y0=std::min({a.y,b.y,c.y}), y1=std::max({a.y,b.y,c.y});
  x0=std::max(0,x0-2); y0=std::max(0,y0-2); x1=std::min(N-1,x1+2); y1=std::min(N-1,y1+2);
  int area=(b.x-a.x)*(c.y-a.y)-(c.x-a.x)*(b.y-a.y);
  if(area<0) std::swap(b,c);
  auto side=[&](P p,P q,int X,int Y){
    return (q.x-p.x)*(Y+0.500000001-p.y)>(q.y-p.y)*(X+0.500001-p.x);
  };
  long long refcnt=0;
  for(int y=y0;y<=y1;y++) for(int x=x0;x<=x1;x++){
    bool want = area!=0 && side(a,b,x,y)&&side(b,c,x,y)&&side(c,a,x,y);
    bool got = seen[y*N+x]!=0;
    if(want!=got){ fprintf(stderr,"FAIL case %d mismatch at (%d,%d) want=%d got=%d tri=(%d,%d)(%d,%d)(%d,%d)\n",cases,x,y,(int)want,(int)got,a.x,a.y,b.x,b.y,c.x,c.y); exit(1); }
    if(want) refcnt++;
  }
  // check pixels outside box weren't set by scanning full seen? expensive 4M*6 okay
  long long total=0; for(auto v:seen) total+=v;
  if(total!=cnt) die("total mismatch");
  printf("case %d ok pixels=%lld ref=%lld\n",cases,cnt,refcnt);
}
int main(){
  d.reset=1; d.ready=1; tick(); d.reset=0;
  test({0,0},{2047,0},{0,2047});
  test({2047,2047},{2047,0},{0,2047});
  test({2047,2047},{2046,2047},{2047,2046});
  test({0,2047},{2047,0},{2047,1});
  test({1,2046},{2046,1},{2047,2047});
  test({1023,1023},{2047,0},{0,2047});
  printf("PASS raster 11-bit extreme tests: %d cases, %lld pixels\n",cases,pixels);
  return 0;
}
