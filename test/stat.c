/* run.c - runs a game without a screen: run boot.img game.lnx frames out.ppm [statsfrom] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/lynx.h"
static u8 *load(const char*n,u32*z){ FILE*f=fopen(n,"rb"); u8*p; if(!f)return 0; fseek(f,0,2);*z=ftell(f);rewind(f);p=malloc(*z);if(fread(p,1,*z,f)!=*z)return 0;fclose(f);return p; }
void script(int f){ static unsigned rnd=1; static u8 dir; rnd=rnd*1103515245+12345; int k=f%40; /* the same as st.cpp */
 if(k==0)L.joy|=f/40%5==4?JOY_OPT1:JOY_A; if(k==8)L.joy&=~(JOY_A|JOY_OPT1);
 if(f%70==0){static const u8 d[]={JOY_RIGHT,JOY_LEFT,JOY_DOWN,JOY_UP};L.joy&=~dir;dir=d[(rnd>>16)&3];L.joy|=dir;} }
extern int st_spr,st_skip,st_dec,st_rows,st_px,st_pxd,st_src,st_quad,st_fn[32];
int main(int c,char**v){ u32 a,b; u8*r=load(v[1],&a),*g=load(v[2],&b); int i,N=atoi(v[3]),from=c>5?atoi(v[5]):0; FILE*o; FILE*w=c>6?fopen(v[6],"wb"):0; u32 t0=0; int maxlog=0,logf=0;
 if(!r||!g||!lynx_init(r,g,b,22050,4096)){puts("load");return 1;}
 for(i=0;i<N;i++){ script(i); if(i==from){st_spr=st_skip=st_dec=st_rows=st_px=st_pxd=st_src=st_quad=0;memset(st_fn,0,sizeof st_fn);L.stat_events=L.stat_slices=L.stat_io=L.stat_sprites=0;t0=L.T;} L.aud_pos=0; lynx_frame(); if(L.nplog){logf++; if(L.nplog>maxlog)maxlog=L.nplog;}
  if(w){int j;for(j=0;j<L.aud_pos;j++){int m=(L.aud_buf[0][j]+L.aud_buf[1][j]+L.aud_buf[2][j]+L.aud_buf[3][j])*64;fputc(m,w);fputc(m>>8,w);}} }
 { double s=(L.T-t0)/16e6; const char*n=strrchr(v[2],'/')+1; {int q,n=N-from; printf("spr %d skip %d srclines %d dec %d rows %d px %d pxdec %d src %d |",st_spr/n,st_skip/n,st_quad/n,st_dec/n,st_rows/n,st_px/n,st_pxd/n,st_src/n);for(q=0;q<32;q++)if(st_fn[q]/n)printf(" %d:%d",q,st_fn[q]/n);puts("");} printf("%-26.26s pc=%04x hz=%.1f ev/s=%.0f slices/s=%.0f io/s=%.0f spr/s=%.0f palframes=%d maxlog=%d\n",n,L.cpu.pc,(N-from)/s,L.stat_events/s,L.stat_slices/s,L.stat_io/s,L.stat_sprites/s,logf,maxlog); }
 lynx_ram_view(); o=fopen(v[4],"wb"); fprintf(o,"P6\n160 102\n255\n"); { u8 pal[32]; int y,x,k=0; memcpy(pal,L.pal0,32);
  for(y=0;y<102;y++){ while(k<L.nplog&&L.plog[k].line<=y){pal[L.plog[k].reg]=L.plog[k].val;k++;} for(x=0;x<160;x++){ u8 p=L.ram[(u16)((L.dispcur&~3)+y*80+x/2)]; p=x&1?p&15:p>>4; fputc((pal[16+p]&15)*17,o);fputc(pal[p]*17,o);fputc((pal[16+p]>>4)*17,o);} } } fclose(o); return 0; }
