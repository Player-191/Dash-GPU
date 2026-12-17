// Host geometry and lighting. All pixels are read through the GPU port.
constexpr double tau=6.283185307179586;
void panel(int c,Vertex a,Vertex b,Vertex d,Vertex e){
  shaded(c,a,b,d);shaded(c,a,d,e);
}
void spin(double t){
  Vertex v[8];
  double r=.55+.24*sin(t);
  for(int i=0;i<8;i++){
    double x=i&1?1:-1,y=i&2?1:-1,z=i&4?1:-1;
    double u=x*cos(t)+z*sin(t),w=z*cos(t)-x*sin(t);
    v[i]={{120+int(round(42*u)),80+int(round(42*(y*cos(r)-w*sin(r))))},
      128+int(round(42*(y*sin(r)+w*cos(r)))),255};
  }
  int f[][5]={{0,1,3,2,0x3483ff},{4,5,7,6,0x25d4bf},{0,1,5,4,0xffab55},
    {2,3,7,6,0xffcc77},{0,2,6,4,0xde5264},{1,3,7,5,0x8756ef}};
  for(auto& a:f) panel(a[4],v[a[0]],v[a[1]],v[a[2]],v[a[3]]);
}
void intersect(double t){
  for(int i=0;i<2;i++){
    int k=i?1:-1,offset=int(round(40*sin(t)));
    auto vertex=[&](int x,int y)->Vertex{
      return {{120+x,80+y+k*x/5},128+k*(x+offset),185+y};
    };
    panel(i?0xff813e:0x38cfff,vertex(-84,-36),vertex(84,-36),
          vertex(84,36),vertex(-84,36));
  }
}
void waves(double t){
  auto point=[&](int i,int j)->Vertex{
    double a=i*.36+t,b=j*.52-t;
    double h=12*cos(a)+8*sin(b);
    return {{8+i*7,43+j*5+int(round(h))},220-10*j,
            int(round(153+55*sin(a)+44*cos(b)))};
  };
  for(int j=0;j<16;j++)for(int i=0;i<32;i++)
    panel((i+j)%2?0x41c9e6:0x3473d5,point(i,j),point(i+1,j),
          point(i+1,j+1),point(i,j+1));
}
void torus(double t){
  auto point=[&](int i,int j)->Vertex{
    double a=tau*i/64,b=tau*j/20;
    double x=cos(a)*(46+19*cos(b)),y=sin(a)*(46+19*cos(b)),z=19*sin(b);
    double nx=cos(a)*cos(b),ny=sin(a)*cos(b),nz=sin(b);
    double c=cos(t),s=sin(t);
    double light=std::max(0.,-.48*(nx*c+nz*s)-.6*ny+.64*(nz*c-nx*s));
    return {{120+int(round(x*c+z*s)),80+int(round(y))},
      128-int(round(z*c-x*s)),40+int(round(215*light))};
  };
  for(int i=0;i<64;i++)for(int j=0;j<20;j++)
    panel(i%16<2?0xffb35e:0xab79ff,point(i,j),point(i+1,j),
          point(i+1,j+1),point(i,j+1));
}
int main(int argc,char** argv){
  require(argc==2,"supply scene index 0..5");
  int id=std::atoi(argv[1]);
  g.reset=1;tick();g.reset=0;
  for(int n=0;n<80;n++){
    char path[80]; std::snprintf(path,sizeof path,"frames/%03d.ppm",80*id+n);
    double t=tau*n/80;
    if(id==0){planet(-cos(t),path);continue;}
    if(id==4){g.depth=100;scene(int(round(38*sin(t))),int(round(2*cos(3*t))));}
    else {
      wipe(0x080e24);
      switch(id){
        case 1:spin(t);break;
        case 2:intersect(t);break;
        case 3:waves(t);break;
        case 5:torus(t);break;
        default:return 1;
      }
    }
    export_frame(path);
  }
}
