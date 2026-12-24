/* lines.c - random lines through the C and the assembler inner loops */
#include <stdio.h>
#include <stdlib.h>
#include "../src/lynx.h"
#define suzy_lines c_lines
#define suzy_put c_put
#define suzy_xor c_xor
#define suzy_coll c_coll
#define suzy_mark c_mark
#define suzy_solid c_solid
#define suzy_paint c_paint
#undef SUZY_ASM
#define suzy_set_pens c_set_pens
#include "../src/suzy.c"
#undef suzy_lines
#undef suzy_put
#undef suzy_xor
#undef suzy_coll
#undef suzy_mark
#undef suzy_solid
#undef suzy_paint
void suzy_line_c(struct sline *, int);
void suzy_far(void){}
void suzy_put(const u8 *s, u8 *d, int n); void suzy_xor(const u8 *s, u8 *d, int n); int suzy_coll(const u8 *s, u8 *d, int n, u32 id, int best); void suzy_mark(const u8 *s, u8 *d, int n, u32 id); void suzy_solid(const u8*,u8*,int,int);
static u8 A[4096] __attribute__((aligned(16))),B[4096] __attribute__((aligned(16)));
static u32 r(void){static u32 x=12345;x^=x<<13;x^=x>>17;x^=x<<5;return x;}
int main(void){ int i,k,f,err=0; static u8 src[300]; u32 pen[16]; static int cnt[40];
 for(i=0;i<16;i++)pen[i]=(i*7+3&15)*0x01010101u;
 for(i=0;i<400000&&err<20;i++){ struct sline a,b; int len=r()%((r()&3)?20:254)+1; f=r()&31; for(k=0;k<len+4;k++)src[k]=(r()&7)?r():0;
  a.src=src;a.end=src+len;a.pen=pen;a.room=r()%600+1;a.acc=(r()&3)?0:(r()&3)?r()&255:r()&0xffff;a.hsiz=(r()&3)?r()&0x3ff:r()&0xffff; if(!(f&16)){a.acc=0;a.hsiz=0x100;}
  memset(A,0x55,4096);memset(B,0x55,4096); a.dst=A+(f&8?1500:1024);b=a;b.dst=B+(a.dst-A); if(f&8&&a.room>450)a.room=b.room=450;
  c_lines[f](&a);suzy_line_c(&b,f);
  { int ea=a.stop-A,eb=b.stop-B,bad=ea!=eb,lo=f&8?ea:a.dst-A,hi=f&8?1500:ea; if(!(f&8))lo=1024; if(!bad)for(k=lo;k<hi;k++)if(A[k]!=B[k]){bad=1;break;}
   if(bad){cnt[f]++; if(cnt[f]<3){err++;printf("fn %d len %d room %d acc %x hsiz %x: end %d/%d first %d %02x/%02x\n",f,len,a.room,a.acc,a.hsiz,ea-lo,eb-lo,k-lo,A[k],B[k]);}} } }
 for(i=0;i<100000&&err<30;i++){ int n=r()%5,x=0,y=0,w=r()%5; u8 s[48] __attribute__((aligned(4))); u32 id=(r()&15)*0x11111111u; for(k=0;k<48;k++)s[k]=(r()&3)?r()&15:0; for(k=0;k<64;k++)A[k]=B[k]=r();
  if(w==0){c_put(s,A+4,n);suzy_put(s,B+4,n);} if(w==1){c_xor(s,A+4,n);suzy_xor(s,B+4,n);} if(w==2){c_mark(s,A+4,n,id);suzy_mark(s,B+4,n,id);} if(w==3){x=r()&7;x=c_coll(s,A+4,n,id,k=x);y=suzy_coll(s,B+4,n,id,k);} if(w==4){int a=r()%39,b=a+1+r()%(40-a);c_solid(s,A+4,a,b);suzy_solid(s,B+4,a,b);}
  if(x!=y||memcmp(A,B,64)){if(cnt[33+w]++<2){err++;printf("step2 %d n %d %d/%d\n",w,n,x,y);}} }
 puts(err?"lines: WRONG":"lines: all fine"); return err; }
