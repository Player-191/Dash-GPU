// Host computes vertex lighting. RTL interpolates intensity and depth.
struct Vertex { P p; int z,l; };
void shaded(int color, Vertex a, Vertex b, Vertex c){
  g.smooth_en=1;
  g.depth=a.z; g.depth_b=b.z; g.depth_c=c.z;
  g.light_a=a.l; g.light_b=b.l; g.light_c=c.l;
  tri(color,a.p,b.p,c.p);
  g.smooth_en=0;
}
void crossing(){
  const char* path=std::getenv("DASH_COMPARE_FRAMES");
  FILE* out=path ? fopen(path,"wb") : nullptr;
  require(!path || out,"open comparison output");
  // Opposite slopes with a tie at the midpoint. Both winding orders.
  for(int order=0;order<4;order++){
    wipe(0);
    for(int i=0;i<2;i++){
      bool blue=(order^i)&1;
      Vertex a={{0,0},blue?255:0,0}, b={{255,0},blue?0:255,255};
      Vertex c={{0,255},a.z,120};
      if(order&2) std::swap(b,c);
      shaded(blue?0x308bff:0xff8931,a,b,c);
    }
    for(int y=0;y<H;y++)for(int x=0;x<W;x++){
      int l=((2*x+1)*255+(2*y+1)*120)/510;
      // At x=127 both depths truncate to 127. Last draw wins.
      bool blue=x>127 || (x==127 && !(order&1));
      int color=blue?0x308bff:0xff8931, expected=0;
      for(int s:{0,8,16}) expected|=((((color>>s)&255)*l+127)/255)<<s;
      int pixel=readpx(x,y);
      if(out){ fputc(pixel&255,out); fputc(pixel>>8,out); }
      require(pixel==(x+y<254?pack(expected):0),"crossing or light mismatch");
    }
  }
  if(out) require(!ferror(out) && !fclose(out),"write comparison output");
  puts("PASS 153600 crossing samples including winding, depth ties and light ramp");
}
void planet(double direction, const char* name){
  wipe(0x080e24);
  g.depth=254;
  for(int i=1;i<108;i++){
    int x=(i*73)%238, y=(i*i*31+i*17)%158;
    tri(i%4?0x53678b:0xbbeaff,{x,y},{x+2,y},{x,y+2});
  }
  const double pi=acos(-1);
  auto sphere=[&](int u,int v)->Vertex{
    double a=u*pi/24, b=v*pi/24;
    double x=sin(b)*cos(a),y=cos(b),z=sin(b)*sin(a);
    double diffuse=std::max(0.,direction*.6*x-.64*y+.48*z);
    return {{120+int(round(54*x)),80+int(round(54*y))},
            128-int(round(54*z)),38+int(round(217*diffuse))};
  };
  auto panel=[](int color,Vertex a,Vertex b,Vertex c,Vertex d){
    shaded(color,a,b,c); shaded(color,c,d,a);
  };
  for(int j=0;j<24;j++)for(int i=0;i<48;i++)
    panel(0x43caff,sphere(i,j),sphere(i+1,j),sphere(i+1,j+1),sphere(i,j+1));
  auto ring=[&](int u,int r)->Vertex{
    double a=u*pi/64, x=r*cos(a),y=r*.32*sin(a);
    return {{120+int(round(.96*x+.28*y)),80+int(round(-.28*x+.96*y))},
            128-int(round(.947*r*sin(a))),205};
  };
  for(auto band:std::vector<std::vector<int>>{{65,69,0xda674d},{71,85,0xffbd6b},
                                              {85,90,0xffebaa},{94,97,0xf79851},{101,103,0xffdfa0}})
    for(int i=0;i<128;i++)
      panel(band[2],ring(i,band[0]),ring(i+1,band[0]),ring(i+1,band[1]),ring(i,band[1]));
  export_frame(name);
}
