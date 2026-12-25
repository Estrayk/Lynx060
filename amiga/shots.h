/* shots.h - pictures of the chosen game in the window */
#ifndef SHOTS_H
#define SHOTS_H
#include <exec/types.h>
struct Window;
/* The place for them, inside w. Returns 0 if there is no room
 * or there are no pictures. */
int   shots_open(struct Window *w, int x, int y, int width, int height);
void  shots_close(void);
void  shots_game(const char *name);     /* another game was chosen, 0 for none */
ULONG shots_signals(void);              /* to wait for */
void  shots_tick(void);                 /* after one of them, or at any time */
#endif
