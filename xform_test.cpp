// v0.8 hardware vertex-transform test: compares the RTL transform output
// (through rendered frames) with a bit-exact fixed-point model and a float
// projection sanity check.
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
void draw(bool clear,int col,int ax,int ay,int bx,int by,int cx,int cy,bool xf){
  g.clear=clear;g.xform_en=xf?1:0;g.color=col;
  g.ax=ax;g.ay=ay;g.bx=bx;g.by=by;g.cx=cx;g.cy=cy;
  g.depth=500;g.smooth_en=0;g.tex_en=0;g.blend_en=0;
  g.start=1;tick();g.start=0;g.clear=0;g.color=0;g.xform_en=0;
  int n=0;
  if(getenv("XFDBG")) fprintf(stderr,"start clear=%d xf=%d col=%06x busy0=%d done0=%d\n",(int)clear,(int)xf,col,(int)g.busy,(int)g.done);
  while(!g.done){
    require(g.busy && ++n<500000,"timeout");
    tick();
    if(getenv("XFDBG")) fprintf(stderr,"  n=%d busy=%d done=%d\n",n,(int)g.busy,(int)g.done);
  }
  if(g.busy){fprintf(stderr,"early busy clear=%d xf=%d col=%06x n=%d done=%d\n",(int)clear,(int)xf,col,n,(int)g.done);exit(1);}
}
int readpx(int x,int y){g.read_x=x;g.read_y=y;tick();return g.read_pixel;}
void xf_model(const long long m[16],const long long v[9],int ox[3],int oy[3]){
  for(int i=0;i<3;i++){
    long long cl[4];
    for(int r=0;r<4;r++){
      long long a=m[r*4+0]*v[i*3+0]+m[r*4+1]*v[i*3+1]+m[r*4+2]*v[i*3+2]+m[r*4+3]*4096;
      cl[r]=a>>12;
    }
    long long w=cl[3]<=0?1:cl[3];
    for(int k=0;k<2;k++){
      long long c=cl[k];bool neg=c<0;
      unsigned long long mag=neg?(unsigned long long)(-c):(unsigned long long)c;
      unsigned long long S=(unsigned long long)((k==0?W:H)*128);
      unsigned long long num=mag*S+(unsigned long long)(w>>1);
      unsigned long long q=(num/(unsigned long long)w)&0xFFFFFFULL;
      long long s8;
      if(k==0) s8=(long long)(W*128)+(neg?-(long long)q:(long long)q);
      else     s8=(long long)(H*128)-(neg?-(long long)q:(long long)q);
      long long p=(s8+128)>>8;
      if(p<0)p=0;if(p>1023)p=1023;
      if(k==0) ox[i]=(int)p;else oy[i]=(int)p;
    }
  }
}
int main(){
  g.reset=1;tick();g.reset=0;
  unsigned rng=0x1234abcdu;
  auto rnd=[&](){rng=rng*1664525u+1013904223u;return (int)(rng>>16);};
  int cases=0;double maxerr=0;
  for(int trial=0;trial<400 && cases<16;trial++){
    double yaw=((rnd()%628)-314)/100.0,pit=((rnd()%314)-157)/100.0,rol=((rnd()%628)-314)/100.0;
    double cy1=cos(yaw),sy1=sin(yaw),cp=cos(pit),sp=sin(pit),cr=cos(rol),sr=sin(rol);
    double Ry[3][3]={{cy1,0,sy1},{0,1,0},{-sy1,0,cy1}};
    double Rx[3][3]={{1,0,0},{0,cp,-sp},{0,sp,cp}};
    double Rz[3][3]={{cr,-sr,0},{sr,cr,0},{0,0,1}};
    double T1[3][3],R[3][3];
    for(int i=0;i<3;i++)for(int j=0;j<3;j++){
      T1[i][j]=Ry[i][0]*Rx[0][j]+Ry[i][1]*Rx[1][j]+Ry[i][2]*Rx[2][j];
    }
    for(int i=0;i<3;i++)for(int j=0;j<3;j++){
      R[i][j]=T1[i][0]*Rz[0][j]+T1[i][1]*Rz[1][j]+T1[i][2]*Rz[2][j];
    }
    long long m[16]={0};
    for(int r=0;r<3;r++)for(int c=0;c<3;c++) m[r*4+c]=lround(R[r][c]*4096.0);
    double tx=((rnd()%80)-40)/100.0,ty=((rnd()%80)-40)/100.0,tz=5.0+(rnd()%250)/100.0;
    m[3]=lround(tx*4096);m[7]=lround(ty*4096);m[11]=0;
    m[12]=m[8];m[13]=m[9];m[14]=m[10];m[15]=lround(tz*4096);
    m[8]=m[9]=m[10]=m[11]=0;
    long long v[9];
    for(int k=0;k<9;k++){double u=((rnd()%2400)-1200)/1000.0;v[k]=lround(u*4096.0);}
    int ox[3],oy[3];xf_model(m,v,ox,oy);
    bool ok=true;
    for(int i=0;i<3;i++) if(ox[i]<6||ox[i]>233||oy[i]<6||oy[i]>153) ok=false;
    long long area=(long long)(ox[1]-ox[0])*(oy[2]-oy[0])-(long long)(ox[2]-ox[0])*(oy[1]-oy[0]);
    if(!ok||area==0) continue;
    cases++;
    setM(m);setV(v);
    draw(true,0x101820,0,0,0,0,0,0,false);
    draw(false,0xff5028,0,0,0,0,0,0,true);
    std::vector<int> A(W*H);
    for(int y=0;y<H;y++)for(int x=0;x<W;x++) A[y*W+x]=readpx(x,y);
    draw(true,0x101820,0,0,0,0,0,0,false);
    draw(false,0xff5028,ox[0],oy[0],ox[1],oy[1],ox[2],oy[2],false);
    for(int y=0;y<H;y++)for(int x=0;x<W;x++){
      int b=readpx(x,y);
      if(b!=A[y*W+x]){char msg[128];snprintf(msg,sizeof msg,"transform mismatch case %d at (%d,%d): %06x vs %06x",cases,x,y,b,A[y*W+x]);require(false,msg);}
    }
    for(int i=0;i<3;i++){
      double vx=v[i*3],vy=v[i*3+1],vz=v[i*3+2];
      double cfx=(m[0]*vx+m[1]*vy+m[2]*vz)/4096.0/4096.0+m[3]/4096.0;
      double cfy=(m[4]*vx+m[5]*vy+m[6]*vz)/4096.0/4096.0+m[7]/4096.0;
      double cfw=(m[12]*vx+m[13]*vy+m[14]*vz)/4096.0/4096.0+m[15]/4096.0;
      double sx=W/2.0+(cfx/cfw)*(W/2.0);
      double sy=H/2.0-(cfy/cfw)*(H/2.0);
      double ex=fabs(sx-ox[i]),ey=fabs(sy-oy[i]);
      if(ex>maxerr)maxerr=ex; if(ey>maxerr)maxerr=ey;
      require(ex<2.0 && ey<2.0,"float projection mismatch");
    }
  }
  require(cases==16,"not enough valid cases");
  printf("PASS xform: %d random MVP triangles match fixed-point model, max float error %.2f px\n",cases,maxerr);
  return 0;
}
