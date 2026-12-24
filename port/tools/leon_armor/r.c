#include <math.h>
void tri(const float*V,int n,const unsigned char*T,int tw,int th,float*Z,unsigned char*I,int W,int H,int cull,float ref){
 for(int t=0;t<n;t++){const float*a=V+t*18,*b=a+6,*c=a+12;/*x y z u v shade*/
  float den=(b[1]-c[1])*(a[0]-c[0])+(c[0]-b[0])*(a[1]-c[1]);
  if(fabsf(den)<1e-6)continue; if(cull&&den*cull>0)continue;
  int x0=fmaxf(0,fminf(a[0],fminf(b[0],c[0]))),x1=fminf(W-1,fmaxf(a[0],fmaxf(b[0],c[0]))+1),y0=fmaxf(0,fminf(a[1],fminf(b[1],c[1]))),y1=fminf(H-1,fmaxf(a[1],fmaxf(b[1],c[1]))+1);
  for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++){float px=x+.5f,py=y+.5f;
   float l0=((b[1]-c[1])*(px-c[0])+(c[0]-b[0])*(py-c[1]))/den,l1=((c[1]-a[1])*(px-c[0])+(a[0]-c[0])*(py-c[1]))/den,l2=1-l0-l1;
   if(l0<0||l1<0||l2<0)continue; float z=l0*a[2]+l1*b[2]+l2*c[2]; if(z>=Z[y*W+x])continue;
   float u=l0*a[3]+l1*b[3]+l2*c[3],v=l0*a[4]+l1*b[4]+l2*c[4];u-=floorf(u);v-=floorf(v);
   const unsigned char*q=T+4*(((int)(v*th)%th)*tw+((int)(u*tw)%tw)); if(q[3]<ref)continue;
   Z[y*W+x]=z; float s=l0*a[5]+l1*b[5]+l2*c[5]; for(int k=0;k<3;k++){float o=q[k]*s;I[(y*W+x)*3+k]=o>255?255:o;}
 }}}
