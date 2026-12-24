/* ee.c - runs a cartridge of eetest.c twice, the second time with the EEPROM of the first */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/lynx.h"
static u8 *load(const char*n,u32*z){ FILE*f=fopen(n,"rb"); u8*p; if(!f)return 0; fseek(f,0,2);*z=ftell(f);rewind(f);p=malloc(*z);if(fread(p,1,*z,f)!=*z)return 0;fclose(f);return p; }
int main(int c,char**v){ u32 a,b; u8*r=load(v[1],&a),*g=load(v[2],&b); static u8 keep[2048]; int i,run; g[60]=atoi(v[3]);
 for(run=0;run<2;run++){ if(!lynx_init(r,g,b,22050,4096)){puts("load");return 1;} if(run)memcpy(L.ee.data,keep,2048);
  for(i=0;i<3600&&L.ram[0xe800]!=0xa5;i++){L.aud_pos=0;lynx_frame();}
  printf("%s run %d: frames %d done %02x, kept from before %d, wrong %04x, size %u changed %d\n",strrchr(v[2],'/')+1,run,i,L.ram[0xe800],L.ram[0xe802]|L.ram[0xe803]<<8,L.ram[0xe804]|L.ram[0xe805]<<8,L.ee.size,L.ee.changed);
  memcpy(keep,L.ee.data,2048); printf("  first bytes %02x %02x %02x %02x\n",keep[0],keep[1],keep[2],keep[3]); lynx_exit(); } return 0; }
