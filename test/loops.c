/* run.c - runs a game without a screen: run boot.img game.lnx frames out.ppm [statsfrom] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/lynx.h"
static u8 *load(const char*n,u32*z){ FILE*f=fopen(n,"rb"); u8*p; if(!f)return 0; fseek(f,0,2);*z=ftell(f);rewind(f);p=malloc(*z);if(fread(p,1,*z,f)!=*z)return 0;fclose(f);return p; }
void script(int f){ static unsigned rnd=1; static u8 dir; rnd=rnd*1103515245+12345; int k=f%40; /* the same as st.cpp */
 if(k==0)L.joy|=f/40%5==4?JOY_OPT1:JOY_A; if(k==8)L.joy&=~(JOY_A|JOY_OPT1);
 if(f%70==0){static const u8 d[]={JOY_RIGHT,JOY_LEFT,JOY_DOWN,JOY_UP};L.joy&=~dir;dir=d[(rnd>>16)&3];L.joy|=dir;} }
static u32 pcs[65536];
int main(int c,char**v){ u32 a,b; u8*r=load(v[1],&a),*g=load(v[2],&b); int i,N=atoi(v[3]),from=c>5?atoi(v[5]):0; FILE*o; FILE*w=c>6?fopen(v[6],"wb"):0; u32 t0=0; int maxlog=0,logf=0;
 if(!r||!g||!lynx_init(r,g,b,22050,4096)){puts("load");return 1;}
 for(i=0;i<N;i++){ script(i); if(i==from){L.stat_events=L.stat_slices=L.stat_io=L.stat_sprites=0;t0=L.T;} L.aud_pos=0; {extern void (*slice_hook)(void);} lynx_frame(); if(L.nplog){logf++; if(L.nplog>maxlog)maxlog=L.nplog;}
  if(w){int j;for(j=0;j<L.aud_pos;j++){int m=(L.aud_buf[0][j]+L.aud_buf[1][j]+L.aud_buf[2][j]+L.aud_buf[3][j])*64;fputc(m,w);fputc(m>>8,w);}} }
 { double s=(L.T-t0)/16e6; const char*n=strrchr(v[2],'/')+1; printf("%-26.26s pc=%04x hz=%.1f ev/s=%.0f slices/s=%.0f io/s=%.0f spr/s=%.0f palframes=%d maxlog=%d\n",n,L.cpu.pc,(N-from)/s,L.stat_events/s,L.stat_slices/s,L.stat_io/s,L.stat_sprites/s,logf,maxlog); }
 {extern u32 hookpc[65536];u32 t=0,q;int k,n;for(q=0;q<65536;q++)t+=hookpc[q];for(n=0;n<3;n++){u32 b=0,s=0;int lo,hi;for(q=0;q<65536;q++)if(hookpc[q]>hookpc[b])b=q;lo=b>10?b-10:0;hi=b+10;for(k=lo;k<hi;k++){s+=hookpc[k];}printf("W %2u%% %04x:",s*100/(t+1),b);for(k=b-8;k<(int)b+8;k++)printf(k==(int)b?" [%02x]":" %02x",L.ram[k&65535]);puts("");for(k=lo;k<hi;k++)hookpc[k]=0;}} lynx_ram_view(); o=fopen(v[4],"wb"); fprintf(o,"P6\n160 102\n255\n"); { u8 pal[32]; int y,x,k=0; memcpy(pal,L.pal0,32);
  for(y=0;y<102;y++){ while(k<L.nplog&&L.plog[k].line<=y){pal[L.plog[k].reg]=L.plog[k].val;k++;} for(x=0;x<160;x++){ u8 p=L.ram[(u16)((L.dispcur&~3)+y*80+x/2)]; p=x&1?p&15:p>>4; fputc((pal[16+p]&15)*17,o);fputc(pal[p]*17,o);fputc((pal[16+p]>>4)*17,o);} } } fclose(o); return 0; }
