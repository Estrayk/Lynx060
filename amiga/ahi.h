/* ahi.h - 16 bit stereo sound through AHI */
#ifndef LYNX_AHI_H
#define LYNX_AHI_H
#include <exec/types.h>
#define AHIRATE 22050
#define AHIBLOCK 368            /* a 60th of a second */
int   ahi_open(void);
void  ahi_close(void);
LONG *ahi_block(void);          /* waits for a free block; left << 16 | right */
void  ahi_send(void);           /* queues that block */
int   ahi_waiting(void);        /* blocks that play or wait */
extern volatile ULONG ahi_silent;       /* times that there was nothing to play */
#endif
