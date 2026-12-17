#include "Vraster.h"
#include <random>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
Vraster d;
void tick(){d.clk=1;d.eval();d.clk=0;d.eval();}
struct P{int x,y;};
std::mt19937 rng(191),stalls(72);
int cases=0; long long pixels=0;
void check(bool ok){if(!ok){fprintf(stderr,"Failure case %d\n",cases);exit(1);}}
void test(P a,P b,P c){
 ++cases;
 d.ax=a.x;d.ay=a.y;d.bx=b.x;d.by=b.y;d.cx=c.x;d.cy=c.y;
 d.color=0x13beef;d.start=1;tick();d.start=0;d.color=0;
 d.ax=d.ay=d.bx=d.by=d.cx=d.cy=0; // all inputs may change after acceptance
 bool seen[256][256]={};
 for(int n=0;!d.done;n++){
   check(n<150000 && d.busy);
   d.ready=(stalls()%4)!=0; d.eval();
   if(d.valid && d.ready){
     check(d.rgb==0x13beef && !seen[d.y][d.x]);
     seen[d.y][d.x]=true;pixels++;
   }
   bool wait=d.valid && !d.ready;
   int px=d.x,py=d.y;
   tick();
   if(wait)check(d.valid && d.x==px && d.y==py && d.rgb==0x13beef);
 }
 check(!d.busy);
 // Direct floating point half-plane reference with a tiny down-right
 // sample displacement to implement the half-open boundary convention.
 int area=(b.x-a.x)*(c.y-a.y)-(c.x-a.x)*(b.y-a.y);
 if(area<0) std::swap(b,c);
 for(int y=0;y<256;y++)for(int x=0;x<256;x++){
   auto side=[&](P p,P q){
     return (q.x-p.x)*(y+0.500000001-p.y)>(q.y-p.y)*(x+0.500001-p.x);
   };
   check(seen[y][x]==(area!=0 && side(a,b)&&side(b,c)&&side(c,a)));
 }
}
int main(int argc,char** argv){
 d.reset=1;tick();d.reset=0;
 test({0,0},{255,0},{0,255});test({255,255},{255,0},{0,255});
 test({0,0},{0,0},{0,0});test({1,1},{2,2},{3,3});
 test({254,254},{255,254},{254,255});
 auto pt=[](){return P{int(rng()%256),int(rng()%256)};};
 int count=argc>1 ? std::atoi(argv[1]) : 250;
 for(int i=0;i<count;i++){P a=pt(),b=pt(),c=pt();test(a,b,c);}
 printf("PASS %d triangles, %lld accepted pixels\n",cases,pixels);
}
