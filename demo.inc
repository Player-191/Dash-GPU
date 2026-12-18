// v0.6 textured demo scenes. The host performs vertex transform, perspective
// projection, vertex lighting and UV/w encoding; all rasterisation, depth,
// perspective-correct UV interpolation, filtering, blending and shading run
// in the RTL.

// ---------- small 3D toolkit ----------
struct V3d { double x,y,z; };
static V3d vmul(V3d a,double s){return {a.x*s,a.y*s,a.z*s};}
static V3d vsub(V3d a,V3d b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
static double vdot(V3d a,V3d b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static V3d vcross(V3d a,V3d b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
static V3d vnorm(V3d a){double l=sqrt(vdot(a,a)); if(l<1e-12)l=1; return {a.x/l,a.y/l,a.z/l};}
struct M3 { double m[3][3]; V3d t; };
static M3 m_ident(){M3 r{}; r.m[0][0]=r.m[1][1]=r.m[2][2]=1; return r;}
static M3 m_rotx(double a){M3 r=m_ident(); r.m[1][1]=cos(a); r.m[1][2]=-sin(a); r.m[2][1]=sin(a); r.m[2][2]=cos(a); return r;}
static M3 m_roty(double a){M3 r=m_ident(); r.m[0][0]=cos(a); r.m[0][2]=sin(a); r.m[2][0]=-sin(a); r.m[2][2]=cos(a); return r;}
static M3 m_rotz(double a){M3 r=m_ident(); r.m[0][0]=cos(a); r.m[0][1]=-sin(a); r.m[1][0]=sin(a); r.m[1][1]=cos(a); return r;}
static M3 m_trans(double x,double y,double z){M3 r=m_ident(); r.t={x,y,z}; return r;}
static V3d m_apply(const M3& A,V3d p){
  return {A.m[0][0]*p.x+A.m[0][1]*p.y+A.m[0][2]*p.z+A.t.x,
          A.m[1][0]*p.x+A.m[1][1]*p.y+A.m[1][2]*p.z+A.t.y,
          A.m[2][0]*p.x+A.m[2][1]*p.y+A.m[2][2]*p.z+A.t.z};
}
static V3d m_dir(const M3& A,V3d p){
  return {A.m[0][0]*p.x+A.m[0][1]*p.y+A.m[0][2]*p.z,
          A.m[1][0]*p.x+A.m[1][1]*p.y+A.m[1][2]*p.z,
          A.m[2][0]*p.x+A.m[2][1]*p.y+A.m[2][2]*p.z};
}
static M3 m_mul(const M3& A,const M3& B){
  M3 r;
  for(int i=0;i<3;i++)for(int j=0;j<3;j++){
    double s=0; for(int k=0;k<3;k++) s+=A.m[i][k]*B.m[k][j];
    r.m[i][j]=s;
  }
  r.t=m_apply(A,B.t);
  return r;
}
static V3d LDIR;
static int lit(V3d n){
  double d=vdot(LDIR,n); if(d<0)d=0;
  int l=int(lround(52+203*d)); if(l>255)l=255;
  return l;
}
static int log2v(int n){int k=0; while((1<<k)<n)k++; return k;}

// ---------- textures ----------
static int RGB(int r,int g,int b){
  if(r<0)r=0; if(r>255)r=255; if(g<0)g=0; if(g>255)g=255; if(b<0)b=0; if(b>255)b=255;
  return ((r>>3)<<11)|((g>>2)<<5)|(b>>3);
}
static int g_nextbase=0;
static int upload_tex(const std::vector<uint16_t>& t){
  int b=g_nextbase; tm.load(b,t); g_nextbase+=(int)t.size(); g_nextbase=(g_nextbase+63)&~63;
  return b;
}
static std::vector<uint16_t> t_checker(int n,int cells,int ca,int cb){
  std::vector<uint16_t> t(n*n);
  for(int v=0;v<n;v++)for(int u=0;u<n;u++){
    int c=(((u*cells)/n)+((v*cells)/n))&1;
    t[v*n+u]=(uint16_t)(c?RGB((ca>>16)&255,(ca>>8)&255,ca&255):RGB((cb>>16)&255,(cb>>8)&255,cb&255));
  }
  return t;
}
static std::vector<uint16_t> t_brick(int n){
  std::vector<uint16_t> t(n*n);
  int bh=n/4, bw=n/2;
  for(int v=0;v<n;v++)for(int u=0;u<n;u++){
    int row=v/bh, off=(row&1)?(bw/2):0;
    int bu=(u+off)%bw;
    bool mortar=(v%bh==0)||(bu==0);
    int sh=((u*7+v*13+row*5)%19)-9;
    int r=168+sh, g=74+sh/2, b=56+sh/2;
    if(mortar){ r=196; g=188; b=176; }
    t[v*n+u]=(uint16_t)RGB(r,g,b);
  }
  return t;
}
static std::vector<uint16_t> t_wood(int n){
  std::vector<uint16_t> t(n*n);
  for(int v=0;v<n;v++)for(int u=0;u<n;u++){
    double g=sin(u*0.55+sin(v*0.31)*1.7)*0.5+0.5;
    int sh=int(g*70);
    int r=120+sh, gg=78+sh*0.7, b=40+sh*0.35;
    if(u%16==0){ r-=40; gg-=28; b-=16; }
    t[v*n+u]=(uint16_t)RGB(r,gg,b);
  }
  return t;
}
static std::vector<uint16_t> t_stripes(int n){
  std::vector<uint16_t> t(n*n);
  for(int v=0;v<n;v++)for(int u=0;u<n;u++){
    int s=((u+v)/4)&3;
    int c=RGB(40+s*48,190-s*22,200-s*30);
    t[v*n+u]=(uint16_t)c;
  }
  return t;
}
static std::vector<uint16_t> t_dots(int n){
  std::vector<uint16_t> t(n*n);
  for(int v=0;v<n;v++)for(int u=0;u<n;u++){
    int du=(u%8)-4, dv=(v%8)-4;
    bool d=du*du+dv*dv<8;
    t[v*n+u]=(uint16_t)(d?RGB(255,214,96):RGB(70,40,110));
  }
  return t;
}
static std::vector<uint16_t> t_face(int n){
  std::vector<uint16_t> t(n*n);
  for(int v=0;v<n;v++)for(int u=0;u<n;u++){
    int r=232,g=186,b=140;
    // hair cap
    if(v<n/5){ r=60; g=42; b=30; }
    // eyes
    int du1=u-n*5/16, dv1=v-n*5/12, du2=u-n*11/16;
    if(du1*du1+dv1*dv1<10 || du2*du2+dv1*dv1<10){ r=30; g=30; b=46; }
    // mouth
    if(v==n*3/4 && u>n*3/8 && u<n*5/8){ r=160; g=64; b=68; }
    t[v*n+u]=(uint16_t)RGB(r,g,b);
  }
  return t;
}
static std::vector<uint16_t> t_shirt(int n){
  std::vector<uint16_t> t(n*n);
  for(int v=0;v<n;v++)for(int u=0;u<n;u++){
    bool s=((u/4+v/4)&1);
    t[v*n+u]=(uint16_t)(s?RGB(60,150,205):RGB(228,236,240));
  }
  return t;
}
static std::vector<uint16_t> t_pants(int n){
  std::vector<uint16_t> t(n*n);
  for(int v=0;v<n;v++)for(int u=0;u<n;u++){
    int sh=((u*3+v*5)%17)-8;
    t[v*n+u]=(uint16_t)RGB(42+sh/2,52+sh/2,92+sh/2);
  }
  return t;
}
static std::vector<uint16_t> t_glass(int n){
  std::vector<uint16_t> t(n*n);
  for(int v=0;v<n;v++)for(int u=0;u<n;u++){
    int r=30,g=64,b=110;
    bool frame=(u<2||v<2||u>=n-2||v>=n-2||u==n/2);
    if(frame){ r=180; g=190; b=200; }
    else { int h=((u+v)/3)%7; r+=h; g+=h*2; b+=h*3; }
    t[v*n+u]=(uint16_t)RGB(r,g,b);
  }
  return t;
}
static std::vector<uint16_t> t_wall(int n){
  std::vector<uint16_t> t(n*n);
  for(int v=0;v<n;v++)for(int u=0;u<n;u++){
    bool joint=(u%16==0)||(v%16==0);
    int sh=((u*5+v*11)%13)-6;
    int r=joint?92:142+sh, g=joint?96:126+sh, b=joint?104:120+sh;
    t[v*n+u]=(uint16_t)RGB(r,g,b);
  }
  return t;
}
static std::vector<uint16_t> t_road(int n){
  std::vector<uint16_t> t(n*n);
  for(int v=0;v<n;v++)for(int u=0;u<n;u++){
    int sh=((u*29+v*53)%37)-18;
    t[v*n+u]=(uint16_t)RGB(52+sh/2,54+sh/2,60+sh/2);
  }
  return t;
}
static std::vector<uint16_t> t_paint(int n){
  std::vector<uint16_t> t(n*n);
  for(int v=0;v<n;v++)for(int u=0;u<n;u++){
    int r=206,g=38,b=44;
    if(v>n*5/12 && v<n*7/12){ r=236; g=232; b=224; }
    if(v<3||v>=n-3){ r/=2; g/=2; b/=2; }
    int sh=((u*3+v)%9)-4;
    t[v*n+u]=(uint16_t)RGB(r+sh,g,b);
  }
  return t;
}
static std::vector<uint16_t> t_tire(int n){
  std::vector<uint16_t> t(n*n);
  double c=n/2.0;
  for(int v=0;v<n;v++)for(int u=0;u<n;u++){
    double du=u-c+0.5, dv=v-c+0.5, rr=sqrt(du*du+dv*dv);
    int g=int(40+18*sin(rr*1.4));
    if(rr>n*0.36) g+=24; // rim
    t[v*n+u]=(uint16_t)RGB(g,g,g+4);
  }
  return t;
}
static std::vector<uint16_t> t_skin(int n){
  std::vector<uint16_t> t(n*n);
  for(int v=0;v<n;v++)for(int u=0;u<n;u++){
    int sh=((u*2+v*3)%7)-3;
    t[v*n+u]=(uint16_t)RGB(232+sh,186+sh,140+sh);
  }
  return t;
}
static int B_CHK32,B_CHK32B,B_BRICK32,B_WOOD32,B_STRIPE32,B_DOTS32,B_FACE32,B_SHIRT32,B_PANTS32;
static int B_GLASS32,B_WALL32,B_ROAD32,B_PAINT32,B_TIRE32,B_SKIN32,B_BG64,B_CHK64;

static void demo_init(){
  LDIR=vnorm({-0.42,0.58,-0.62});
  B_CHK32=upload_tex(t_checker(32,4,0x3a7bd5,0xf0f0f0));
  B_CHK32B=upload_tex(t_checker(32,4,0xb05ce0,0x201028));
  B_BRICK32=upload_tex(t_brick(32));
  B_WOOD32=upload_tex(t_wood(32));
  B_STRIPE32=upload_tex(t_stripes(32));
  B_DOTS32=upload_tex(t_dots(32));
  B_FACE32=upload_tex(t_face(32));
  B_SHIRT32=upload_tex(t_shirt(32));
  B_PANTS32=upload_tex(t_pants(32));
  B_GLASS32=upload_tex(t_glass(32));
  B_WALL32=upload_tex(t_wall(32));
  B_ROAD32=upload_tex(t_road(32));
  B_PAINT32=upload_tex(t_paint(32));
  B_TIRE32=upload_tex(t_tire(32));
  B_SKIN32=upload_tex(t_skin(32));
  B_BG64=upload_tex(t_checker(64,8,0x1c2a4a,0x0c1424));
  B_CHK64=upload_tex(t_checker(64,8,0xe8e8e8,0x18181c));
}

// ---------- emission ----------
static const double FOC=150.0;
struct SV { int x,y,z,l; double u,v,w; };
static SV proj(V3d c,double u,double v,int l){
  double iw=1.0/c.z;
  int sx=120+int(lround(FOC*iw*c.x));
  int sy=80-int(lround(FOC*iw*c.y));
  long zd=lround(65536.0-32768.0*iw);
  if(zd<0)zd=0; if(zd>65535)zd=65535;
  return {sx,sy,(int)zd,l,u,v,c.z};
}
struct DrawT { int base,log2,bil,wrap,blend,alpha; };
// Screen-space vertex carrying already-encoded integer attributes.
struct EV { int x,y,z,l,uw,vw,iw; };
struct CV { double x,y,z,l,uw,vw,iw; };
static CV cvof(const SV& s){
  CV c; c.x=s.x; c.y=s.y; c.z=s.z; c.l=s.l;
  double i=lround(255.0/s.w); if(i<0)i=0; if(i>255)i=255; c.iw=i;
  double U=double(long(lround(s.u*256.0))&0xffff), V=double(long(lround(s.v*256.0))&0xffff);
  c.uw=floor((U*i+128.0)/256.0); c.vw=floor((V*i+128.0)/256.0);
  return c;
}
static CV clerp(const CV& A,const CV& B,double t){
  CV r;
  r.x=A.x+(B.x-A.x)*t; r.y=A.y+(B.y-A.y)*t; r.z=A.z+(B.z-A.z)*t; r.l=A.l+(B.l-A.l)*t;
  r.uw=A.uw+(B.uw-A.uw)*t; r.vw=A.vw+(B.vw-A.vw)*t; r.iw=A.iw+(B.iw-A.iw)*t;
  return r;
}
// Sutherland-Hodgman against the framebuffer rectangle [0,W]x[0,H]. All
// fragment attributes are linear in screen space, so clipping preserves
// the hardware-interpolated values on the retained part of the triangle.
static std::vector<CV> clip_screen(std::vector<CV> poly){
  struct Plane { int axis; double val; bool less; } pl[4]={{0,0.0,false},{0,double(W),true},{1,0.0,false},{1,double(H),true}};
  for(const Plane& p:pl){
    std::vector<CV> out;
    int n=(int)poly.size();
    for(int i=0;i<n;i++){
      const CV& A=poly[i]; const CV& B=poly[(i+1)%n];
      double va=p.axis?A.y:A.x, vb=p.axis?B.y:B.x;
      bool ina=p.less? va<=p.val : va>=p.val;
      bool inb=p.less? vb<=p.val : vb>=p.val;
      if(ina && inb) out.push_back(B);
      else if(ina && !inb){ double t=(p.val-va)/(vb-va); out.push_back(clerp(A,B,t)); }
      else if(!ina && inb){ double t=(p.val-va)/(vb-va); out.push_back(clerp(A,B,t)); out.push_back(B); }
    }
    poly.swap(out);
    if(poly.empty()) break;
  }
  return poly;
}
static int rnd_clamp(double v,double hi){
  long r=lround(v); if(r<0)r=0; if(r>hi)r=hi; return (int)r;
}
static EV evof(const CV& c){
  return {rnd_clamp(c.x,W),rnd_clamp(c.y,H),rnd_clamp(c.z,65535),rnd_clamp(c.l,255),
          rnd_clamp(c.uw,65535),rnd_clamp(c.vw,65535),rnd_clamp(c.iw,255)};
}
static void emit_ev(const EV& a,const EV& b,const EV& c,const DrawT& d){
  g.smooth_en=1; g.tex_en=1;
  g.depth=(unsigned short)a.z; g.depth_b=(unsigned short)b.z; g.depth_c=(unsigned short)c.z;
  g.light_a=a.l; g.light_b=b.l; g.light_c=c.l;
  g.uw_a=a.uw; g.uw_b=b.uw; g.uw_c=c.uw; g.vw_a=a.vw; g.vw_b=b.vw; g.vw_c=c.vw;
  g.iw_a=a.iw; g.iw_b=b.iw; g.iw_c=c.iw;
  g.tex_base=d.base; g.tex_log2=d.log2; g.tex_wrap=d.wrap; g.tex_bilinear=d.bil;
  g.blend_en=d.blend; g.alpha=d.alpha;
  issue(false,0,{a.x,a.y},{b.x,b.y},{c.x,c.y});
  g.smooth_en=0; g.tex_en=0; g.blend_en=0;
}
static void emit_tex(const SV& a,const SV& b,const SV& c,const DrawT& d){
  std::vector<CV> poly={cvof(a),cvof(b),cvof(c)};
  poly=clip_screen(std::move(poly));
  for(size_t i=1;i+1<poly.size();i++){
    emit_ev(evof(poly[0]),evof(poly[i]),evof(poly[i+1]),d);
  }
}
static void emit_solid(int col,const SV& a,const SV& b,const SV& c,int blend,int alpha){
  g.smooth_en=1; g.tex_en=0; g.blend_en=blend; g.alpha=alpha;
  g.depth=(unsigned short)a.z; g.depth_b=(unsigned short)b.z; g.depth_c=(unsigned short)c.z;
  g.light_a=a.l; g.light_b=b.l; g.light_c=c.l;
  g.uw_a=0; g.uw_b=0; g.uw_c=0; g.vw_a=0; g.vw_b=0; g.vw_c=0;
  g.iw_a=255; g.iw_b=255; g.iw_c=255;
  issue(false,col,{a.x,a.y},{b.x,b.y},{c.x,c.y});
  g.smooth_en=0; g.blend_en=0;
}
// Textured quad through an affine transform. p0->(u0,v0) p1->(u1,v0) etc.
static void quad3(const M3& base,V3d p0,V3d p1,V3d p2,V3d p3,V3d n,
                  int texbase,int ntex,double u0,double v0,double u1,double v1,int bil=1){
  int l=lit(m_dir(base,vnorm(n)));
  SV A=proj(m_apply(base,p0),u0,v0,l);
  SV B=proj(m_apply(base,p1),u1,v0,l);
  SV C=proj(m_apply(base,p2),u1,v1,l);
  SV D=proj(m_apply(base,p3),u0,v1,l);
  DrawT d{texbase,log2v(ntex),bil,1,0,15};
  emit_tex(A,B,C,d); emit_tex(A,C,D,d);
}
static void box(const M3& base,double cx,double cy,double cz,double hx,double hy,double hz,
                int texbase,int ntex,int bil=1,double u0=0,double v0=0,double u1=-1,double v1=-1){
  v1 = (v1<0) ? ntex : v1; u1 = (u1<0) ? ntex : u1;
  static const int faces[6][4]={{0,1,3,2},{4,5,7,6},{0,1,5,4},{2,3,7,6},{0,2,6,4},{1,3,7,5}};
  static const int fn[6][3]={{0,0,-1},{0,0,1},{0,-1,0},{0,1,0},{-1,0,0},{1,0,0}};
  V3d P[8];
  for(int i=0;i<8;i++) P[i]={cx+(i&1?hx:-hx),cy+(i&2?hy:-hy),cz+(i&4?hz:-hz)};
  for(int f=0;f<6;f++){
    const int* q=faces[f];
    V3d n={double(fn[f][0]),double(fn[f][1]),double(fn[f][2])};
    quad3(base,P[q[0]],P[q[1]],P[q[2]],P[q[3]],n,texbase,ntex,u0,v0,u1,v1,bil);
  }
}
static void cyl_z(const M3& base,double cx,double cy,double z0,double z1,double r,
                  int sides,int texbase,int ntex){
  for(int i=0;i<sides;i++){
    double a0=6.283185307179586*i/sides,a1=6.283185307179586*(i+1)/sides;
    V3d n={cos((a0+a1)/2),sin((a0+a1)/2),0};
    V3d p0={cx+r*cos(a0),cy+r*sin(a0),z0},p1={cx+r*cos(a1),cy+r*sin(a1),z0};
    V3d p2={cx+r*cos(a1),cy+r*sin(a1),z1},p3={cx+r*cos(a0),cy+r*sin(a0),z1};
    quad3(base,p0,p1,p2,p3,n,texbase,ntex,0,0,ntex,ntex/2,1);
  }
  for(int side=0;side<2;side++){
    double z=side?z1:z0;
    V3d n={0,0,side?1.0:-1.0};
    int l=lit(m_dir(base,n));
    for(int i=0;i<sides;i++){
      double a0=6.283185307179586*i/sides,a1=6.283185307179586*(i+1)/sides;
      SV A=proj(m_apply(base,{cx,cy,z}),ntex/2.0,ntex/2.0,l);
      SV B=proj(m_apply(base,{cx+r*cos(a0),cy+r*sin(a0),z}),ntex/2+ntex/2*cos(a0),ntex/2+ntex/2*sin(a0),l);
      SV C=proj(m_apply(base,{cx+r*cos(a1),cy+r*sin(a1),z}),ntex/2+ntex/2*cos(a1),ntex/2+ntex/2*sin(a1),l);
      DrawT d{texbase,log2v(ntex),1,1,0,15};
      emit_tex(A,B,C,d);
    }
  }
}

// ---------- scene 0: rotating textured cube ----------
static void sc_cube(double t){
  wipe(0x0a1020);
  // perspective floor
  {
    M3 id=m_ident();
    quad3(id,{-3.0,-1.35,2.6},{3.0,-1.35,2.6},{7.2,-1.35,7.6},{-7.2,-1.35,7.6},
          {0,1,0},B_CHK32,32,0,64,192,0,1);
  }
  static const int faces[6][4]={{0,1,3,2},{4,5,7,6},{0,1,5,4},{2,3,7,6},{0,2,6,4},{1,3,7,5}};
  static const int fn[6][3]={{0,0,-1},{0,0,1},{0,-1,0},{0,1,0},{-1,0,0},{1,0,0}};
  int tb[6]={B_CHK32,B_BRICK32,B_WOOD32,B_STRIPE32,B_DOTS32,B_CHK32B};
  double h=0.8;
  M3 base=m_mul(m_trans(0,0,4.6),m_mul(m_rotx(0.52),m_roty(t)));
  V3d P[8];
  for(int i=0;i<8;i++) P[i]={i&1?h:-h,i&2?h:-h,i&4?h:-h};
  for(int f=0;f<6;f++){
    const int* q=faces[f];
    V3d n={double(fn[f][0]),double(fn[f][1]),double(fn[f][2])};
    quad3(base,P[q[0]],P[q[1]],P[q[2]],P[q[3]],n,tb[f],32,0,0,32,32,1);
  }
}

// ---------- scene 1: low-poly textured car ----------
static void sc_car(double t){
  wipe(0x8fc7e8);
  M3 cam=m_mul(m_trans(0,0.18,4.4),m_rotx(-0.30));    // camera looking down at the road
  // road runs far to the horizon
  quad3(cam,{-12,-0.62,-4.0},{12,-0.62,-4.0},{28,-0.62,30.0},{-28,-0.62,30.0},
        {0,1,0},B_ROAD32,32,0,96,224,128,1);
  // car rotates
  M3 car=m_mul(cam,m_roty(t));
  box(car,0,0,0,1.12,0.24,0.50,B_PAINT32,32,1);
  box(car,-0.18,0.42,0,0.52,0.20,0.43,B_GLASS32,32,1);
  double wx[2]={-0.70,0.70}, wz[2]={-0.56,0.56};
  for(int i=0;i<2;i++)for(int j=0;j<2;j++){
    double z0=wz[j]-0.07,z1=wz[j]+0.07;
    cyl_z(car,wx[i],-0.34,z0,z1,0.28,10,B_TIRE32,32);
  }
}

// ---------- scene 2: textured character with limb swing ----------
static void sc_character(double t){
  wipe(0x9fc8e0);
  M3 id=m_ident();
  // floor in camera space, running to the horizon
  quad3(id,{-2.8,-0.95,1.4},{2.8,-0.95,1.4},{36,-0.95,40},{-36,-0.95,40},{0,1,0},B_CHK32,32,0,120,224,0,1);
  M3 body=m_mul(m_trans(0,-0.95,3.9),m_roty(0.35*sin(t)));
  double sw=0.62*sin(t*2.0);
  // torso, head
  box(body,0,1.04,0,0.30,0.32,0.17,B_SHIRT32,32,1);
  box(body,0,1.56,0,0.22,0.23,0.22,B_SKIN32,32,1);
  // face plate (slightly towards camera)
  quad3(body,{-0.21,1.35,-0.229},{0.21,1.35,-0.229},{0.21,1.77,-0.229},{-0.21,1.77,-0.229},
        {0,0,-1},B_FACE32,32,0,0,32,32,1);
  // arms
  for(int i=0;i<2;i++){
    double sx=i?0.37:-0.37;
    M3 arm=m_mul(body,m_mul(m_trans(sx,1.30,0),m_rotx(i?-sw:sw)));
    box(arm,0,-0.27,0,0.09,0.27,0.10,B_SHIRT32,32,1);
    box(arm,0,-0.63,0,0.08,0.11,0.09,B_SKIN32,32,1);
  }
  // legs
  for(int i=0;i<2;i++){
    double hx=i?0.15:-0.15;
    M3 leg=m_mul(body,m_mul(m_trans(hx,0.70,0),m_rotx(i?sw:-sw)));
    box(leg,0,-0.33,0,0.11,0.33,0.12,B_PANTS32,32,1);
  }
}

// ---------- scene 3: textured architectural environment ----------
static void sc_arch(double t){
  wipe(0x0d1226);
  M3 cam=m_mul(m_trans(0,0.1,0),m_rotx(-0.10));
  // floor tiles running under and beyond the room
  quad3(cam,{-4.2,-1.05,1.7},{4.2,-1.05,1.7},{24,-1.05,30},{-24,-1.05,30},{0,1,0},B_CHK32,32,0,96,224,0,1);
  // back wall + side walls
  quad3(cam,{-5.2,-1.05,8.6},{5.2,-1.05,8.6},{5.2,4.2,8.6},{-5.2,4.2,8.6},{0,0,-1},B_WALL32,32,0,128,104,0,1);
  quad3(cam,{-5.2,-1.05,1.9},{-5.2,-1.05,8.6},{-5.2,4.2,8.6},{-5.2,4.2,1.9},{1,0,0},B_WALL32,32,0,168,128,0,1);
  quad3(cam,{5.2,-1.05,8.6},{5.2,-1.05,1.9},{5.2,4.2,1.9},{5.2,4.2,8.6},{-1,0,0},B_WALL32,32,0,168,128,0,1);
  // ceiling / sky
  quad3(cam,{-5.2,4.2,8.6},{5.2,4.2,8.6},{5.2,4.2,1.9},{-5.2,4.2,1.9},{0,-1,0},B_BG64,64,0,0,64,64,1);
  // window with glass on the back wall
  quad3(cam,{-1.4,0.2,8.55},{1.4,0.2,8.55},{1.4,2.6,8.55},{-1.4,2.6,8.55},{0,0,-1},B_GLASS32,32,0,0,32,32,1);
  // pillars
  box(cam,-3.4,0.6,3.3,0.28,1.65,0.28,B_WALL32,32,1);
  box(cam,3.4,0.6,3.3,0.28,1.65,0.28,B_WALL32,32,1);
  box(cam,-3.4,0.6,6.3,0.28,1.65,0.28,B_WALL32,32,1);
  box(cam,3.4,0.6,6.3,0.28,1.65,0.28,B_WALL32,32,1);
  // a wooden crate
  M3 crate=m_mul(cam,m_mul(m_trans(1.6,-0.62,4.6),m_mul(m_roty(0.5+t*0.3),m_rotx(0.0))));
  box(crate,0,0,0,0.42,0.42,0.42,B_WOOD32,32,1);
}

// ---------- scene 4: transparent overlapping objects ----------
static void sc_glass(double t){
  wipe(0x0a1322);
  // full-screen textured background wall
  {
    SV a{0,0,13000,255,0,0,1.0},b{240,0,13000,255,128,0,1.0};
    SV c{240,160,13000,255,128,128,1.0},d{0,160,13000,255,0,128,1.0};
    DrawT dt{B_BG64,6,1,1,0,15};
    emit_tex(a,b,c,dt); emit_tex(a,c,d,dt);
  }
  // opaque card behind the glass panes
  {
    SV a{52,40,6500,255,0,0,1.0},b{150,40,6500,255,0,0,1.0},c{150,118,6500,255,0,0,1.0},d{52,118,6500,255,0,0,1.0};
    emit_solid(0x3b6ea5,a,b,c,0,15); emit_solid(0x3b6ea5,a,c,d,0,15);
  }
  // rotating translucent quads: red card, green card, textured checker pane
  auto pane=[&](double cx,double cy,double hw,double hh,double ang,int z,int col,int blend,int alpha){
    double c=cos(ang),s=sin(ang);
    auto rot=[&](double x,double y){return std::pair<int,int>{int(lround(cx+x*c-y*s)),int(lround(cy+x*s+y*c))};};
    auto p0=rot(-hw,-hh),p1=rot(hw,-hh),p2=rot(hw,hh),p3=rot(-hw,hh);
    SV A{p0.first,p0.second,z,255,0,0,5.0},Bv{p1.first,p1.second,z,255,0,0,5.0};
    SV C{p2.first,p2.second,z,255,0,0,5.0},D{p3.first,p3.second,z,255,0,0,5.0};
    emit_solid(col,A,Bv,C,blend,alpha); emit_solid(col,A,C,D,blend,alpha);
  };
  pane(96,84,50,32,0.45+0.25*sin(t),6300,0xd94040,1,6);
  pane(140,80,46,36,-0.35+0.2*cos(t),6200,0x32c060,1,6);
  // textured translucent checker pane
  {
    double cx=118+14*sin(t*2), cy=78+6*cos(t*2), hw=40, hh=30, ang=0.2*sin(t);
    double c=cos(ang),s=sin(ang);
    auto rot=[&](double x,double y,double u,double v){
      double rx=x*c-y*s, ry=x*s+y*c;
      return SV{int(lround(cx+rx)),int(lround(cy+ry)),6100,255,u,v,5.0};
    };
    SV A=rot(-hw,-hh,0,0),Bv=rot(hw,-hh,64,0),C=rot(hw,hh,64,64),D=rot(-hw,hh,0,64);
    DrawT d{B_CHK64,6,1,1,1,7};
    emit_tex(A,Bv,C,d); emit_tex(A,C,D,d);
  }
}

// ---------- scene 5: perspective-correct checkerboard test ----------
static void sc_checker(double t){
  wipe(0x0b1024);
  M3 cam=m_mul(m_trans(0,0.1-0.05*sin(t),0),m_mul(m_rotx(-0.30),m_roty(0.12*sin(t))));
  // big checker floor, repeated, running to a far edge
  quad3(cam,{-3.0,-1.15,2.0},{3.0,-1.15,2.0},{24.0,-1.15,34.0},{-24.0,-1.15,34.0},{0,1,0},B_CHK64,64,0,224,224,0,1);
  // two textured cubes resting on the board
  M3 cube=m_mul(cam,m_mul(m_trans(-0.9,-0.70,4.3),m_roty(t*1.0)));
  box(cube,0,0,0,0.45,0.45,0.45,B_STRIPE32,32,1);
  M3 cube2=m_mul(cam,m_mul(m_trans(1.0,-0.70,5.6),m_roty(-t*0.7)));
  box(cube2,0,0,0,0.45,0.45,0.45,B_BRICK32,32,1);
}

// ---------- scene 6: textured torus, 4,608 triangles ----------
static void sc_torus(double t){
  wipe(0x0a1020);
  M3 cam=m_mul(m_trans(0,0.16,5.6),m_rotx(-0.36));
  quad3(cam,{-4,-1.35,1.6},{4,-1.35,1.6},{26,-1.35,28},{-26,-1.35,28},{0,1,0},B_CHK64,64,0,224,224,0,1);
  const int NU=96,NV=24;
  const double R=1.25, r=0.46;
  auto tor=[&](int i,int j)->V3d{
    double a=6.283185307179586*i/NU, b=6.283185307179586*j/NV;
    double x=(R+r*cos(b))*cos(a), z=(R+r*cos(b))*sin(a), y=r*sin(b);
    double c=cos(t), s=sin(t);
    return {x*c+z*s, y, z*c-x*s};
  };
  for(int i=0;i<NU;i++)for(int j=0;j<NV;j++){
    V3d p0=tor(i,j),p1=tor(i+1,j),p2=tor(i+1,j+1),p3=tor(i,j+1);
    V3d n=vcross(vsub(p1,p0),vsub(p3,p0));
    if(vdot(m_dir(cam,vnorm(n)),LDIR)<0) n=vmul(n,-1.0);
    double u0=128.0*i/NU,u1=128.0*(i+1)/NU,v0=64.0*j/NV,v1=64.0*(j+1)/NV;
    quad3(cam,p0,p1,p2,p3,n,B_STRIPE32,32,u0,v0,u1,v1,1);
  }
}

// ---------- scene 7: high-overdraw depth rejection ----------
static void sc_overdraw(double t){
  wipe(0x0a1226);
  // nearest layer is drawn first, then 19 farther textured layers are
  // rejected by the early depth test without any texel fetch.
  auto layer=[&](int z,int cx,int cy,int hw,int hh,int base,int bil){
    double c=cos(0.05*sin(t)), s=sin(0.05*sin(t));
    auto rot=[&](double x,double y,double u,double v){
      double rx=x*c-y*s, ry=x*s+y*c;
      return SV{int(lround(cx+rx)),int(lround(cy+ry)),z,255,u,v,2.0};
    };
    SV A=rot(-hw,-hh,0,0),Bv=rot(hw,-hh,32,0),C=rot(hw,hh,32,32),D=rot(-hw,hh,0,32);
    DrawT d{base,5,bil,1,0,15};
    emit_tex(A,Bv,C,d); emit_tex(A,C,D,d);
  };
  int tb[6]={B_CHK32,B_CHK32B,B_DOTS32,B_BRICK32,B_WOOD32,B_STRIPE32};
  int near_k=int((t/6.283185307179586)*20)%20;
  for(int k=0;k<20;k++){
    int hw=62-2*(k%3), hh=44-2*(k%4);
    int b=tb[k%6];
    if(k==near_k) layer(2000,120,80,62,44,b,1);
    else layer(3000+k*100,120,80,hw,hh,b,1);
  }
}

// ---------- scene 8: multiple animated textured objects ----------
static void sc_multi(double t){
  wipe(0x9fc8e0);
  M3 id=m_ident();
  quad3(id,{-2.8,-0.95,1.4},{2.8,-0.95,1.4},{36,-0.95,40},{-36,-0.95,40},{0,1,0},B_CHK32,32,0,120,224,0,1);
  M3 base=m_mul(m_trans(0,-0.02,4.5),m_rotx(-0.26));
  int tb[9]={B_CHK32,B_BRICK32,B_WOOD32,B_STRIPE32,B_DOTS32,B_PAINT32,B_CHK32B,B_GLASS32,B_TIRE32};
  for(int k=0;k<9;k++){
    int gx=k%3, gy=k/3;
    double x=(gx-1)*1.32, z=gy*1.02;
    double bob=0.10*sin(t*1.0+k*0.8);
    M3 obj=m_mul(base,m_mul(m_trans(x,bob,z),m_roty(t*(0.6+0.11*k)+k*0.7)));
    box(obj,0,0,0,0.40,0.40,0.40,tb[k],32,1);
  }
}

// ---------- scene 9: textured courtyard showcase ----------
static void sc_showcase(double t){
  wipe(0x0b1024);
  double yaw=0.16*sin(t*0.9), pitch=-0.30+0.03*sin(t);
  M3 cam=m_mul(m_trans(0,0.44,6.5),m_mul(m_rotx(pitch),m_roty(yaw)));
  // room shell: checker floor, brick back wall, side walls, glass window, wooden door
  quad3(cam,{-14,-1.05,-3.2},{14,-1.05,-3.2},{30,-1.05,20},{-30,-1.05,20},{0,1,0},B_CHK64,64,0,224,224,0,1);
  quad3(cam,{-7,-1.05,8.6},{7,-1.05,8.6},{7,4.0,8.6},{-7,4.0,8.6},{0,0,-1},B_WALL32,32,0,104,168,0,1);
  quad3(cam,{-7,-1.05,-1.5},{-7,-1.05,8.6},{-7,4.0,8.6},{-7,4.0,-1.5},{1,0,0},B_WALL32,32,0,84,168,0,1);
  quad3(cam,{7,-1.05,8.6},{7,-1.05,-1.5},{7,4.0,-1.5},{7,4.0,8.6},{-1,0,0},B_WALL32,32,0,84,168,0,1);
  quad3(cam,{-2.4,0.2,8.55},{0.2,0.2,8.55},{0.2,2.8,8.55},{-2.4,2.8,8.55},{0,0,-1},B_GLASS32,32,0,32,32,0,1);
  quad3(cam,{2.3,-1.05,8.55},{3.9,-1.05,8.55},{3.9,1.2,8.55},{2.3,1.2,8.55},{0,0,-1},B_WOOD32,32,0,32,32,0,1);
  // spinning striped torus lying on the floor: 64 x 18 quads = 2,304 triangles
  {
    const int NU=64,NV=18; const double R=0.92,r=0.34;
    double cx=-0.30, cy=-1.05+r, cz=1.30;
    auto P=[&](int i,int j)->V3d{
      double a=6.283185307179586*i/NU, b=6.283185307179586*j/NV;
      double x=(R+r*cos(b))*cos(a), z=(R+r*cos(b))*sin(a), y=r*sin(b);
      double c=cos(t), s=sin(t);
      return {cx+x*c+z*s, cy+y, cz+z*c-x*s};
    };
    for(int i=0;i<NU;i++)for(int j=0;j<NV;j++){
      V3d p0=P(i,j),p1=P(i+1,j),p2=P(i+1,j+1),p3=P(i,j+1);
      V3d n=vcross(vsub(p1,p0),vsub(p3,p0));
      if(vdot(m_dir(cam,vnorm(n)),LDIR)<0) n=vmul(n,-1.0);
      double u0=128.0*i/NU,u1=128.0*(i+1)/NU,v0=64.0*j/NV,v1=64.0*(j+1)/NV;
      quad3(cam,p0,p1,p2,p3,n,B_STRIPE32,32,u0,v0,u1,v1,1);
    }
  }
  // two spinning cubes
  M3 c1=m_mul(cam,m_mul(m_trans(1.95,-0.43,0.45),m_mul(m_roty(t*1.3),m_rotx(0.5))));
  box(c1,0,0,0,0.62,0.62,0.62,B_PAINT32,32,1);
  M3 c2=m_mul(cam,m_mul(m_trans(-2.55,-0.45,0.25),m_mul(m_roty(-t*0.9),m_rotx(0.3))));
  box(c2,0,0,0,0.60,0.60,0.60,B_DOTS32,32,1);
  // wooden crate stack
  M3 cr=m_mul(cam,m_mul(m_trans(-4.35,-0.75,0.85),m_roty(0.35)));
  box(cr,0,0,0,0.32,0.32,0.32,B_WOOD32,32,1);
  M3 cr2=m_mul(cam,m_mul(m_trans(-4.30,-0.28,0.80),m_roty(0.9)));
  box(cr2,0,0,0,0.18,0.18,0.18,B_WOOD32,32,1);
  // translucent overlays: coloured pane + textured glass pane
  auto solidPane=[&](double cx,double cy,double hw,double hh,double ang,int z,int col,int alpha){
    double c=cos(ang), s=sin(ang);
    auto rot=[&](double x,double y){return std::pair<int,int>{int(lround(cx+x*c-y*s)),int(lround(cy+x*s+y*c))};};
    auto p0=rot(-hw,-hh),p1=rot(hw,-hh),p2=rot(hw,hh),p3=rot(-hw,hh);
    SV A{p0.first,p0.second,z,255,0,0,2.0},Bv{p1.first,p1.second,z,255,0,0,2.0};
    SV C{p2.first,p2.second,z,255,0,0,2.0},D{p3.first,p3.second,z,255,0,0,2.0};
    emit_solid(col,A,Bv,C,1,alpha); emit_solid(col,A,C,D,1,alpha);
  };
  solidPane(50,44,32,16,0.25+0.2*sin(t*1.1),1700,0xb040d0,5);
  {
    double hw=34, hh=19, ang=0.22*sin(t*1.3);
    double cx=188+10*sin(t*0.7), cy=44+4*cos(t*0.9);
    double c=cos(ang),s=sin(ang);
    auto rot=[&](double x,double y,double u,double v){
      double rx=x*c-y*s, ry=x*s+y*c;
      return SV{int(lround(cx+rx)),int(lround(cy+ry)),1500,255,u,v,2.0};
    };
    SV A=rot(-hw,-hh,0,0),Bv=rot(hw,-hh,32,0),C=rot(hw,hh,32,32),D=rot(-hw,hh,0,32);
    DrawT d{B_GLASS32,5,1,1,1,5};
    emit_tex(A,Bv,C,d); emit_tex(A,C,D,d);
  }
}


// ---------- scene 10: hardware shaders showcase ----------
static uint32_t sh_ins(int op,int rd,int ra,int rb,int rc){
  return ((uint32_t)op<<20)|((uint32_t)rd<<15)|((uint32_t)ra<<10)|((uint32_t)rb<<5)|(uint32_t)rc;
}
static void sh_pw(int addr,uint32_t w){g.sh_uwe=0;g.sh_pwe=1;g.sh_paddr=addr;g.sh_pdata=w&0xFFFFFF;tick();g.sh_pwe=0;}
static void sh_uw(int idx,long long v){g.sh_pwe=0;g.sh_uwe=1;g.sh_uaddr=idx;g.sh_udata=((uint32_t)v)&0xFFFFFF;tick();g.sh_uwe=0;}
static void sdraw(int col,int texbase,int bil,int entry,uint32_t* qv,double* uv){
  g.v0x=qv[0];g.v0y=qv[1];g.v0z=qv[2];g.v1x=qv[3];g.v1y=qv[4];g.v1z=qv[5];g.v2x=qv[6];g.v2y=qv[7];g.v2z=qv[8];
  g.xform_en=1;g.vsh_en=1;g.vsh_entry=0;g.fsh_en=1;g.fsh_entry=entry;
  g.tex_en=texbase>=0?1:0;g.tex_base=texbase<0?0:texbase;g.tex_log2=5;g.tex_wrap=1;g.tex_bilinear=bil;
  g.smooth_en=1;g.blend_en=0;g.alpha=15;
  g.depth=500;g.depth_b=500;g.depth_c=500;g.light_a=255;g.light_b=255;g.light_c=255;
  unsigned short uw[3],vw[3];
  for(int i=0;i<3;i++){
    long I=43;long U=lround(uv[i*2]*256.0)&0xffff;long V=lround(uv[i*2+1]*256.0)&0xffff;
    uw[i]=(unsigned short)((U*I+128)>>8);vw[i]=(unsigned short)((V*I+128)>>8);
  }
  g.uw_a=uw[0];g.uw_b=uw[1];g.uw_c=uw[2];g.vw_a=vw[0];g.vw_b=vw[1];g.vw_c=vw[2];
  g.iw_a=43;g.iw_b=43;g.iw_c=43;
  issue(false,col,{0,0},{0,0},{0,0});
  g.xform_en=0;g.vsh_en=0;g.fsh_en=0;g.tex_en=0;
}
static void sc_shaders(double t){
  static bool up=false;
  if(!up){
    int pc=0;
    for(int r=0;r<4;r++){
      sh_pw(pc++,sh_ins(4,8+r,0,16+r*4,0));
      sh_pw(pc++,sh_ins(5,8+r,1,16+r*4+1,8+r));
      sh_pw(pc++,sh_ins(5,8+r,2,16+r*4+2,8+r));
      sh_pw(pc++,sh_ins(5,8+r,3,16+r*4+3,8+r));
    }
    sh_pw(pc++,sh_ins(4,12,2,5,0)); sh_pw(pc++,sh_ins(3,12,4,12,0));
    sh_pw(pc++,sh_ins(7,12,12,6,0)); sh_pw(pc++,sh_ins(6,12,12,4,0));
    sh_pw(pc++,sh_ins(8,0,0,0,0));
    while(pc<32) sh_pw(pc++,sh_ins(0,0,0,0,0));
    sh_pw(pc++,sh_ins(1,8,1,0,0)); sh_pw(pc++,sh_ins(1,9,2,0,0)); sh_pw(pc++,sh_ins(1,10,3,0,0)); sh_pw(pc++,sh_ins(8,0,0,0,0));
    sh_pw(pc++,sh_ins(4,8,1,7,0)); sh_pw(pc++,sh_ins(4,9,2,7,0)); sh_pw(pc++,sh_ins(4,10,3,7,0)); sh_pw(pc++,sh_ins(8,0,0,0,0));
    sh_pw(pc++,sh_ins(3,8,4,1,0)); sh_pw(pc++,sh_ins(3,9,4,2,0)); sh_pw(pc++,sh_ins(3,10,4,3,0)); sh_pw(pc++,sh_ins(8,0,0,0,0));
    up=true;
  }
  sh_uw(0,255*4096); sh_uw(1,20*4096); sh_uw(2,0); sh_uw(3,3072);
  double ya=t,xa=0.35;
  double cy=cos(ya),sy=sin(ya),cx=cos(xa),sx=sin(xa);
  double R[3][3]={{cy,0,sy},{sx*sy,cx,-sx*cy},{-cx*sy,sx,cx*cy}};
  for(int r=0;r<3;r++)for(int c=0;c<3;c++) sh_uw(4+r*4+c,lround(R[r][c]*4096));
  sh_uw(4+12,0); sh_uw(4+13,0); sh_uw(4+14,0); sh_uw(4+15,lround(5.2*4096));
  wipe(0x0a1020);
  M3 cam=m_mul(m_trans(0,0.4,6.5),m_rotx(-0.30));
  quad3(cam,{-3,-1.15,2},{3,-1.15,2},{24,-1.15,34},{-24,-1.15,34},{0,1,0},B_CHK64,64,0,224,224,0,1);
  static const int faces[6][4]={{0,1,3,2},{4,5,7,6},{0,1,5,4},{2,3,7,6},{0,2,6,4},{1,3,7,5}};
  double cen[3][3]={{-1.45,0,0},{0,0.15,0.3},{1.45,-0.1,-0.2}};
  int tb[3]={B_CHK32,B_DOTS32,-1};
  int ent[3]={32,36,40};
  double h=0.55;
  for(int k=0;k<3;k++){
    auto qv=[&](int i){double x=cen[k][0]+((i&1)?h:-h),y=cen[k][1]+((i&2)?h:-h),z=cen[k][2]+((i&4)?h:-h);
      return (uint32_t)((long(lround(x*4096))&0x3FFFF)|((long(lround(y*4096))&0x3FFFF)<<0));};
    // build cube vertices as Q6.12 fields
    uint32_t V[8][3];
    for(int i=0;i<8;i++){
      V[i][0]=(uint32_t)(lround((cen[k][0]+((i&1)?h:-h))*4096)&0x3FFFF);
      V[i][1]=(uint32_t)(lround((cen[k][1]+((i&2)?h:-h))*4096)&0x3FFFF);
      V[i][2]=(uint32_t)(lround((cen[k][2]+((i&4)?h:-h))*4096)&0x3FFFF);
    }
    for(int f=0;f<6;f++){
      const int* q=faces[f];
      double fu[4]={0,32,32,0},fv[4]={0,0,32,32};
      for(int tri=0;tri<2;tri++){
        int a=q[tri==0?0:0],b=q[tri==0?1:2],c=q[tri==0?2:3];
        uint32_t qv[9]={V[a][0],V[a][1],V[a][2],V[b][0],V[b][1],V[b][2],V[c][0],V[c][1],V[c][2]};
        int ia=(tri==0)?0:0,ib=(tri==0)?1:2,ic=(tri==0)?2:3;
        double uv[6]={fu[ia],fv[ia],fu[ib],fv[ib],fu[ic],fv[ic]};
        // tex base must be positive for texbase>=0 test; B_* are positive
        sdraw(k==2?0x9cd0f0:0,tb[k],1,ent[k],qv,uv);
      }
    }
  }
}

// ---------- scene 11: imported textured mesh (assets/spot.obj, CC0) ----------
// Spot (Keenan Crane 3D Model Repository, CC0 1.0) is stored as a real OBJ
// and converted by tools/obj_import.py / tools/tex_import.py into
// assets/spot_mesh.h and assets/spot_tex.h.  The mesh carries object-space
// positions, smooth vertex normals and UVs; per frame the host applies the
// camera*model transform per vertex for lighting and perspective UV
// encoding, while the RTL does the matrix transform + clipping + raster
// (DASH_MODEL_HOST=1 selects the older host-projection foreground path for
// comparison).
#include "assets/spot_mesh.h"
#include "assets/spot_tex.h"

struct MV { V3d p, n; double u, v; };
static std::vector<MV> g_mesh_v;
static std::vector<uint16_t> g_mesh_i;
static int g_spot_tex=-1, g_tile_tex=-1;
// Low-contrast slate floor tiles (8x8 tiles with grout lines) so the
// imported model stays the focus and distant checker aliasing stays subtle.
static std::vector<uint16_t> t_tiles(int n){
  std::vector<uint16_t> t(n*n);
  for(int v=0;v<n;v++)for(int u=0;u<n;u++){
    bool grout=(u%8<2)||(v%8<2);
    int c=(((u/8)+(v/8))&1);
    int r=c?62:48, g=c?74:60, b=c?96:82;
    int sh=((u*7+v*11)%7)-3;
    if(grout){ r=76; g=90; b=114; } else { r+=sh; g+=sh; b+=sh; }
    t[v*n+u]=(uint16_t)RGB(r,g,b);
  }
  return t;
}
static void model_init(){
  if(!g_mesh_v.empty()) return;
  g_mesh_v.resize(SPOT_NV);
  for(int i=0;i<SPOT_NV;i++){
    MV m;
    m.p={SPOT_POS[3*i]/double(SPOT_POS_SCALE),SPOT_POS[3*i+1]/double(SPOT_POS_SCALE),SPOT_POS[3*i+2]/double(SPOT_POS_SCALE)};
    m.n=vnorm({SPOT_NRM[3*i]/127.0,SPOT_NRM[3*i+1]/127.0,SPOT_NRM[3*i+2]/127.0});
    m.u=SPOT_UV[2*i]/65535.0; m.v=SPOT_UV[2*i+1]/65535.0;
    g_mesh_v[i]=m;
  }
  g_mesh_i.assign(SPOT_IDX,SPOT_IDX+SPOT_NT*3);
  std::vector<uint16_t> t(SPOT_TEX_N*SPOT_TEX_N);
  for(int i=0;i<SPOT_TEX_N*SPOT_TEX_N;i++) t[i]=SPOT_TEX[i];
  g_spot_tex=upload_tex(t);
  g_tile_tex=upload_tex(t_tiles(64));
}
static M3 m_scale(double s){M3 r=m_ident(); r.m[0][0]=r.m[1][1]=r.m[2][2]=s; return r;}

// ---- hardware foreground path: Q6.12 matrix + clip.sv + texture ----
// Rows 0/1 are pre-scaled by FOC/(W/2) and FOC/(H/2) so the RTL viewport
// transform (W/2 + W/2*x/w) has the same focal length as proj().
static void hw_matrix(const M3& M,int mq[4][4]){
  const double SX=FOC/(W/2.0), SY=FOC/(H/2.0);
  auto q=[&](double v){ long r=lround(v*4096.0); if(r<-131072)r=-131072; if(r>131071)r=131071; return (int)r; };
  for(int j=0;j<3;j++){
    mq[0][j]=q(SX*M.m[0][j]); mq[1][j]=q(SY*M.m[1][j]);
    mq[2][j]=0; mq[3][j]=q(M.m[2][j]);
  }
  mq[0][3]=q(SX*M.t.x); mq[1][3]=q(SY*M.t.y); mq[2][3]=0; mq[3][3]=q(M.t.z);
}
static void hw_set_matrix(const int mq[4][4]){
  g.m00=(uint32_t)(mq[0][0]&0x3FFFF); g.m01=(uint32_t)(mq[0][1]&0x3FFFF);
  g.m02=(uint32_t)(mq[0][2]&0x3FFFF); g.m03=(uint32_t)(mq[0][3]&0x3FFFF);
  g.m10=(uint32_t)(mq[1][0]&0x3FFFF); g.m11=(uint32_t)(mq[1][1]&0x3FFFF);
  g.m12=(uint32_t)(mq[1][2]&0x3FFFF); g.m13=(uint32_t)(mq[1][3]&0x3FFFF);
  g.m20=(uint32_t)(mq[2][0]&0x3FFFF); g.m21=(uint32_t)(mq[2][1]&0x3FFFF);
  g.m22=(uint32_t)(mq[2][2]&0x3FFFF); g.m23=(uint32_t)(mq[2][3]&0x3FFFF);
  g.m30=(uint32_t)(mq[3][0]&0x3FFFF); g.m31=(uint32_t)(mq[3][1]&0x3FFFF);
  g.m32=(uint32_t)(mq[3][2]&0x3FFFF); g.m33=(uint32_t)(mq[3][3]&0x3FFFF);
}
// One triangle through the RTL matrix unit + clipper.  vv carries
// object-space position/normal and OBJ uv (u*ntex and (1-v)*ntex are the
// texel coordinates in texture memory).  w for the texture encoding comes
// from the same quantized matrix row 3 that the hardware multiplies.
static void hw_tri(const MV* vv,const M3& cam,const M3& mdl,const int mq[4][4],
                   int texbase,int ntex,int wrap){
  long qv[3][3]; unsigned short uw[3],vw[3]; unsigned char iw[3]; int zd[3], ld[3];
  for(int i=0;i<3;i++){
    qv[i][0]=lround(vv[i].p.x*4096.0); qv[i][1]=lround(vv[i].p.y*4096.0); qv[i][2]=lround(vv[i].p.z*4096.0);
    double w=(mq[3][0]*qv[i][0]+mq[3][1]*qv[i][1]+mq[3][2]*qv[i][2]+(long long)mq[3][3]*4096)/16777216.0;
    int iwi=rnd_clamp(255.0/w,255); iw[i]=(unsigned char)iwi;
    long U=lround(vv[i].u*ntex*256.0)&0xffff, V=lround((1.0-vv[i].v)*ntex*256.0)&0xffff;
    uw[i]=(unsigned short)(((U*iwi+128)>>8)&0xffff);
    vw[i]=(unsigned short)(((V*iwi+128)>>8)&0xffff);
    zd[i]=rnd_clamp(65536.0-32768.0/w,65535);
    ld[i]=lit(vnorm(m_dir(cam,m_dir(mdl,vv[i].n))));
  }
  g.v0x=(uint32_t)(qv[0][0]&0x3FFFF); g.v0y=(uint32_t)(qv[0][1]&0x3FFFF); g.v0z=(uint32_t)(qv[0][2]&0x3FFFF);
  g.v1x=(uint32_t)(qv[1][0]&0x3FFFF); g.v1y=(uint32_t)(qv[1][1]&0x3FFFF); g.v1z=(uint32_t)(qv[1][2]&0x3FFFF);
  g.v2x=(uint32_t)(qv[2][0]&0x3FFFF); g.v2y=(uint32_t)(qv[2][1]&0x3FFFF); g.v2z=(uint32_t)(qv[2][2]&0x3FFFF);
  g.depth=(unsigned short)zd[0]; g.depth_b=(unsigned short)zd[1]; g.depth_c=(unsigned short)zd[2];
  g.light_a=ld[0]; g.light_b=ld[1]; g.light_c=ld[2];
  g.uw_a=uw[0]; g.uw_b=uw[1]; g.uw_c=uw[2];
  g.vw_a=vw[0]; g.vw_b=vw[1]; g.vw_c=vw[2];
  g.iw_a=iw[0]; g.iw_b=iw[1]; g.iw_c=iw[2];
  g.tex_base=texbase; g.tex_log2=log2v(ntex); g.tex_wrap=wrap; g.tex_bilinear=1;
  issue(false,0,{0,0},{0,0},{0,0});
}

// ---- host projection path (scenes 0..9 style) for A/B comparison ----
static void host_tri(const M3& cam,const M3& mdl,const MV& a,const MV& b,const MV& c,
                     int texbase,int ntex,int wrap){
  DrawT d{texbase,log2v(ntex),1,wrap,0,15};
  SV s[3];
  const MV* vv[3]={&a,&b,&c};
  for(int i=0;i<3;i++){
    V3d cpos=m_apply(cam,m_apply(mdl,vv[i]->p));
    int l=lit(vnorm(m_dir(cam,m_dir(mdl,vv[i]->n))));
    s[i]=proj(cpos,vv[i]->u*ntex,(1.0-vv[i]->v)*ntex,l);
  }
  emit_tex(s[0],s[1],s[2],d);
}

static void sc_model(double t){
  model_init();
  bool host=std::getenv("DASH_MODEL_HOST")!=nullptr;
  wipe(0x0b1024);
  // Camera sways around the model; the model makes one full turn per loop
  // (t = 2*pi*n/80), starting face-on to the camera (Spot faces -z).
  M3 cam=m_mul(m_trans(0,0.30,4.8),m_mul(m_rotx(-0.26),m_roty(0.28*sin(t))));
  double scale=1.25;   // DASH_MODEL_SCALE overrides for clipped-frame checks
  if(const char* e=std::getenv("DASH_MODEL_SCALE")) scale=std::atof(e);
  M3 mdl=m_mul(m_trans(0,-0.129,-0.2376),m_mul(m_roty(t),m_scale(scale)));
  // Slate tile floor laid out like scenes 0..9 (texture 0..96 texels across
  // the near edge, 0..128 into the distance); two triangles emitted through
  // the emit_tex path.  The near edge is narrow so every corner stays well
  // in front of the camera while the camera yaws.
  {
    const double fy=-1.05;
    M3 id=m_ident();
    V3d fn={0,1,0};
    static const V3d fp[4]={{-5,fy,-3.2},{5,fy,-3.2},{24,fy,22},{-24,fy,22}};
    static const double fu[4]={0,96,96,0}, fv[4]={128,128,0,0}; // texel coords (u, v down)
    MV fl[4];
    for(int i=0;i<4;i++) fl[i]={fp[i],fn,fu[i]/64.0,1.0-fv[i]/64.0};
    host_tri(cam,id,fl[0],fl[1],fl[2],g_tile_tex,64,1);
    host_tri(cam,id,fl[0],fl[2],fl[3],g_tile_tex,64,1);
  }
  if(host){
    for(size_t k=0;k<g_mesh_i.size();k+=3)
      host_tri(cam,mdl,g_mesh_v[g_mesh_i[k]],g_mesh_v[g_mesh_i[k+1]],g_mesh_v[g_mesh_i[k+2]],
               g_spot_tex,SPOT_TEX_N,1);
  }else{
    int mq[4][4];
    hw_matrix(m_mul(cam,mdl),mq);
    hw_set_matrix(mq);
    g.xform_en=1; g.clip_en=1; g.vsh_en=0; g.fsh_en=0;
    g.smooth_en=1; g.tex_en=1; g.blend_en=0; g.alpha=15;
    for(size_t k=0;k<g_mesh_i.size();k+=3){
      MV tri[3]={g_mesh_v[g_mesh_i[k]],g_mesh_v[g_mesh_i[k+1]],g_mesh_v[g_mesh_i[k+2]]};
      hw_tri(tri,cam,mdl,mq,g_spot_tex,SPOT_TEX_N,1);
    }
    g.xform_en=0; g.clip_en=0; g.tex_en=0; g.smooth_en=0; g.blend_en=0;
  }
}

static void demo_scene(int id,double t){
  switch(id){
    case 0: sc_cube(t); break;
    case 1: sc_car(t); break;
    case 2: sc_character(t); break;
    case 3: sc_arch(t); break;
    case 4: sc_glass(t); break;
    case 5: sc_checker(t); break;
    case 6: sc_torus(t); break;
    case 7: sc_overdraw(t); break;
    case 8: sc_multi(t); break;
    case 9: sc_showcase(t); break;
    case 10: sc_shaders(t); break;
    case 11: sc_model(t); break;
  }
}
int main(int argc,char** argv){
  require(argc==2,"supply scene index 0..11");
  int id=std::atoi(argv[1]);
  demo_init();
  g.reset=1;tick();g.reset=0;
  int frames=80;
  if(const char* e=std::getenv("DASH_FRAMES")) frames=std::atoi(e);
  if(frames<1||frames>80) frames=80;
  // Optional frame subset for parallel evidence renders (default: all).
  int first=0,last=frames-1;
  if(const char* e=std::getenv("DASH_FIRST")) first=std::atoi(e);
  if(const char* e=std::getenv("DASH_LAST")) last=std::atoi(e);
  if(first<0) first=0; if(last>=frames) last=frames-1;
  for(int n=first;n<=last;n++){
    char path[80]; std::snprintf(path,sizeof path,"frames/%03d.ppm",80*id+n);
    double t=6.283185307179586*n/80;
    demo_scene(id,t);
    export_frame(path);
  }
  return 0;
}
