/* games.h - the games in a drawer and the drawers inside it */
#ifndef GAMES_H
#define GAMES_H
#include <exec/lists.h>
struct game { struct Node node; char *path; };  /* ln_Name: what the list shows */
extern struct List games; extern int ngames;
void games_scan(const char *drawer);            /* sorted by name */
void games_free(void);
int  games_find(const char *path);              /* -1: not there */
struct game *games_at(int n);
#endif
