void cube_test(){
 g.reset=1;tick();g.reset=0;
 int faces[6][4]={{0,1,3,2},{4,5,7,6},{0,1,5,4},{2,3,7,6},{0,2,6,4},{1,3,7,5}};
 int col[]={0x2562cd,0x10b5ba,0xff9655,0xffcc77,0x304191,0x834cbc};
 for(int step=0;step<36;step++){
  double a=.68+step*acos(-1)/18,b=.48;
  P p[8];double z[8];
  for(int i=0;i<8;i++){
    double X=i&1?1:-1,Y=i&2?1:-1,Z=i&4?1:-1;
    double u=X*cos(a)+Z*sin(a),v=Z*cos(a)-X*sin(a);
    z[i]=Y*sin(b)+v*cos(b);
    p[i]={120+int(round(42*u)),80+int(round(42*(Y*cos(b)-v*sin(b))))};
  }
  std::vector<int> ref(W*H,pack(0x0a152b));
  for(int pass=0;pass<2;pass++){
   wipe(0x0a152b);
   for(int j=0;j<6;j++){
    int i=pass?5-j:j;auto f=faces[i];
    double center=(z[f[0]]+z[f[2]])/2;
    g.depth=int(round(128+100*center));
    quad(col[i],p[f[0]],p[f[1]],p[f[2]],p[f[3]]);
    if(center>=0 || pass)continue;
    for(int y=0;y<H;y++)for(int x=0;x<W;x++){
     int sign=0;
     for(int k=0;k<4;k++){
      P A=p[f[k]],B=p[f[(k+1)%4]];
      sign+=((B.x-A.x)*(y+.500000001-A.y)>(B.y-A.y)*(x+.500001-A.x))?1:-1;
     }
     if(abs(sign)==4)ref[y*W+x]=pack(col[i]);
    }
   }
   for(int i=0;i<W*H;i++)require(readpx(i%W,i/W)==ref[i],"cube mismatch");
  }
  if(!step)export_frame("cube.ppm");
 }
 puts("PASS 36 cube orientations x two face orders");
}
