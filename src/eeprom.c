/* eeprom.c - the 93Cxx EEPROM that some cartridges have to keep scores
 *
 * CS is A7 and CLK A1 of the address counter of the cartridge; DI and DO share
 * the AUDIN pin, bit 4 of IODAT. A command is a start bit, two bits of opcode
 * and the address, the highest bit first; DO follows the rising clock. */
#include <string.h>
#include "lynx.h"

enum { WAIT_START, COMMAND, READING, WRITING, WRITING_ALL, DONE };

void eeprom_init(int type)
{
	int t = type & 7;
	memset(&L.ee, 0, sizeof L.ee);
	if (t < 1 || t > 5) return;
	L.ee.type = type & 0x87; L.ee.size = 64 << t;
	memset(L.ee.data, 0xff, sizeof L.ee.data);
	eeprom_reset();
}

void eeprom_reset(void) { L.ee.state = WAIT_START; L.ee.in = L.ee.bits = 0; L.ee.wen = 0; L.ee.out = 16; }

static void store(u32 a, u32 v)
{
	struct eeprom *e = &L.ee;
	if (e->type & 0x80) e->data[a & (e->size - 1)] = v;
	else { a = a * 2 & (e->size - 1); e->data[a] = v; e->data[a + 1] = v >> 8; }
	e->changed = 1;
}

static u32 fetch(u32 a)
{
	struct eeprom *e = &L.ee;
	if (e->type & 0x80) return e->data[a & (e->size - 1)];
	a = a * 2 & (e->size - 1);
	return e->data[a] | e->data[a + 1] << 8;
}

/* the clock rises with the chip selected */
static void clock(int di)
{
	struct eeprom *e = &L.ee;
	int width = e->type & 0x80 ? 8 : 16, t = e->type & 7;
	int abits = (t == 1 ? 6 : t < 4 ? 8 : 10) + (width == 8);
	switch (e->state) {
	case WAIT_START:
		if (di) { e->state = COMMAND; e->in = 0; e->bits = 2 + abits; }
		break;
	case COMMAND:
		e->in = e->in << 1 | di;
		if (--e->bits) break;
		e->addr = e->in & ((1u << abits) - 1);
		e->state = DONE;
		switch (e->in >> abits) {
		case 2: e->state = READING; e->in = fetch(e->addr); e->bits = width; e->out = 0; break;
		case 1: e->state = WRITING; e->in = 0; e->bits = width; break;
		case 3: if (e->wen) store(e->addr, 0xffff); break;
		default:
			switch (e->addr >> (abits - 2)) {
			case 0: e->wen = 0; break;
			case 1: e->state = WRITING_ALL; e->in = 0; e->bits = width; break;
			case 2: if (e->wen) { memset(e->data, 0xff, e->size); e->changed = 1; } break;
			case 3: e->wen = 1; break;
			}
		}
		break;
	case READING:           /* goes on with the next address for as long as it is clocked */
		if (!e->bits) { e->in = fetch(++e->addr); e->bits = width; }
		e->out = e->in >> --e->bits & 1 ? 16 : 0;
		break;
	case WRITING: case WRITING_ALL:
		e->in = e->in << 1 | di;
		if (--e->bits) break;
		if (e->wen) {
			if (e->state == WRITING) store(e->addr, e->in);
			else for (e->addr = 0; e->addr < e->size / (width / 8); e->addr++) store(e->addr, e->in);
		}
		e->state = DONE;        /* written at once: DO says ready from now on */
		break;
	}
}

void eeprom_counter(int old, int now)
{
	if (!(now & 0x80)) {
		if (old & 0x80) { L.ee.state = WAIT_START; L.ee.out = 16; }
	} else if ((now & ~old) & 2) clock(L.iodir & L.iodat & 16 ? 1 : 0);
}
