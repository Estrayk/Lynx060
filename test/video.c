/* video.c - the screen conversions against plain C */
#include <stdio.h>
#include <string.h>
#include "../src/lynx.h"
struct lynx L;
int vid_diff(const u32 *, u32 *); void vid_chunky(const u8 *, u8 *, u8 *, const u32 *); void vid_chunky16(const u8 *, u8 *, u8 *, const u32 *); void vid_mktab(u32 *, const u32 *); void vid_planar(const u8 *, u8 **, int, const u32 *);
static u32 r(void){static u32 x=99;x^=x<<13;x^=x>>17;x^=x<<5;return x;}
int main(void){ static u32 hl[32],t[256],pt[256],line[20],cp[20],a[80],b[80],pl[4][12]; u8 pen[16],*pp[4]; int i,k,n,e=0;
 for(i=0;i<16;i++){pen[i]=r();hl[i]=pen[i]*0x01010000u;hl[16+i]=pen[i]*0x0101u;}
 vid_mktab(t,hl); for(i=0;i<256;i++){u32 w=0;int k;for(k=0;k<4;k++)w=(w<<8)|(((i>>(7-k))&1)*12|((i>>(3-k))&1)*3);pt[i]=w; if(t[i]!=(hl[i>>4]|hl[16+(i&15)]))e|=1;}
 for(i=0;i<4;i++)pp[i]=(u8*)pl[i];
 for(n=0;n<200;n++){ const u8*s=(u8*)line; for(k=0;k<20;k++)line[k]=r(); vid_chunky(s,(u8*)a,(u8*)b,t); for(k=0;k<320;k++){int p=s[k/4];p=k/2&1?p&15:p>>4;if(((u8*)a)[k]!=pen[p]||((u8*)b)[k]!=pen[p])e|=2;}
  memset(a,0,320); vid_chunky16(s,(u8*)a,(u8*)b,hl); for(k=0;k<320;k++){int p=s[k/4];p=k/2&1?p&15:p>>4;if(((u8*)a)[k]!=pen[p]||((u8*)b)[k]!=pen[p])e|=4;}
  vid_planar(s,pp,4,pt); for(k=0;k<320;k++){int p=s[k/4],q=0,j;p=k/2&1?p&15:p>>4;for(j=0;j<4;j++)q|=((((u8*)pl[j])[4+k/8]>>(7-(k&7)))&1)<<j;if(p!=q)e|=8;}
  memcpy(cp,line,80); if(vid_diff(line,cp))e|=16; cp[r()%20]^=1<<(r()&31); if(!vid_diff(line,cp)||memcmp(cp,line,80))e|=32; }
 printf(e?"video MAL %x\n":"video: todo bien\n",e); return e; }
