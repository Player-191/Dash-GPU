// v0.8 hardware clipper test: compares rendered coverage with a CPU float
// reference for viewport clipping and homogeneous near-plane clipping.
#include "Vgpu.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
#include <algorithm>
Vgpu g;
constexpr int W=240,H=160;
void require(bool ok,const char* m){if(!ok){fprintf(stderr,"FAIL: %s\n",m);exit(1);}}
void tick(){g.clk=1;g.eval();g.clk=0;g.eval();}
int pack(int c){return ((c>>8)&0xf800)|((c>>5)&0x7e0)|((c>>3)&31);}
int readpx(int x,int y){g.read_x=x;g.read_y=y;tick();return g.read_pixel;}
struct P2{double x,y;};
struct V3{double x,y,w;};
void sv_clip(std::vector<V3>& p,int ax,double bound,bool less){
  std::vector<V3> o;
  int n=p.size();
  for(int i=0;i<n;i++){
    V3 A=p[i],B=p[(i+1)%n];
    double va=(ax==0)?A.x:A.y, vb=(ax==0)?B.x:B.y;
    bool ina=less? va<=bound : va>=bound, inb=less? vb<=bound : vb>=bound;
    auto lerp=[&](double t){return V3{A.x+(B.x-A.x)*t,A.y+(B.y-A.y)*t,A.w+(B.w-A.w)*t};};
    if(ina&&inb) o.push_back(B);
    else if(ina&&!inb) o.push_back(lerp((bound-va)/(vb-va)));
    else if(!ina&&inb){ o.push_back(lerp((bound-va)/(vb-va))); o.push_back(B); }
  }
  p=o;
}
void ref_cover(const long long m[16], const long long v[9], std::vector<char>& cov){
  cov.assign(W*H,0);
  // clip coords in real units
  std::vector<V3> p;
  for(int i=0;i<3;i++){
    double x=v[i*3]/4096.0,y=v[i*3+1]/4096.0,z=v[i*3+2]/4096.0;
    double cx=(m[0]*x+m[1]*y+m[2]*z)/4096.0+m[3]/4096.0;
    double cy=(m[4]*x+m[5]*y+m[6]*z)/4096.0+m[7]/4096.0;
    double cw=(m[12]*x+m[13]*y+m[14]*z)/4096.0+m[15]/4096.0;
    p.push_back({cx,cy,cw});
  }
  double wmin=256.0/4096.0;
  // near plane clip w>=wmin
  {
    std::vector<V3> o; int n=p.size();
    for(int i=0;i<n;i++){
      V3 A=p[i],B=p[(i+1)%n];
      bool ina=A.w>=wmin, inb=B.w>=wmin;
      auto lerp=[&](double t){return V3{A.x+(B.x-A.x)*t,A.y+(B.y-A.y)*t,A.w+(B.w-A.w)*t};};
      if(ina&&inb) o.push_back(B);
      else if(ina&&!inb) o.push_back(lerp((wmin-A.w)/(B.w-A.w)));
      else if(!ina&&inb){ o.push_back(lerp((wmin-A.w)/(B.w-A.w))); o.push_back(B); }
    }
    p=o;
  }
  if(p.size()<3) return;
  // project
  std::vector<P2> q;
  for(auto& a:p) q.push_back({W/2.0+(a.x/a.w)*(W/2.0), H/2.0-(a.y/a.w)*(H/2.0)});
  // screen clip to [0,W-1]x[0,H-1] via 4 half-planes on polygon (P2 as V3 with w=1)
  auto clip2=[&](int axis,double bound,bool less){
    std::vector<P2> o; int n=q.size();
    for(int i=0;i<n;i++){
      P2 A=q[i],B=q[(i+1)%n];
      double va=axis?A.y:A.x, vb=axis?B.y:B.x;
      bool ina=less?va<=bound:va>=bound, inb=less?vb<=bound:vb>=bound;
      auto lerp=[&](double t){return P2{A.x+(B.x-A.x)*t,A.y+(B.y-A.y)*t};};
      if(ina&&inb) o.push_back(B);
      else if(ina&&!inb) o.push_back(lerp((bound-va)/(vb-va)));
      else if(!ina&&inb){ o.push_back(lerp((bound-va)/(vb-va))); o.push_back(B); }
    }
    q=o;
  };
  clip2(0,0.0,false); clip2(0,W-1.0,true); clip2(1,0.0,false); clip2(1,H-1.0,true);
  if(q.size()<3) return;
  auto side=[](P2 a,P2 b,double px,double py){double cr=(b.x-a.x)*(py-a.y)-(b.y-a.y)*(px-a.x);return cr;};
  for(int y=0;y<H;y++)for(int x=0;x<W;x++){
    double px=x+0.5,py=y+0.5;
    for(size_t k=1;k+1<q.size();k++){
      P2 a=q[0],b=q[k],c=q[k+1];
      double d1=side(a,b,px,py), d2=side(b,c,px,py), d3=side(c,a,px,py);
      if((d1>=0&&d2>=0&&d3>=0)||(d1<=0&&d2<=0&&d3<=0)){cov[y*W+x]=1;break;}
    }
  }
}
std::vector<int> ref_frame(const long long m[16], const long long v[9], int col, int bg){
  std::vector<char> cov; ref_cover(m,v,cov);
  std::vector<int> f(W*H);
  for(int i=0;i<W*H;i++) f[i]=cov[i]?pack(col):pack(bg);
  return f;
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
void cmd(bool clear,int col,bool xf,bool clp){
  g.clear=clear?1:0;g.xform_en=xf?1:0;g.clip_en=clp?1:0;g.color=col;
  g.depth=500;g.depth_b=500;g.depth_c=500;g.smooth_en=0;g.tex_en=0;g.blend_en=0;
  g.ax=0;g.ay=0;g.bx=0;g.by=0;g.cx=0;g.cy=0;
  g.start=1;tick();g.start=0;g.clear=0;g.color=0;g.xform_en=0;g.clip_en=0;
  int n=0;while(!g.done){require(g.busy && ++n<500000,"timeout");tick();}
  require(!g.busy,"early");
}
std::vector<int> grab(){std::vector<int> a(W*H);for(int y=0;y<H;y++)for(int x=0;x<W;x++)a[y*W+x]=readpx(x,y);return a;}
void check_tol(const std::vector<int>& got,const std::vector<int>& ref,const char* name){
  int mis=0; long bnd=0;
  for(int y=0;y<H;y++)for(int x=0;x<W;x++){
    int i=y*W+x;
    if(got[i]!=ref[i]) mis++;
    bool inside=ref[i]!=pack(0x101820);
    if(inside){ bool edge=false; for(int dy=-1;dy<=1;dy++)for(int dx=-1;dx<=1;dx++){int xx=x+dx,yy=y+dy; if(xx<0||yy<0||xx>=W||yy>=H||ref[yy*W+xx]==pack(0x101820)) edge=true;} if(edge) bnd++; }
  }
  printf("  %s: mismatches=%d boundary=%ld\n",name,mis,bnd);
  require(mis <= 3*bnd + 8, "coverage mismatch outside edge tolerance");
}
int main(){
  g.reset=1;tick();g.reset=0;
  long long m[16]={0};
  m[0]=4096; m[5]=4096; m[10]=0; m[12]=0; m[13]=0; m[14]=4096; m[15]=lround(1.5*4096);
  setM(m);
  // 1. trivial accept: inside triangle, clip off vs clip on must be identical
  long long v1[9]={lround(-0.6*4096),lround(-0.5*4096),lround(0.3*4096),
                   lround(0.7*4096),lround(-0.5*4096),lround(0.1*4096),
                   lround(0.1*4096),lround(0.6*4096),lround(0.2*4096)};
  setV(v1);
  cmd(true,0x101820,false,false);
  cmd(false,0xff5028,true,false);
  auto A=grab();
  cmd(true,0x101820,false,false);
  cmd(false,0xff5028,true,true);
  auto B=grab();
  for(int i=0;i<W*H;i++) if(A[i]!=B[i]) require(false,"trivial accept mismatch");
  puts("PASS clip: trivial accept identical to unclipped transform");
  // 2. viewport clipping
  long long v2[9]={lround(-2.6*4096),lround(-1.9*4096),lround(0.5*4096),
                   lround(2.7*4096),lround(-1.6*4096),lround(0.2*4096),
                   lround(0.3*4096),lround(2.4*4096),lround(0.9*4096)};
  setV(v2);
  cmd(true,0x101820,false,false);
  cmd(false,0x37b6ff,true,true);
  auto G=grab();
  auto R=ref_frame(m,v2,0x37b6ff,0x101820);
  check_tol(G,R,"viewport clip");
  puts("PASS clip: viewport rectangle clip matches reference within edge tolerance");
  // 3. near-plane clipping (vertex 0 has w = z+1.5 < wmin)
  long long v3[9]={lround(-1.2*4096),lround(-0.9*4096),lround(-1.9*4096),
                   lround(1.4*4096),lround(-1.0*4096),lround(0.2*4096),
                   lround(0.0*4096),lround(1.5*4096),lround(0.5*4096)};
  setV(v3);
  cmd(true,0x101820,false,false);
  cmd(false,0xffb347,true,true);
  auto G3=grab();
  auto R3=ref_frame(m,v3,0xffb347,0x101820);
  check_tol(G3,R3,"near clip");
  puts("PASS clip: homogeneous near-plane clip matches reference within edge tolerance");
  // 4. fully outside -> nothing drawn, completes cleanly
  long long v4[9]={lround(40.0*4096),0,0, lround(42.0*4096),lround(1.0*4096),0, lround(41.0*4096),lround(2.0*4096),0};
  setV(v4);
  cmd(true,0x101820,false,false);
  cmd(false,0xff00ff,true,true);
  auto G4=grab();
  for(int i=0;i<W*H;i++) if(G4[i]!=pack(0x101820)) require(false,"off-screen triangle drew pixels");
  puts("PASS clip: fully outside triangle produces no pixels");
  return 0;
}
