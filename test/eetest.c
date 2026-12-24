/* eetest.c - a cartridge that tries its EEPROM with the routines of cc65:
 *	cl65 -t lynx -O -DK=46 -o t46.lnx eetest.c	(or 66, 86)
 *	ee lynxboot.img t46.lnx 1			(or 3, 5) */
#include <lynx.h>
#define R ((unsigned char *)0xE800)
#if K==46
unsigned __fastcall__ lynx_eeread_93c46(unsigned char); void __fastcall__ lynx_eewrite_93c46(unsigned, unsigned);
#define RD lynx_eeread_93c46
#define WR lynx_eewrite_93c46
#define N 64
#elif K==66
unsigned __fastcall__ lynx_eeread_93c66(unsigned char); void __fastcall__ lynx_eewrite_93c66(unsigned, unsigned);
#define RD lynx_eeread_93c66
#define WR lynx_eewrite_93c66
#define N 256
#else
unsigned __fastcall__ lynx_eeread_93c86(unsigned int); void __fastcall__ lynx_eewrite_93c86(unsigned, unsigned);
#define RD lynx_eeread_93c86
#define WR lynx_eewrite_93c86
#define N 1024
#endif
unsigned i, bad, first, val;
void main(void) {
  R[0]=1; first=0; bad=0;
  for(i=0;i<N;++i){ val=i*0x1357+0x2468; if(RD(i)==val)++first; }      /* what was there from the last time */
  R[2]=first; R[3]=first>>8;
  for(i=0;i<N;++i) WR(i,i*0x1357+0x2468);
  for(i=0;i<N;++i) if(RD(i)!=(unsigned)(i*0x1357+0x2468)) ++bad;
#if K==46
  if((unsigned char)lynx_eeprom_read(5)!=(unsigned char)(5*0x57+0x68)) bad+=0x1000;
  /* it loses the high byte: ldy for ldx in eeprom.s */
  lynx_eeprom_erase(7); if(RD(7)!=0xffff) bad+=0x2000;
  lynx_eeprom_write(7,7*0x1357+0x2468); if(RD(7)!=(unsigned)(7*0x1357+0x2468)) bad+=0x4000;
#endif
  R[4]=bad; R[5]=bad>>8; R[0]=0xA5; for(;;);
}
