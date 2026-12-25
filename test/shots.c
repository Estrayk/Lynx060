/* Not part of the program: makes pictures of a game, as `run' does. */
/* shots.c - pictures of a game: shots boot.img game.lnx frames every outprefix */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/lynx.h"
static u8 *load(const char*n,u32*z){ FILE*f=fopen(n,"rb"); u8*p; if(!f)return 0; fseek(f,0,2);*z=ftell(f);rewind(f);p=malloc(*z);if(fread(p,1,*z,f)!=*z)return 0;fclose(f);return p; }
static void script(int f){ static unsigned rnd=1; static u8 dir; int k=f%90; rnd=rnd*1103515245+12345; if(f<300)return;
 if(k==0)L.joy|=f/90%6==4?JOY_OPT1:JOY_A; if(k==8)L.joy&=~(JOY_A|JOY_OPT1);
 if(f%70==0){static const u8 d[]={JOY_RIGHT,JOY_LEFT,JOY_DOWN,JOY_UP,JOY_RIGHT};L.joy&=~dir;dir=d[(rnd>>16)%5];L.joy|=dir;} }
int main(int c,char**v){ u32 a,b; u8*r=load(v[1],&a),*g=load(v[2],&b); int i,N=atoi(v[3]),E=atoi(v[4]); char n[512];
 if(!r||!g||!lynx_init(r,g,b,22050,4096)){puts("load");return 1;}
 for(i=1;i<=N;i++){ script(i); L.aud_pos=0; lynx_frame(); if(i%E)continue;
  { FILE*o; u8 pal[32]; int y,x,k=0; sprintf(n,"%s_%05d.ppm",v[5],i); lynx_ram_view(); o=fopen(n,"wb"); fprintf(o,"P6\n160 102\n255\n"); memcpy(pal,L.pal0,32);
   for(y=0;y<102;y++){ while(k<L.nplog&&L.plog[k].line<=y){pal[L.plog[k].reg]=L.plog[k].val;k++;} for(x=0;x<160;x++){ u8 p=L.ram[(u16)((L.dispcur&~3)+y*80+x/2)]; p=x&1?p&15:p>>4; fputc((pal[16+p]&15)*17,o);fputc(pal[p]*17,o);fputc((pal[16+p]>>4)*17,o);} } fclose(o); lynx_cpu_view(); } }
 return 0; }
