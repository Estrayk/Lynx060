/* video.c - the screen conversions against plain C */
#include <stdio.h>
#include <string.h>
#include "../src/lynx.h"
struct lynx L;
int vid_diff(const u32 *, u32 *); void vid_chunky(const u8 *, u8 *, u8 *, const u32 *, int); void vid_chunky16(const u8 *, u8 *, u8 *, const u32 *, int); int vid_span(const u32 *, u32 *, int); void vid_mktab(u32 *, const u32 *); void vid_planar(const u8 *, u8 **, int, const u32 *);
void vid_turn(const u8*,const u8*,u8*,int); int vid_diffn(const u32*,u32*,int); void vid_map(const u8*,u8*,u8*,const u8*); void vid_chunky3(const u8*,u8*,int,const u32*,int); void vid_planar3(const u8*,u8**,int,const u32*,const u32*);
static u32 r(void){static u32 x=99;x^=x<<13;x^=x>>17;x^=x<<5;return x;}
int main(void){ static u32 hl[32],t[256],pt[256],line[20],cp[20],a[80],b[80],pl[4][12]; u8 pen[16],*pp[4]; int i,k,n,e=0;
 for(i=0;i<16;i++){pen[i]=r();hl[i]=pen[i]*0x01010000u;hl[16+i]=pen[i]*0x0101u;}
 vid_mktab(t,hl); for(i=0;i<256;i++){u32 w=0;int k;for(k=0;k<4;k++)w=(w<<8)|(((i>>(7-k))&1)*12|((i>>(3-k))&1)*3);pt[i]=w; if(t[i]!=(hl[i>>4]|hl[16+(i&15)]))e|=1;}
 for(i=0;i<4;i++)pp[i]=(u8*)pl[i];
 for(n=0;n<200;n++){ const u8*s=(u8*)line; for(k=0;k<20;k++)line[k]=r(); vid_chunky(s,(u8*)a,(u8*)b,t,20); for(k=0;k<320;k++){int p=s[k/4];p=k/2&1?p&15:p>>4;if(((u8*)a)[k]!=pen[p]||((u8*)b)[k]!=pen[p])e|=2;}
  memset(a,0,320); vid_chunky16(s,(u8*)a,(u8*)b,hl,20); for(k=0;k<320;k++){int p=s[k/4];p=k/2&1?p&15:p>>4;if(((u8*)a)[k]!=pen[p]||((u8*)b)[k]!=pen[p])e|=4;}
  vid_planar(s,pp,4,pt); for(k=0;k<320;k++){int p=s[k/4],q=0,j;p=k/2&1?p&15:p>>4;for(j=0;j<4;j++)q|=((((u8*)pl[j])[4+k/8]>>(7-(k&7)))&1)<<j;if(p!=q)e|=8;}
  memcpy(cp,line,80); if(vid_diff(line,cp))e|=16; cp[r()%20]^=1<<(r()&31); if(!vid_diff(line,cp)||memcmp(cp,line,80))e|=32; }
#define P(b,x) (((x)&1)?(b)[(x)/2]&15:(b)[(x)/2]>>4)
 { static u32 s1[20],s2[20],rot[160][13],px[16],t2[256],x3[256],big[3][80],pq[4][10],ad[20],bd[20]; u8 maps[64],pe[16],*q4[4];
  for(i=0;i<16;i++){pe[i]=r();px[i]=pe[i]*0x01010101u;maps[i]=pe[i]<<4;maps[16+i]=pe[i]&15;maps[32+i]=pe[i]&0xf0;maps[48+i]=pe[i]>>4;} for(i=0;i<4;i++)q4[i]=(u8*)pq[i];
  for(i=0;i<256;i++){u32 w=0;for(k=3;k>=0;k--)w=(w<<8)|(((i>>(4+k))&1)*2)|((i>>k)&1);t2[i]=w;w=0;for(k=7;k>=0;k--)w=(w<<3)|((i>>k&1)*7);x3[i]=w;}
  for(n=0;n<200;n++){ for(k=0;k<20;k++){s1[k]=r();s2[k]=r();} vid_turn((u8*)s1,(u8*)s2,(u8*)rot+7,52); for(k=0;k<160;k++){u8 v=((u8*)rot[k])[7];if(v!=(P((u8*)s1,k)<<4|P((u8*)s2,k)))e|=64;}
   vid_map((u8*)s1,(u8*)ad,(u8*)bd,maps); for(k=0;k<160;k++){int z=pe[P((u8*)s1,k)];if(P((u8*)ad,k)!=(z&15)||P((u8*)bd,k)!=z>>4)e|=128;}
   vid_chunky3((u8*)s1,(u8*)big,320,px,13); for(i=0;i<3;i++)for(k=0;k<312;k++)if(((u8*)big[i])[k]!=pe[P((u8*)s1,k/3)])e|=256;
   vid_planar3((u8*)s1,q4,0,t2,x3); for(k=0;k<320;k++){int z=0;for(i=0;i<4;i++)z|=(q4[i][k/8]>>(7-(k&7))&1)<<i; if(z!=(k<312?P((u8*)s1,k/3):0))e|=512;}
   { int z,l=n&1?13:20,f=-1,g=0,m=r()%4; for(k=0;k<20;k++)s2[k]=s1[k]; while(m--)s2[r()%l]^=1<<(r()&31); for(k=0;k<l;k++)if(s1[k]!=s2[k]){if(f<0)f=k;g=k;}
     z=vid_span(s1,s2,l); if(z!=(f<0?0:(f<<16|(g-f+1)))||memcmp(s1,s2,80))e|=2048;
     memset(big,0x77,sizeof big); l=1+r()%13; vid_chunky3((u8*)s1,(u8*)big,320,px,l); if(((u8*)big[1])[l*24-1]!=pe[P((u8*)s1,l*8-1)]||((u8*)big[1])[l*24]!=0x77)e|=4096;
     memset(big,0x77,sizeof big); l=1+r()%19; vid_chunky((u8*)s1,(u8*)big[0],(u8*)big[1],t,l); if(big[1][l*4-1]!=t[((u8*)s1)[l*4-1]]||big[1][l*4]!=0x77777777)e|=4096;
     memset(big,0x77,sizeof big); vid_chunky16((u8*)s1,(u8*)big[0],(u8*)big[1],hl,l); if(big[1][l*4-1]!=t[((u8*)s1)[l*4-1]]||big[1][l*4]!=0x77777777)e|=4096; }
   memcpy(s2,s1,80);if(vid_diffn(s1,s2,13))e|=1024;s2[r()%13]^=8;if(!vid_diffn(s1,s2,13)||memcmp(s1,s2,52))e|=1024; } }
 printf(e?"video: WRONG %x\n":"video: all fine\n",e); return e; }
