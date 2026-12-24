/* games.c - the games in a drawer and the drawers inside it */
#include <stdlib.h>
#include <string.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include "games.h"

enum { DEPTH = 5, MOST = 4000 };
struct List games; int ngames;
static struct game **all; static char path[512];

static int low(int c) { c &= 255; return (c >= 'A' && c <= 'Z') || (c >= 0xc0 && c <= 0xde && c != 0xd7) ? c + 32 : c; }
static int compare(const char *a, const char *b)
{
	while (*a && low(*a) == low(*b)) a++, b++;
	return low(*a) - low(*b);
}
static int by_name(const void *a, const void *b)
{
	const struct game *x = *(struct game **)a, *y = *(struct game **)b; int c = compare(x->node.ln_Name, y->node.ln_Name);
	return c ? c : compare(x->path, y->path);
}

static void add(const char *name)
{
	int n = strlen(name) - 4, p = strlen(path); struct game *g;
	if (n < 1 || ngames >= MOST || (compare(name + n, ".lnx") && compare(name + n, ".lyx"))) return;
	if (!(g = AllocVec(sizeof *g + p + 1 + n + 1, MEMF_CLEAR))) return;
	g->path = (char *)(g + 1); memcpy(g->path, path, p + 1);
	g->node.ln_Name = g->path + p + 1; memcpy(g->node.ln_Name, name, n);
	all[ngames++] = g;
}

static void scan(int depth)
{
	struct FileInfoBlock *f = AllocDosObject(DOS_FIB, NULL); BPTR l = Lock((STRPTR)path, ACCESS_READ); int n = strlen(path);
	if (f && l && Examine(l, f) && f->fib_DirEntryType > 0) while (ExNext(l, f)) {
		if (!AddPart((STRPTR)path, f->fib_FileName, sizeof path)) continue;
		if (f->fib_DirEntryType < 0) add((char *)f->fib_FileName);
		else if (depth < DEPTH && f->fib_DirEntryType == ST_USERDIR) scan(depth + 1);   /* links could go round */
		path[n] = 0;
	}
	if (l) UnLock(l);
	if (f) FreeDosObject(DOS_FIB, f);
}

void games_scan(const char *drawer)
{
	struct Process *me = (struct Process *)FindTask(NULL); APTR w = me->pr_WindowPtr; int i;
	games_free();
	if (!drawer[0] || !(all = AllocVec(MOST * sizeof *all, MEMF_ANY))) return;
	strncpy(path, drawer, sizeof path - 1);
	me->pr_WindowPtr = (APTR)-1;            /* no "insert volume" requesters */
	scan(0);
	me->pr_WindowPtr = w;
	qsort(all, ngames, sizeof *all, by_name);
	for (i = 0; i < ngames; i++) AddTail(&games, &all[i]->node);
}

void games_free(void)
{
	int i;
	for (i = 0; i < ngames; i++) FreeVec(all[i]);
	if (all) { FreeVec(all); all = 0; }
	ngames = 0;
	games.lh_Head = (struct Node *)&games.lh_Tail; games.lh_Tail = 0; games.lh_TailPred = (struct Node *)&games.lh_Head;
}

int games_find(const char *p)
{
	int i;
	for (i = 0; i < ngames; i++) if (!compare(all[i]->path, p)) return i;
	return -1;
}

struct game *games_at(int n) { return n >= 0 && n < ngames ? all[n] : 0; }
