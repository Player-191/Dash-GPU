// v0.6 textured fragment verification. The software reference mirrors the
// RTL fixed-point arithmetic bit for bit: integer edge weights, 16-bit
// interpolators, 8-bit reciprocal, 8.8 UV division, RGB565 sampling and
// the documented rounding rules. Frame compares are therefore exact.
struct TV { int x,y,z,l; double u,v,w; };
struct TEnc { unsigned long uw,vw; unsigned iw; };
TEnc tenc(const TV& v){
  long iw=lround(255.0/v.w);
  if(iw<0)iw=0; if(iw>255)iw=255;
  long U=lround(v.u*256.0), V=lround(v.v*256.0);
  U&=0xffff; V&=0xffff;
  return {(unsigned long)((U*iw+128)>>8),(unsigned long)((V*iw+128)>>8),(unsigned)iw};
}
static inline int re5(int v){return (v<<3)|(v>>2);}
static inline int ge6(int v){return (v<<2)|(v>>4);}
static inline int be5(int v){return (v<<3)|(v>>2);}
int sh8(int c,int i){int t=c*i+128; return (t+(t>>8))>>8;}
int bl8(int s,int d,int a){int a5=a==15?16:a; int t=s*a5+d*(16-a5)+8; return (t>>4)&255;}
int bil8(int c00,int c10,int c01,int c11,int fu,int fv){
  long top=(long)c00*(256-fu)+(long)c10*fu;
  long bot=(long)c01*(256-fu)+(long)c11*fu;
  long acc=top*(256-fv)+bot*fv+32768;
  return int((acc>>16)&255);
}
int pk(int r,int g,int b){return ((r>>3)<<11)|((g>>2)<<5)|(b>>3);}
int ref_texel(const std::vector<uint16_t>& mem,int base,int log2,int wrap,int u,int v){
  int mask=(1<<log2)-1;
  int uu=wrap?(u&mask):(u>mask?mask:u);
  int vv=wrap?(v&mask):(v>mask?mask:v);
  return mem[base+(vv<<log2)+uu];
}
struct TexCfg { int col,base,log2,wrap,bil,blend,alpha; bool tex_en; };
struct RefFB { std::vector<int> fb,z; };
RefFB ref_wipe(int col){
  RefFB r; r.fb.assign(W*H,pack(col)); r.z.assign(W*H,65535); return r;
}
void ref_tri(RefFB& r,const TV& a,const TV& b,const TV& c,const TexCfg& q,const std::vector<uint16_t>& mem){
  TEnc A=tenc(a),B=tenc(b),C=tenc(c);
  long x0=a.x,y0=a.y,x1=b.x,y1=b.y,x2=c.x,y2=c.y;
  long dx=x1-x0,dy=y1-y0;
  long px=2*(x2-x0),py=2*(y2-y0);
  long area=dx*py-dy*px;
  if(area==0) return;
  bool flip=area<0; long area2=flip?-area:area;
  auto edgew=[&](long ex1,long ey1,long ex2,long ey2,int X,int Y,long& w){
    long dxx=ex2-ex1,dyy=ey2-ey1;
    long ppx=2*(X-ex1)+1,ppy=2*(Y-ey1)+1;
    long cr=dxx*ppy-dyy*ppx;
    w=flip?-cr:cr;
    long bias=((dyy<0||(dyy==0&&dxx>0))==flip)?1:0;
    return w>=bias;
  };
  for(int Y=0;Y<H;Y++)for(int X=0;X<W;X++){
    long wa,wb,wc;
    if(!edgew(x1,y1,x2,y2,X,Y,wa)) continue;
    if(!edgew(x2,y2,x0,y0,X,Y,wb)) continue;
    if(!edgew(x0,y0,x1,y1,X,Y,wc)) continue;
    long qz=(wa*a.z+wb*b.z+wc*c.z)/area2;
    long ql=(wa*(a.l<<8)+wb*(b.l<<8)+wc*(c.l<<8))/area2; int l8=int(ql>>8);
    long qu=(wa*A.uw+wb*B.uw+wc*C.uw)/area2;
    long qv=(wa*A.vw+wb*B.vw+wc*C.vw)/area2;
    long qi=(wa*(A.iw<<8)+wb*(B.iw<<8)+wc*(C.iw<<8))/area2; int D=int(qi>>8);
    long U=D?((qu<<8)/D):0, V=D?((qv<<8)/D):0;
    int ui=int((U>>8)&255), vi=int((V>>8)&255), fu=int(U&255), fv=int(V&255);
    int R,G,Bc;
    if(q.tex_en){
      if(q.bil){
        int t00=ref_texel(mem,q.base,q.log2,q.wrap,ui,vi);
        int t10=ref_texel(mem,q.base,q.log2,q.wrap,ui+1,vi);
        int t01=ref_texel(mem,q.base,q.log2,q.wrap,ui,vi+1);
        int t11=ref_texel(mem,q.base,q.log2,q.wrap,ui+1,vi+1);
        R=bil8(re5((t00>>11)&31),re5((t10>>11)&31),re5((t01>>11)&31),re5((t11>>11)&31),fu,fv);
        G=bil8(ge6((t00>>5)&63),ge6((t10>>5)&63),ge6((t01>>5)&63),ge6((t11>>5)&63),fu,fv);
        Bc=bil8(be5(t00&31),be5(t10&31),be5(t01&31),be5(t11&31),fu,fv);
      } else {
        int t00=ref_texel(mem,q.base,q.log2,q.wrap,ui,vi);
        R=re5((t00>>11)&31); G=ge6((t00>>5)&63); Bc=be5(t00&31);
      }
    } else { R=(q.col>>16)&255; G=(q.col>>8)&255; Bc=q.col&255; }
    R=sh8(R,l8); G=sh8(G,l8); Bc=sh8(Bc,l8);
    if(q.blend){
      int d=r.fb[Y*W+X];
      R=bl8(R,re5((d>>11)&31),q.alpha);
      G=bl8(G,ge6((d>>5)&63),q.alpha);
      Bc=bl8(Bc,be5(d&31),q.alpha);
    }
    if(qz<=r.z[Y*W+X]){ r.fb[Y*W+X]=pk(R,G,Bc); r.z[Y*W+X]=int(qz); }
  }
}
void tdraw(const TV& a,const TV& b,const TV& c,const TexCfg& q){
  g.tex_en=q.tex_en?1:0; g.tex_base=q.base; g.tex_log2=q.log2; g.tex_wrap=q.wrap; g.tex_bilinear=q.bil;
  g.blend_en=q.blend; g.alpha=q.alpha;
  TEnc A=tenc(a),B=tenc(b),C=tenc(c);
  g.smooth_en=1; g.depth=a.z; g.depth_b=b.z; g.depth_c=c.z;
  g.light_a=a.l; g.light_b=b.l; g.light_c=c.l;
  g.uw_a=A.uw; g.uw_b=B.uw; g.uw_c=C.uw;
  g.vw_a=A.vw; g.vw_b=B.vw; g.vw_c=C.vw;
  g.iw_a=A.iw; g.iw_b=B.iw; g.iw_c=C.iw;
  issue(false,q.col,{a.x,a.y},{b.x,b.y},{c.x,c.y});
  g.smooth_en=0; g.tex_en=0; g.blend_en=0;
}
void compare_fb(const RefFB& ref,const char* msg){
  for(int y=0;y<H;y++)for(int x=0;x<W;x++){
    int got=readpx(x,y), want=ref.fb[y*W+x];
    if(got!=want){
      char m[160]; snprintf(m,sizeof m,"%s at (%d,%d): got %04x want %04x",msg,x,y,got,want);
      require(false,m);
    }
  }
}
std::vector<uint16_t> mk_rand_tex(int n,unsigned seed){
  std::vector<uint16_t> t(n*n); unsigned s=seed;
  for(auto& e:t){ s=s*1664525u+1013904223u; e=(uint16_t)(s>>16); }
  return t;
}
void texture_tests(){
  const int base=1000;
  tm.load(base,mk_rand_tex(32,12345));
  const std::vector<uint16_t>& mem=tm.mem;
  // 1. perspective-correct nearest sampling with varying w, depth and light.
  TexCfg q{0,base,5,1,0,0,15,true};
  TV A{20,15,500,255,0,0,1.0}, B{220,15,540,200,8,0,4.0};
  TV C{220,145,505,120,8,8,2.0}, D{20,145,520,40,0,8,3.0};
  wipe(0x102040); RefFB r=ref_wipe(0x102040);
  tdraw(A,B,C,q); ref_tri(r,A,B,C,q,mem);
  tdraw(A,C,D,q); ref_tri(r,A,C,D,q,mem);
  compare_fb(r,"nearest perspective");
  // 2. bilinear filtering on the same geometry.
  TexCfg qb{0,base,5,1,1,0,15,true};
  wipe(0x102040); r=ref_wipe(0x102040);
  tdraw(A,B,C,qb); ref_tri(r,A,B,C,qb,mem);
  tdraw(A,C,D,qb); ref_tri(r,A,C,D,qb,mem);
  compare_fb(r,"bilinear perspective");
  // 3. wrap and clamp addressing beyond the 16x16 texture edge.
  tm.load(2000,mk_rand_tex(16,777));
  TV E{30,20,400,255,12,12,1.5}, F{210,20,400,255,28,12,3.0};
  TV G{210,140,400,255,28,28,1.8}, Hv{30,140,400,255,12,28,2.4};
  for(int wrap=0;wrap<2;wrap++){
    for(int bil=0;bil<2;bil++){
      TexCfg qq{0,2000,4,wrap,bil,0,15,true};
      wipe(0x221100); r=ref_wipe(0x221100);
      tdraw(E,F,G,qq); ref_tri(r,E,F,G,qq,mem);
      tdraw(E,G,Hv,qq); ref_tri(r,E,G,Hv,qq,mem);
      compare_fb(r,wrap?"wrap addressing":"clamp addressing");
    }
  }
  // 4. 4-bit alpha blending, textured over textured and untextured over textured.
  TexCfg qa{0,base,5,1,1,1,6,true};
  wipe(0x0a3050); r=ref_wipe(0x0a3050);
  tdraw(A,B,C,qa); ref_tri(r,A,B,C,qa,mem);
  TexCfg qu{0x33cc66,0,0,0,0,1,5,false};
  TV u1{40,40,495,255,0,0,1},u2{200,40,495,255,0,0,1},u3{200,130,495,255,0,0,1},u4{40,130,495,255,0,0,1};
  tdraw(u1,u2,u3,qu); ref_tri(r,u1,u2,u3,qu,mem);
  tdraw(u1,u3,u4,qu); ref_tri(r,u1,u3,u4,qu,mem);
  compare_fb(r,"alpha blending");
  // 5. 16-bit depth: a one-unit depth difference must decide visibility.
  TV d1{10,10,0x8000,255,0,0,1},d2{150,10,0x8000,255,0,0,1},d3{150,150,0x8000,255,0,0,1},d4{10,150,0x8000,255,0,0,1};
  TexCfg qr{0xff0000,0,0,0,0,0,15,false}, qblue{0x0000ff,0,0,0,0,0,15,false}, qg{0x00ff00,0,0,0,0,0,15,false};
  wipe(0);
  auto flat=[&](int col,int depth,std::initializer_list<int> xs){return col;};
  {
    TV a=d1,b=d2,c=d3,d=d4;
    a.z=b.z=c.z=d.z=0x8000; tdraw(a,b,c,qr); tdraw(a,c,d,qr);
    TV e{60,10,0x7fff,255,0,0,1},f{200,10,0x7fff,255,0,0,1},g{200,150,0x7fff,255,0,0,1},h{60,150,0x7fff,255,0,0,1};
    tdraw(e,f,g,qblue); tdraw(e,g,h,qblue);
    TV i{100,10,0x8001,255,0,0,1},j{230,10,0x8001,255,0,0,1},k{230,150,0x8001,255,0,0,1},l{100,150,0x8001,255,0,0,1};
    tdraw(i,j,k,qg); tdraw(i,k,l,qg);
    require(readpx(30,50)==pack(0xff0000),"16-bit depth: far red survives");
    require(readpx(80,50)==pack(0x0000ff),"16-bit depth: nearer blue wins");
    require(readpx(120,50)==pack(0x0000ff),"16-bit depth: nearer blue stays");
    require(readpx(210,50)==pack(0x00ff00),"16-bit depth: one-unit-farther green passes empty region");
    require(readpx(30,120)==pack(0xff0000),"16-bit depth: red below overlap");
    require(readpx(210,120)==pack(0x00ff00),"16-bit depth: green below overlap");
  }
  puts("PASS texture nearest, bilinear, wrap, clamp, alpha and 16-bit depth");
}
