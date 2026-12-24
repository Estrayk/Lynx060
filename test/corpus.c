/* corpus.c - replays sprite lists captured from Gearlynx and compares the RAM */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "../src/lynx.h"
static u8 mem[65536+1024] __attribute__((aligned(256))), post[65536], pre[80], reg2[80];
int main(int c,char**v){ int i,k,bad=0,tot=0,badc=0; double e=0,er=0; 
 for(i=1;i<c;i++){ FILE*f=fopen(v[i],"rb"); int n=0; if(!f)continue;
  while(fread(mem,1,65536,f)==65536){ int d=0,first=-1; u32 t,ref; if(fread(pre,1,80,f)!=80)break; if(fread(post,1,65536,f)!=65536)break; if(fread(reg2,1,80,f)!=80)break;
   L.ram=mem; for(k=0;k<24;k++)L.sw[k]=pre[k*2]|(pre[k*2+1]<<8); L.sprsys=pre[48]; L.sprgo=pre[49]; memcpy(L.pens,pre+50,16);
   { static u8 sv[65536]; memcpy(sv,mem,65536);
   t=suzy_paint(); ref=(reg2[72]<<24)|(reg2[73]<<16)|(reg2[74]<<8)|reg2[75];
   for(k=0;k<65536;k++)if(mem[k]!=post[k]){ if(!d++)first=k; }
   tot++; n++; if(d){bad++; if(getenv("V"))printf("%s #%d: %d bytes, first %04x is %02x want %02x was %02x vid %04x coll %04x\n",v[i],n,d,first,mem[first],post[first],sv[first],L.sw[4],L.sw[5]);} }
   er=(double)t/ref; e+=er; if(getenv("C"))printf("%u %u %.2f\n",t,ref,er);
  } fclose(f); }
 printf("%d lists, %d differ; mean cost ratio %.3f\n",tot,bad,e/tot); return bad!=0; }
