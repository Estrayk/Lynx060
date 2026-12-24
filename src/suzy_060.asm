;----------------------------------------------------------------------------
; suzy_060.asm - inner loops of the sprite engine, written for the 68060
;
; Step 1, lnXXXX: decodes one source line (literal or packed, 1-4 bits per
; pixel), scales it and writes one byte per screen pixel, rightwards or
; leftwards. It may write up to 24 bytes past the end; the caller clears what
; matters.
; Step 2, suzy_put and others: eight of those bytes at a time to the 4 bit
; screen. Long accesses only, no bit field or multiply-heavy code; pairs are
; laid out so that both pipes work.
;----------------------------------------------------------------------------

	xdef	_suzy_put
	xdef	_suzy_xor
	xdef	_suzy_coll
	xdef	_suzy_mark
	xdef	_suzy_solid
	xdef	_suzy_line_c
	xdef	_suzy_run
	xdef	_suzy_key
	xref	_suzy_far

; struct sline, only for the tests and for far_line() in C
S_SRC	equ	0
S_END	equ	4
S_DST	equ	8
S_ROOM	equ	12
S_HSIZ	equ	16
S_ACC	equ	20
S_PEN	equ	24		; 16 longs, the pen in all four bytes
S_STOP	equ	28

; sprite state, a6
	rsreset
ST_SL	rs.b	32		; a struct sline
ST_RAM	rs.l	1
ST_SW	rs.l	1		; Suzy registers, 24 words
ST_FLAGS rs.l	1		; SPRSYS, SPRGO in bits 8-15
ST_COST	rs.l	1
ST_COUNT rs.l	1
ST_Y	rs.l	1
ST_DY	rs.l	1
ST_X	rs.l	1		; start of the line, with the quadrant's shift
ST_LEFT	rs.l	1
ST_DLINE rs.l	1
ST_VACC	rs.l	1
ST_VSIZ	rs.l	1
ST_HSIZ	rs.l	1
ST_ACC0	rs.l	1
ST_H	rs.l	1
ST_SHIFT rs.l	1		; what the quadrant added to ST_X
ST_HH	rs.l	1		; height of the source line
ST_SRC	rs.l	1
ST_BITS	rs.l	1		; 0 = the line is already decoded
ST_XA	rs.l	1
ST_XB	rs.l	1
ST_FN	rs.l	1
ST_DRAW	rs.l	1
ST_COLL	rs.l	1		; 0 no, 1 same pens, 2 other pens
ST_ID	rs.l	1
ST_FRED	rs.l	1
ST_EVER	rs.l	1
ST_STR	rs.l	1		; stretch or tilt not zero
ST_STRETCH rs.l	1
ST_TILT	rs.l	1
ST_TACC	rs.l	1
ST_BY	rs.l	1
ST_SEQ	rs.l	1		; quadrant order
ST_FLIP	rs.l	1
ST_SQ0	rs.l	1		; first quadrant
ST_SCB	rs.l	1
ST_K0	rs.l	1		; the 16 pens as in the SCB
ST_K1	rs.l	1
ST_KCLS	rs.l	1		; 1 if pen 15 does not show
ST_MINE	rs.l	1		; first index with pen 14, 15
ST_MINF	rs.l	1
ST_PV	rs.l	16		; pens to draw
ST_PC	rs.l	16		; pens that collide
ST_SIZE	rs.b	0

GUARD	equ	1024

	section	suzy,code
	mc68060

;----------------------------------------------------------------------------
; 8 bytes at a0 -> d1 = 8 nibbles. Uses d2-d4, d6 = $00ff00ff. a0 advances.
NIBS8	macro				; label for an all zero group, or nothing
	move.l	(a0)+,d1
	move.l	(a0)+,d2
	ifnb	\1
	move.l	d1,d3
	or.l	d2,d3
	beq.b	\1
	endif
	move.l	d1,d3
	move.l	d2,d4
	lsr.l	#4,d3
	lsr.l	#4,d4
	or.l	d3,d1
	or.l	d4,d2
	and.l	d6,d1
	and.l	d6,d2
	move.l	d1,d3
	move.l	d2,d4
	lsr.l	#8,d3
	lsr.l	#8,d4
	or.l	d3,d1
	or.l	d4,d2
	swap	d1
	move.w	d2,d1
	endm

; d1 = nibbles -> d3 = $f where not zero. Uses d4, d7 = $11111111
MASK	macro
	move.l	d1,d3
	lsr.l	#1,d3
	or.l	d1,d3
	move.l	d3,d4
	lsr.l	#2,d4
	or.l	d4,d3
	and.l	d7,d3
	move.l	d3,d4
	lsl.l	#4,d3
	sub.l	d4,d3
	endm

; void suzy_put(const u8 *s, u8 *d, int n): nibble 0 is transparent
	cnop	0,16
_suzy_put:
	movem.l	4(sp),a0/a1
	move.l	12(sp),d0
	movem.l	d2-d4/d6/d7,-(sp)
	move.l	#$00ff00ff,d6
	move.l	#$11111111,d7
	subq.l	#1,d0
	bmi.b	pu9
	cnop	0,16
pu1:	NIBS8	pu2
	MASK
	not.l	d3
	and.l	(a1),d3
	or.l	d1,d3
	move.l	d3,(a1)+
	subq.l	#1,d0
	bpl.b	pu1
pu9:	movem.l	(sp)+,d2-d4/d6/d7
	rts
pu2:	addq.l	#4,a1
	subq.l	#1,d0
	bpl.b	pu1
	bra.b	pu9

	cnop	0,16
_suzy_xor:
	movem.l	4(sp),a0/a1
	move.l	12(sp),d0
	movem.l	d2-d4/d6,-(sp)
	move.l	#$00ff00ff,d6
	subq.l	#1,d0
	bmi.b	xo9
xo1:	NIBS8
	eor.l	d1,(a1)+
	subq.l	#1,d0
	bpl.b	xo1
xo9:	movem.l	(sp)+,d2-d4/d6
	rts

; int suzy_coll(s, d, n, id, best): writes id where the pen is not 0 and
; returns the highest number that was there
	cnop	0,16
_suzy_coll:
	movem.l	4(sp),a0/a1
	move.l	12(sp),d0
	movem.l	d2-d7/a2/a3,-(sp)
	move.l	16+32(sp),a2		; id
	move.l	20+32(sp),d5		; best
	move.l	#$00ff00ff,d6
	move.l	#$11111111,d7
	subq.l	#1,d0
	bmi.b	co9
	cnop	0,16
co1:	NIBS8	co2
	MASK
	move.l	(a1),d2
	move.l	a2,d1
	and.l	d3,d1			; id under the mask
	and.l	d2,d3			; what was there
	eor.l	d3,d2
	or.l	d1,d2
	move.l	d2,(a1)+
	tst.l	d3
	bne.b	co3
co4:	subq.l	#1,d0
	bpl.b	co1
co9:	move.l	d5,d0
	movem.l	(sp)+,d2-d7/a2/a3
	rts
co2:	addq.l	#4,a1
	subq.l	#1,d0
	bpl.b	co1
	bra.b	co9
co3:	cmp.l	a3,d3			; the same as before?
	beq.b	co4
	move.l	d3,a3
	moveq	#15,d2
co5:	move.l	d3,d1
	and.l	d2,d1
	cmp.l	d5,d1
	ble.b	co6
	move.l	d1,d5
co6:	lsr.l	#4,d3
	bne.b	co5
	bra.b	co4

	cnop	0,16
_suzy_mark:
	movem.l	4(sp),a0/a1
	move.l	12(sp),d0
	movem.l	d2-d7,-(sp)
	move.l	16+24(sp),d5		; id
	move.l	#$00ff00ff,d6
	move.l	#$11111111,d7
	subq.l	#1,d0
	bmi.b	ma9
ma1:	NIBS8
	MASK
	move.l	(a1),d2
	eor.l	d5,d2
	and.l	d3,d2
	eor.l	d2,(a1)+
	subq.l	#1,d0
	bpl.b	ma1
ma9:	movem.l	(sp)+,d2-d7
	rts

; void suzy_solid(const u8 *line, u8 *d, int a, int b): pixels a to b-1 of the
; line hide what is below. a < b.
	cnop	0,16
_suzy_solid:
	movem.l	4(sp),a0/a1
	movem.l	12(sp),d0/d1
	movem.l	d2-d7,-(sp)
	moveq	#7,d2
	moveq	#7,d3
	and.l	d0,d2			; a & 7
	move.l	#$00ff00ff,d6
	and.l	d1,d3			; b & 7
	moveq	#-1,d5
	lsl.l	#2,d2
	moveq	#-1,d7
	lsl.l	#2,d3
	lsr.l	d2,d5			; pixels of the first group
	addq.l	#7,d1
	lsr.l	#3,d0
	lsr.l	#3,d1
	tst.l	d3
	beq.b	so1
	lsr.l	d3,d7
	not.l	d7			; pixels of the last one
so1:	lea	(a0,d0.l*8),a0
	lea	(a1,d0.l*4),a1
	sub.l	d0,d1			; groups
	move.l	d1,d0
	subq.l	#1,d0
	beq.b	so8
	NIBS8
	and.l	d5,d1
	not.l	d5
	and.l	(a1),d5
	or.l	d1,d5
	move.l	d5,(a1)+
	moveq	#-1,d5
	subq.l	#1,d0
	beq.b	so8
	cnop	0,16
so2:	NIBS8
	move.l	d1,(a1)+
	subq.l	#1,d0
	bne.b	so2
so8:	and.l	d7,d5
	NIBS8
	and.l	d5,d1
	not.l	d5
	and.l	(a1),d5
	or.l	d1,d5
	move.l	d5,(a1)
	movem.l	(sp)+,d2-d7
	rts


;----------------------------------------------------------------------------
; Step 1.
; In:	a1 output (one past it going left), a4 screen edge, a2 source,
;	a3 pens, d6 bits of source; scaling: d4 = size 8.8, a5 = accumulator
; Out:	a1 past the last pixel. Everything but sp is lost.
;----------------------------------------------------------------------------
ATEND	macro				; left,label
	cmp.l	a4,a1
	ifeq	\1
	bcc.\0	\2
	else
	bls.\0	\2
	endif
	endm

; eight pixels of source at the top of d0
FETCH8	macro				; bpp
	ifeq	\1-4
	move.l	(a2)+,d0
	endif
	ifeq	\1-3
	move.l	(a2),d0
	addq.l	#3,a2
	endif
	ifeq	\1-2
	move.w	(a2)+,d0
	swap	d0
	endif
	ifeq	\1-1
	move.b	(a2)+,d0
	ror.l	#8,d0
	endif
	endm

; Two streams, d0 and d2, so that neither waits for the other
TWOPIX	macro				; bpp,left
	move.l	d0,d1
	move.l	d2,d3
	and.l	d7,d1
	and.l	d7,d3
	ifeq	\2
	move.b	(a3,d1.l*4),(a1)+
	rol.l	#2*\1,d0
	move.b	(a3,d3.l*4),(a1)+
	rol.l	#2*\1,d2
	else
	move.b	(a3,d1.l*4),-(a1)
	rol.l	#2*\1,d0
	move.b	(a3,d3.l*4),-(a1)
	rol.l	#2*\1,d2
	endif
	endm

; d0 = source at the top; \3 pairs of pixels
PIXELS	macro				; bpp,left,pairs
	rol.l	#\1,d0
	move.l	d0,d2
	rol.l	#\1,d2
	rept	\3
	TWOPIX	\1,\2
	endr
	endm

;--- literal, no scaling ---------------------------------------------------
LIT1	macro				; bpp,left
	cnop	0,16
	moveq	#(1<<\1)-1,d7
	move.l	a4,d5
	subq.l	#1,d6			; the last bit never counts
	ifeq	\2
	sub.l	a1,d5			; room
	else
	sub.l	a1,d5
	neg.l	d5
	endif
	ifeq	\1-4
	lsr.l	#2,d6
	endif
	ifeq	\1-3
	divu.w	#3,d6
	ext.l	d6
	endif
	ifeq	\1-2
	lsr.l	#1,d6
	endif
	cmp.l	d5,d6
	ble.b	l1\@
	move.l	d5,d6
l1\@:	move.l	a1,a0
	ifeq	\2
	add.l	d6,a0			; exact end
	else
	sub.l	d6,a0
	endif
	subq.l	#1,d6
	bmi.b	l9\@
l2\@:	FETCH8	\1
	PIXELS	\1,\2,4
	subq.l	#8,d6
	bpl.b	l2\@
l9\@:	move.l	a0,a1
	rts
	endm

;--- packed, no scaling -----------------------------------------------------
; d5 = bit position, d6 = bits in the line - 5
; WINDOW: at least 25 bits from the position on, at the top of d0
WINDOW	macro
	move.l	d5,d1
	moveq	#7,d2
	lsr.l	#3,d1
	and.l	d5,d2
	move.l	(a2,d1.l),d0
	lsl.l	d2,d0
	endm

PAK1	macro				; bpp,left,pairs per window
	cnop	0,16
	moveq	#(1<<\1)-1,d7
	moveq	#0,d5
	subq.l	#5,d6
	ble.w	k9\@
k1\@:	WINDOW
	rol.l	#5,d0
	moveq	#31,d4
	and.l	d0,d4
	addq.l	#5,d5
	sub.l	#16,d4
	bcc.b	k5\@
	; a run
	rol.l	#\1,d0
	add.l	#17,d4
	addq.l	#\1,d5
	and.l	d7,d0
	cmp.l	#1,d4
	beq.w	k9\@			; 00000: end of line
	move.l	d6,d3
	addq.l	#5,d3
	cmp.l	d5,d3
	ble.w	k9\@			; not even one bit left
	move.l	(a3,d0.l*4),d1
	move.l	a1,a0
	ifeq	\2
	add.l	d4,a1
	move.l	d1,(a0)+
	move.l	d1,(a0)+
	subq.l	#8,d4
	bls.b	k3\@
	move.l	d1,(a0)+
	move.l	d1,(a0)+
	else
	sub.l	d4,a1
	move.l	d1,-(a0)
	move.l	d1,-(a0)
	subq.l	#8,d4
	bls.b	k3\@
	move.l	d1,-(a0)
	move.l	d1,-(a0)
	endif
k3\@:	ATEND.b	\2,k8\@
	cmp.l	d6,d5
	blt.b	k1\@
	rts
k8\@:	move.l	a4,a1
k9\@:	rts
	; literal pixels: d4 + 1 of them, but not the last bit
k5\@:	move.l	d6,d3
	addq.l	#1,d4
	addq.l	#4,d3
	move.l	d4,d1
	sub.l	d5,d3			; bits left - 1
	ifeq	\1-4
	lsl.l	#2,d1
	endif
	ifeq	\1-3
	add.l	d1,d1
	add.l	d4,d1
	endif
	ifeq	\1-2
	add.l	d1,d1
	endif
	cmp.l	d1,d3
	blt.w	k7\@			; the data ends first
k6\@:	add.l	d5,d1
	move.l	a1,a0
	move.l	d1,a5			; position after them
	ifeq	\2
	add.l	d4,a0
	else
	sub.l	d4,a0
	endif
k65\@:	WINDOW
	PIXELS	\1,\2,\3
	add.l	#2*\3*\1,d5
	subq.l	#2*\3,d4
	bgt.b	k65\@
	move.l	a0,a1
	move.l	a5,d5
	ATEND.w	\2,k8\@
	cmp.l	d6,d5
	blt.w	k1\@
	rts
k7\@:	tst.l	d3			; how many fit
	bmi.w	k9\@
	divu.w	#\1,d3
	moveq	#0,d4
	move.w	d3,d4
	beq.w	k9\@
	move.l	d6,d1
	addq.l	#5,d1			; then no more
	sub.l	d5,d1
	bra.w	k6\@
	endm

;--- scaling ------------------------------------------------------------------
; Writes d1 pixels of the pen d0 (index). Uses d1-d3.
SPAN	macro				; left
	move.l	(a3,d0.l*4),d2
	ifeq	\1
	move.l	d2,(a1)
	add.l	d1,a1
	subq.l	#4,d1
	bls.b	s2\@
	move.l	a1,d3
	sub.l	d1,a1
	else
	move.l	d2,-4(a1)
	sub.l	d1,a1
	subq.l	#4,d1
	bls.b	s2\@
	move.l	a1,d3
	add.l	d1,a1
	endif
s3\@:
	ifeq	\1
	move.l	d2,(a1)+
	else
	move.l	d2,-(a1)
	endif
	subq.l	#4,d1
	bhi.b	s3\@
	move.l	d3,a1
s2\@:
	endm

; pixel d0 (index) scaled once: accumulator a5 24.8, scale d4
GROW	macro				; left
	add.l	d4,a5
	moveq	#0,d3
	move.l	a5,d1
	move.b	d1,d3
	lsr.l	#8,d1
	move.l	d3,a5
	SPAN	\1
	endm

LITS	macro				; bpp,left
	cnop	0,16
	moveq	#(1<<\1)-1,d7
	subq.l	#1,d6
	divu.w	#\1,d6
	ext.l	d6
	beq.b	g9\@
	cmp.l	#$100,d4
	bcs.b	h0\@
g1\@:	FETCH8	\1
	move.l	d0,d5
	move.w	#8,a0
g2\@:	rol.l	#\1,d5
	move.l	d5,d0
	and.l	d7,d0
	GROW	\2
	ATEND.b	\2,g7\@
	subq.l	#1,d6
	beq.b	g9\@
	subq.l	#1,a0
	tst.l	a0
	bne.b	g2\@
	bra.b	g1\@
g7\@:	move.l	a4,a1
g9\@:	rts
	; shrinking: zero or one pixel, by the carry
h0\@:	move.l	a5,d5
	cmp.l	#$100,d5
	bcc.b	g1\@
h1\@:	FETCH8	\1
	moveq	#8,d3
h2\@:	rol.l	#\1,d0
	move.l	d0,d1
	and.l	d7,d1
	add.b	d4,d5
	bcc.b	h3\@
	ifeq	\2
	move.b	(a3,d1.l*4),(a1)+
	else
	move.b	(a3,d1.l*4),-(a1)
	endif
	cmp.l	a4,a1
	beq.b	g9\@
h3\@:	subq.l	#1,d6
	beq.b	g9\@
	subq.l	#1,d3
	bne.b	h2\@
	bra.b	h1\@
	endm

PAKS	macro				; bpp,left
	cnop	0,16
	moveq	#(1<<\1)-1,d7
	moveq	#0,d5
	subq.l	#5,d6
	ble.w	q9\@
q1\@:	WINDOW
	rol.l	#5,d0
	moveq	#31,d3
	and.l	d0,d3
	addq.l	#5,d5
	cmp.l	#16,d3
	bcc.w	q5\@
	tst.l	d3
	beq.w	q9\@
	rol.l	#\1,d0
	addq.l	#1,d3
	move.l	d6,d1
	addq.l	#\1,d5
	addq.l	#5,d1
	and.l	d7,d0
	cmp.l	d5,d1
	ble.w	q9\@
	mulu.l	d4,d3
	add.l	a5,d3
	moveq	#0,d2
	move.l	d3,d1
	move.b	d3,d2
	lsr.l	#8,d1
	move.l	d2,a5
	move.l	a4,d3			; no more than fits
	sub.l	a1,d3
	ifne	\2
	neg.l	d3
	endif
	cmp.l	d3,d1
	bls.b	q2\@
	move.l	d3,d1
q2\@:	SPAN	\2
	ATEND.w	\2,q8\@
	cmp.l	d6,d5
	blt.w	q1\@
	rts
q5\@:	sub.l	#15,d3
	move.l	d3,a0
q6\@:	move.l	d6,d1
	addq.l	#5,d1
	sub.l	d5,d1
	cmp.l	#\1,d1
	ble.b	q9\@
	WINDOW
	addq.l	#\1,d5
	rol.l	#\1,d0
	and.l	d7,d0
	GROW	\2
	ATEND.b	\2,q8\@
	subq.l	#1,a0
	tst.l	a0
	bne.b	q6\@
	cmp.l	d6,d5
	blt.w	q1\@
	rts
q8\@:	move.l	a4,a1
q9\@:	rts
	endm

ln0000:	LIT1	1,0
ln1000:	LIT1	2,0
ln2000:	LIT1	3,0
ln3000:	LIT1	4,0
ln0100:	PAK1	1,0,4
ln1100:	PAK1	2,0,4
ln2100:	PAK1	3,0,4
ln3100:	PAK1	4,0,3
ln0010:	LIT1	1,1
ln1010:	LIT1	2,1
ln2010:	LIT1	3,1
ln3010:	LIT1	4,1
ln0110:	PAK1	1,1,4
ln1110:	PAK1	2,1,4
ln2110:	PAK1	3,1,4
ln3110:	PAK1	4,1,3
ln0001:	LITS	1,0
ln1001:	LITS	2,0
ln2001:	LITS	3,0
ln3001:	LITS	4,0
ln0101:	PAKS	1,0
ln1101:	PAKS	2,0
ln2101:	PAKS	3,0
ln3101:	PAKS	4,0
ln0011:	LITS	1,1
ln1011:	LITS	2,1
ln2011:	LITS	3,1
ln3011:	LITS	4,1
ln0111:	PAKS	1,1
ln1111:	PAKS	2,1
ln2111:	PAKS	3,1
ln3111:	PAKS	4,1

	cnop	0,4
LINES:
	dc.l	ln0000,ln1000,ln2000,ln3000,ln0100,ln1100,ln2100,ln3100
	dc.l	ln0010,ln1010,ln2010,ln3010,ln0110,ln1110,ln2110,ln3110
	dc.l	ln0001,ln1001,ln2001,ln3001,ln0101,ln1101,ln2101,ln3101
	dc.l	ln0011,ln1011,ln2011,ln3011,ln0111,ln1111,ln2111,ln3111

; void suzy_line_c(struct sline *, int index): for the tests
_suzy_line_c:
	movem.l	d2-d7/a2-a6,-(sp)
	move.l	44+4(sp),a0
	move.l	44+8(sp),d0
	move.l	S_SRC(a0),a2
	move.l	S_END(a0),d6
	sub.l	a2,d6
	lsl.l	#3,d6
	move.l	S_DST(a0),a1
	move.l	a1,a4
	btst	#3,d0
	bne.b	lc1
	add.l	S_ROOM(a0),a4
	bra.b	lc2
lc1:	sub.l	S_ROOM(a0),a4
lc2:	move.l	S_PEN(a0),a3
	move.l	S_HSIZ(a0),d4
	move.l	S_ACC(a0),a5
	lea	LINES(pc),a0
	move.l	(a0,d0.l*4),a0
	jsr	(a0)
	move.l	44+4(sp),a0
	move.l	a1,S_STOP(a0)
	movem.l	(sp)+,d2-d7/a2-a6
	rts

;----------------------------------------------------------------------------
; The sprite list
; int suzy_run(u8 *ram, u16 *regs, int flags, int limit) -> ticks
;----------------------------------------------------------------------------
RDW	macro				; little endian word at (a2)+
	move.w	(a2)+,\1
	ror.w	#8,\1
	endm

	cnop	0,16
_suzy_run:
	movem.l	d2-d7/a2-a6,-(sp)
	lea	STATE,a6
	movem.l	44+4(sp),d0-d2
	movem.l	d0-d2,ST_RAM(a6)
	clr.l	ST_COST(a6)
	clr.l	ST_COUNT(a6)
	bra.b	NEXTSPR

skipspr:
	addq.l	#1,ST_COUNT(a6)
	cmp.l	#4096,ST_COUNT(a6)
	bcc.w	ENDLIST
NEXTSPR:
	move.l	ST_SW(a6),a3
	moveq	#0,d0
	move.l	ST_RAM(a6),a5
	move.w	$10(a3),d0
	move.w	d0,d1
	lea	(a5,d0.l),a2
	and.w	#$ff00,d1
	beq.w	ENDLIST
	move.w	d0,$2c(a3)
	move.l	d0,ST_SCB(a6)
	moveq	#0,d7
	moveq	#0,d6
	move.b	(a2)+,d7		; SPRCTL0
	moveq	#0,d5
	move.b	(a2)+,d6		; SPRCTL1
	move.b	(a2)+,d5		; SPRCOLL
	RDW	d1
	moveq	#45,d4			; ticks
	move.w	d1,$10(a3)
	btst	#2,d6
	beq.b	sp1
	add.l	d4,ST_COST(a6)
	bra.w	skipspr
ENDLIST:
	move.l	ST_COST(a6),d0
	movem.l	(sp)+,d2-d7/a2-a6
	rts

sp1:	moveq	#0,d1
	RDW	d1
	move.l	d1,ST_DLINE(a6)
	RDW	d2
	move.w	d2,$14(a3)
	RDW	d3
	move.w	d3,$16(a3)
	move.w	4(a3),d0
	ext.l	d2
	ext.l	d0
	ext.l	d3
	sub.l	d0,d2
	move.w	6(a3),d0
	move.l	d2,ST_X(a6)
	ext.l	d0
	sub.l	d0,d3
	move.l	d3,ST_BY(a6)
	moveq	#0,d2			; stretch
	moveq	#0,d3			; tilt
	moveq	#$30,d0
	and.l	d6,d0
	beq.b	sp3
	addq.l	#8,d4
	RDW	d1
	move.w	d1,$18(a3)
	RDW	d1
	move.w	d1,$1a(a3)
	sub.l	#$20,d0
	bcs.b	sp3
	RDW	d2
	tst.l	d0
	beq.b	sp3
	RDW	d3
sp3:	move.w	d2,$1c(a3)
	move.w	d3,$1e(a3)
	move.l	d2,ST_STRETCH(a6)
	moveq	#0,d1
	move.w	$18(a3),d1
	ext.l	d3
	move.l	d1,ST_HSIZ(a6)
	move.w	$1a(a3),d1
	move.l	d3,ST_TILT(a6)
	or.l	d2,d3
	move.l	d1,ST_VSIZ(a6)
	move.l	d3,ST_STR(a6)
	; pens
	btst	#3,d6
	bne.b	sp5
	add.l	#16,d4
	move.l	(a2)+,d0
	move.l	(a2),d1
	move.l	a2,d2
	cmp.b	#$fe,d2			; at xxFA only six bytes are read
	bne.b	sp4
	move.w	ST_K1+2(a6),d1
sp4:	cmp.l	ST_K0(a6),d0
	bne.b	sp6
	cmp.l	ST_K1(a6),d1
	bne.b	sp6
sp5:	moveq	#7,d3			; type 2 or 3: pen 15 does not show
	and.l	d7,d3
	lsr.l	#1,d3
	subq.l	#1,d3
	seq	d3
	extb.l	d3
	cmp.l	ST_KCLS(a6),d3
	beq.b	sp7
	movem.l	ST_K0(a6),d0/d1
sp6:	bsr.w	PENS
sp7:	add.l	d4,ST_COST(a6)
	; collisions
	moveq	#7,d3
	moveq	#0,d2			; none
	and.l	d7,d3			; type
	move.l	d7,d1
	lsr.l	#6,d1			; bits per pixel - 1
	btst	#5,d5
	bne.b	sp9
	btst	#5,ST_FLAGS+3(a6)
	bne.b	sp9
	lea	CMODE(pc),a0
	move.b	(a0,d3.l),d0
	bmi.b	sp9
	moveq	#15,d2
	and.l	d5,d2
	mulu.l	#$11111111,d2
	move.l	d2,ST_ID(a6)
	moveq	#1,d2
	tst.b	d0
	beq.b	sp9
	moveq	#2,d5
	lsl.l	d1,d5			; number of pens
	btst	#0,d0
	beq.b	sp8
	cmp.l	ST_MINE(a6),d5
	bhi.b	sp88
sp8:	btst	#1,d0
	beq.b	sp9
	cmp.l	ST_MINF(a6),d5
	bls.b	sp9
sp88:	bsr.w	PENSC
	moveq	#2,d2
sp9:	move.l	d2,ST_COLL(a6)
	lea	drSOLID(pc),a0
	cmp.l	#2,d3
	bcs.b	sp10
	lea	drPUT(pc),a0
	cmp.l	#6,d3
	bne.b	sp10
	lea	drXOR(pc),a0
sp10:	move.l	a0,ST_DRAW(a6)
	tst.b	d6			; literal?
	bmi.b	sp11
	addq.l	#4,d1
sp11:	move.l	d1,ST_FN(a6)
	moveq	#0,d0
	move.l	d0,ST_FRED(a6)
	move.l	d0,ST_EVER(a6)
	move.l	d0,ST_TACC(a6)
	; quadrants: bit 0 left, bit 1 up
	moveq	#3,d0
	lsr.l	#4,d7
	and.l	d6,d0
	and.l	#3,d7			; bit 0 vertical, bit 1 horizontal flip
	lea	QSEQ(pc),a0
	lea	(a0,d0.l*8),a0
	lea	QFLIP(pc),a1
	move.b	(a1,d7.l),d7
	move.l	a0,ST_SEQ(a6)
	move.l	d7,ST_FLIP(a6)
	moveq	#0,d1
	move.b	(a0),d1
	move.l	d1,ST_SQ0(a6)

; next quadrant
QUAD:	move.l	ST_SEQ(a6),a0
	moveq	#0,d1
	move.b	(a0)+,d1		; before flipping
	move.l	a0,d0
	and.l	#7,d0
	bne.b	qu0
	subq.l	#4,a0			; the order repeats
qu0:
	move.l	ST_SW(a6),a3
	move.l	a0,ST_SEQ(a6)
	moveq	#0,d2
	moveq	#0,d3
	btst	#1,d1
	bne.b	qu1
	move.w	$2a(a3),d2
qu1:	btst	#0,d1
	bne.b	qu2
	move.w	$28(a3),d3
qu2:	move.l	ST_SQ0(a6),d0
	move.l	ST_FLIP(a6),d4
	move.l	d2,ST_VACC(a6)
	eor.l	d1,d0			; what differs from the first one
	move.l	d3,ST_ACC0(a6)
	eor.l	d4,d1
	moveq	#1,d3			; direction down
	moveq	#1,d5
	and.l	d1,d5			; left?
	btst	#1,d1
	beq.b	qu3
	moveq	#-1,d3
qu3:	move.l	d5,ST_LEFT(a6)
	move.l	ST_BY(a6),d2
	move.l	d3,ST_DY(a6)
	btst	#1,d0
	beq.b	qu4
	add.l	d3,d2
qu4:	move.l	d2,ST_Y(a6)
	; the start of the lines moves one pixel when the direction changes; ST_X
	; carries that shift, so undo the one of the quadrant before
	moveq	#0,d2
	btst	#0,d0
	beq.b	qu5
	moveq	#1,d2
	tst.l	d5
	beq.b	qu5
	moveq	#-1,d2
qu5:	move.l	ST_X(a6),d4
	sub.l	ST_SHIFT(a6),d4
	move.l	d2,ST_SHIFT(a6)
	add.l	d2,d4
	move.l	d4,ST_X(a6)

; next source line
SRCLINE:
	move.l	ST_RAM(a6),a5
	move.l	ST_DLINE(a6),d0
	moveq	#0,d1
	lea	(a5,d0.l),a2
	move.b	(a2)+,d1
	add.l	d1,d0
	subq.l	#1,d1			; bytes of data
	ble.w	CONTROL
	cmp.l	#$ffff,d0
	bhi.w	WRAP
sl0:	move.l	d0,ST_DLINE(a6)
	move.l	ST_VACC(a6),d2
	lsl.l	#3,d1
	add.l	ST_VSIZ(a6),d2
	moveq	#0,d3
	move.l	d1,ST_BITS(a6)
	move.b	d2,d3
	lsr.l	#8,d2
	move.l	d3,ST_VACC(a6)
	and.l	#$ff,d2
	beq.w	NOHEIGHT
	move.l	d2,ST_H(a6)
	move.l	ST_Y(a6),d4
	move.l	d2,ST_HH(a6)
	move.l	a2,ST_SRC(a6)
	cmp.l	#102,d4
	bcc.w	OFFY

; one screen line. a2, d1, d4 = source, bits, y
ROW:	move.l	ST_X(a6),d5
	tst.l	ST_LEFT(a6)
	bne.b	rwL
	cmp.l	#160,d5
	bge.w	OFFX
	lea	LINEBUF+GUARD,a4
	move.l	d5,d0
	lea	(a4,d5.l),a1
	and.l	#$fffffff8,d0
	lea	160(a4),a4
	cmp.l	#-GUARD,d5
	blt.w	FAR
	clr.l	-160(a4,d0.l)		; pixels of the group before the first
	clr.l	-156(a4,d0.l)
	bsr.w	DECODE
	move.l	a1,d1
	clr.l	(a1)+			; and after the last
	clr.l	(a1)+
	move.l	ST_X(a6),d0
	bpl.b	rw1
	moveq	#0,d0
rw1:	sub.l	#LINEBUF+GUARD,d1
	bra.b	rw3
rwL:	tst.l	d5
	bmi.w	OFFX
	lea	LINEBUF+GUARD,a4
	move.l	d5,d0
	lea	1(a4,d5.l),a1
	and.l	#$fffffff8,d0
	cmp.l	#159+GUARD,d5
	bgt.w	FAR
	clr.l	(a4,d0.l)
	clr.l	4(a4,d0.l)
	bsr.w	DECODE
	move.l	a1,d0
	clr.l	-(a1)
	clr.l	-(a1)
	move.l	ST_X(a6),d1
	sub.l	#LINEBUF+GUARD,d0
	addq.l	#1,d1
	cmp.l	#160,d1
	ble.b	rw3
	move.l	#160,d1
; pixels d0 to d1-1
rw3:	movem.l	d0/d1,ST_XA(a6)
	move.l	ST_RAM(a6),a5

DRAWN:	move.l	d1,d2
	sub.l	d0,d2			; width
	ble.b	dr9
	move.l	ST_BITS(a6),d3
	move.l	d2,d4
	lsr.l	#2,d3
	add.l	d2,d2
	lsr.l	#1,d4
	add.l	d2,d3
	add.l	#72,d4
	add.l	d4,d3
	move.l	ST_SW(a6),a3
	add.l	d3,ST_COST(a6)
	move.l	d2,ST_EVER(a6)
	moveq	#80,d4
	mulu.w	ST_Y+2(a6),d4
	moveq	#0,d3
	move.w	8(a3),d3
	move.l	ST_DRAW(a6),a0
	add.w	d4,d3
	lea	(a5,d3.l),a1
	jmp	(a0)
dr9:	add.l	#46,ST_COST(a6)
DRAWNX:
	tst.l	ST_COLL(a6)
	bne.w	COLLIDE
ROWEND:	move.l	ST_Y(a6),d4
	add.l	ST_DY(a6),d4
	move.l	d4,ST_Y(a6)
	tst.l	ST_STR(a6)
	bne.w	SHEAR
re1:	subq.l	#1,ST_H(a6)
	beq.w	SRCEND
	cmp.l	#102,d4
	bcc.w	ROWEND2
	; the same line again
	cmp.l	#2,ST_COLL(a6)
	beq.b	re2
	movem.l	ST_XA(a6),d0/d1
	tst.l	ST_STR(a6)
	beq.w	DRAWN
re2:	move.l	ST_SRC(a6),a2
	move.l	ST_BITS(a6),d1
	bra.w	ROW

; off the screen at this line: a zoomed line may come back
ROWEND2:
	tst.l	ST_STR(a6)
	bne.b	ROWEND
OFFY:	move.l	ST_RAM(a6),a5
	tst.l	ST_STR(a6)
	bne.b	ROWEND
	; no tilt or stretch: go straight to where it can be seen
	move.l	ST_H(a6),d2
	tst.l	ST_DY(a6)
	bmi.b	oy1
	tst.l	d4
	bpl.b	oy3			; below, going down
	add.l	d2,d4
	bgt.b	oy2
	move.l	d4,ST_Y(a6)
	bra.w	SRCLINE2
oy2:	move.l	d4,ST_H(a6)		; enters at line 0
	moveq	#0,d4
	bra.b	oy5
oy1:	tst.l	d4
	bmi.b	oy3			; above, going up
	sub.l	d2,d4
	cmp.l	#101,d4
	blt.b	oy4
	move.l	d4,ST_Y(a6)
	bra.w	SRCLINE2
oy4:	moveq	#101,d2
	sub.l	d4,d2
	move.l	d2,ST_H(a6)
	moveq	#101,d4
oy5:	move.l	d4,ST_Y(a6)
	move.l	ST_SRC(a6),a2
	move.l	ST_BITS(a6),d1
	bra.w	ROW
oy3:	bra.w	SRCLINE2

SHEAR:	move.l	ST_TACC(a6),d0
	move.l	ST_TILT(a6),d1
	move.l	ST_HSIZ(a6),d2
	add.l	d1,d0
	tst.l	d1
	beq.b	sh1
	add.l	#18,ST_COST(a6)
	ext.l	d0
	moveq	#0,d3
	move.b	d0,d3
	asr.l	#8,d0
	move.l	d3,ST_TACC(a6)
	add.l	d0,ST_X(a6)
sh1:	add.w	ST_STRETCH+2(a6),d2
	move.l	d2,ST_HSIZ(a6)
	bra.w	re1

OFFX:	add.l	#46,ST_COST(a6)
	clr.l	ST_XB(a6)
	clr.l	ST_XA(a6)
	bra.w	ROWEND
NOHEIGHT:
	add.l	#20,ST_COST(a6)
	bra.w	SRCLINE

SRCEND:	btst	#4,ST_FLAGS+3(a6)	; the height stretches too
	beq.w	SRCLINE
	move.l	ST_STRETCH(a6),d0
	beq.w	SRCLINE
	mulu.w	ST_HH+2(a6),d0
	add.l	ST_VSIZ(a6),d0
	and.l	#$ffff,d0
	move.l	d0,ST_VSIZ(a6)
	bra.w	SRCLINE
SRCLINE2:
	bra.w	SRCLINE

WRAP:	; the line goes around the end of the memory
	and.l	#$ffff,d0
	move.w	#63,d2
	lea	$10000(a5),a0
	move.l	a5,a1
wr1:	move.l	(a1)+,(a0)+
	dbf	d2,wr1
	bra.w	sl0

; a line that starts very far away: suzy_far() in C
FAR:	lea	ST_PV(a6),a3
	bsr.b	FARSUB
	movem.l	ST_XA(a6),d0/d1
	move.l	ST_RAM(a6),a5
	bra.w	DRAWN

FARSUB:	move.l	ST_SRC(a6),a2
	move.l	ST_BITS(a6),d1
	lsr.l	#3,d1
	move.l	a2,S_SRC(a6)
	add.l	d1,a2
	move.l	ST_HSIZ(a6),S_HSIZ(a6)
	move.l	a2,S_END(a6)
	move.l	ST_ACC0(a6),S_ACC(a6)
	move.l	a3,S_PEN(a6)
	pea	ST_XA(a6)
	pea	LINEBUF+GUARD
	move.l	ST_X(a6),-(sp)
	move.l	ST_LEFT(a6),-(sp)
	move.l	ST_FN(a6),-(sp)
	move.l	a6,-(sp)
	jsr	_suzy_far
	lea	24(sp),sp
	rts

; a1, a4, a2, d1 as above; calls the right loop
DECODE:	move.l	ST_HSIZ(a6),d4
	move.l	ST_ACC0(a6),a5
	move.l	d1,d6
	move.l	ST_LEFT(a6),d0
	lea	ST_PV(a6),a3
DECODE2:
	lsl.l	#3,d0
	cmp.w	#$100,d4
	bne.b	de1
	cmp.w	#$100,a5
	blt.b	de2
de1:	add.l	#16,d0
de2:	add.l	ST_FN(a6),d0
	lea	LINES(pc),a0
	move.l	(a0,d0.l*4),a0
	jmp	(a0)

; drawing: d0 to d1-1, a1 = screen line
drPUT:	move.l	d0,d2
	addq.l	#7,d1
	lsr.l	#3,d2
	lsr.l	#3,d1
	lea	LINEBUF+GUARD,a0
	sub.l	d2,d1
	lea	(a1,d2.l*4),a1
	lea	(a0,d2.l*8),a0
	move.l	d1,d0
	move.l	#$00ff00ff,d6
	move.l	#$11111111,d7
	subq.l	#1,d0
dp1:	NIBS8	dp2
	MASK
	not.l	d3
	and.l	(a1),d3
	or.l	d1,d3
	move.l	d3,(a1)+
	subq.l	#1,d0
	bpl.b	dp1
	bra.w	DRAWNX
dp2:	addq.l	#4,a1
	subq.l	#1,d0
	bpl.b	dp1
	bra.w	DRAWNX

drXOR:	move.l	d0,d2
	addq.l	#7,d1
	lsr.l	#3,d2
	lsr.l	#3,d1
	lea	LINEBUF+GUARD,a0
	sub.l	d2,d1
	lea	(a1,d2.l*4),a1
	lea	(a0,d2.l*8),a0
	move.l	d1,d0
	move.l	#$00ff00ff,d6
	subq.l	#1,d0
dx1:	NIBS8
	eor.l	d1,(a1)+
	subq.l	#1,d0
	bpl.b	dx1
	bra.w	DRAWNX

; a = d0, b = d1 -> d5, d7 = pixels of the first and last groups,
; a0, a1 there, d0 = groups - 1
EDGES	macro
	moveq	#7,d2
	moveq	#7,d3
	and.l	d0,d2
	and.l	d1,d3
	moveq	#-1,d5
	lsl.l	#2,d2
	moveq	#-1,d7
	lsl.l	#2,d3
	lsr.l	d2,d5
	addq.l	#7,d1
	lsr.l	#3,d0
	lsr.l	#3,d1
	tst.l	d3
	beq.b	ed\@
	lsr.l	d3,d7
	not.l	d7
ed\@:	lea	(a1,d0.l*4),a1
	lea	LINEBUF+GUARD,a0
	sub.l	d0,d1
	lea	(a0,d0.l*8),a0
	move.l	d1,d0
	subq.l	#1,d0
	endm

drSOLID:
	EDGES
	move.l	#$00ff00ff,d6
	tst.l	d0
	beq.b	ds8
	NIBS8				; first group
	and.l	d5,d1
	not.l	d5
	and.l	(a1),d5
	or.l	d1,d5
	move.l	d5,(a1)+
	moveq	#-1,d5
	subq.l	#1,d0
	beq.b	ds8
ds1:	NIBS8				; whole groups
	move.l	d1,(a1)+
	subq.l	#1,d0
	bne.b	ds1
ds8:	and.l	d7,d5
	NIBS8
	and.l	d5,d1
	not.l	d5
	and.l	(a1),d5
	or.l	d1,d5
	move.l	d5,(a1)
	bra.w	DRAWNX

;--- collision buffer ---------------------------------------------------------
COLLIDE:
	movem.l	ST_XA(a6),d0/d1
	move.l	d1,d2
	sub.l	d0,d2
	ble.w	ROWEND
	add.l	d2,d2
	add.l	d2,ST_COST(a6)
	cmp.l	#1,ST_COLL(a6)
	beq.b	cl1
	bsr.w	OTHERPENS
	movem.l	ST_XA(a6),d0/d1
cl1:	move.l	ST_SW(a6),a3
	moveq	#80,d4
	mulu.w	ST_Y+2(a6),d4
	moveq	#0,d3
	move.l	ST_RAM(a6),a5
	add.w	10(a3),d4
	move.w	d4,d3
	lea	(a5,d3.l),a1
	move.l	ST_DRAW(a6),a0
	cmp.l	#drSOLID,a0
	bne.b	cl5
	cmp.l	#1,ST_COLL(a6)
	bne.b	cl4
	; all of it
	EDGES
	move.l	ST_ID(a6),d6
	tst.l	d0
	beq.b	cl3
cl2:	move.l	(a1),d2
	eor.l	d6,d2
	and.l	d5,d2
	moveq	#-1,d5
	eor.l	d2,(a1)+
	subq.l	#1,d0
	bne.b	cl2
cl3:	and.l	d7,d5
	move.l	(a1),d2
	eor.l	d6,d2
	and.l	d5,d2
	eor.l	d2,(a1)
	bra.w	ROWEND
cl4:	bsr.b	GROUPS
	move.l	ST_ID(a6),-(sp)
	move.l	d1,-(sp)
	move.l	a1,-(sp)
	move.l	a0,-(sp)
	bsr.w	_suzy_mark
	lea	16(sp),sp
	bra.w	ROWEND
cl5:	bsr.b	GROUPS
	move.l	ST_FRED(a6),-(sp)
	move.l	ST_ID(a6),-(sp)
	move.l	d1,-(sp)
	move.l	a1,-(sp)
	move.l	a0,-(sp)
	bsr.w	_suzy_coll
	lea	20(sp),sp
	move.l	d0,ST_FRED(a6)
	bra.w	ROWEND

GROUPS:	addq.l	#7,d1
	lsr.l	#3,d0
	lsr.l	#3,d1
	lea	LINEBUF+GUARD,a0
	sub.l	d0,d1
	lea	(a1,d0.l*4),a1
	lea	(a0,d0.l*8),a0
	rts

; decodes the line again with the pens that collide
OTHERPENS:
	move.l	ST_SRC(a6),a2
	move.l	ST_X(a6),d5
	move.l	ST_BITS(a6),d6
	lea	LINEBUF+GUARD,a4
	lea	ST_PC(a6),a3
	move.l	d5,d3
	move.l	ST_HSIZ(a6),d4
	and.l	#$fffffff8,d3
	move.l	ST_ACC0(a6),a5
	move.l	ST_LEFT(a6),d0
	bne.b	op1
	cmp.l	#-GUARD,d5
	blt.b	op3
	lea	(a4,d5.l),a1
	clr.l	(a4,d3.l)
	clr.l	4(a4,d3.l)
	lea	160(a4),a4
	bsr.w	DECODE2
	clr.l	(a1)
	clr.l	4(a1)
	bra.b	op2
op1:	cmp.l	#159+GUARD,d5
	bgt.b	op3
	lea	1(a4,d5.l),a1
	clr.l	(a4,d3.l)
	clr.l	4(a4,d3.l)
	bsr.w	DECODE2
	clr.l	-(a1)
	clr.l	-(a1)
op2:	rts
op3:	bra.w	FARSUB

;--- control lines --------------------------------------------------------------
CONTROL:				; d1 = -1 end of sprite, 0 next quadrant
	and.l	#$ffff,d0
	add.l	#56,ST_COST(a6)
	move.l	d0,ST_DLINE(a6)
	tst.l	d1
	beq.w	QUAD
	; end of sprite
	clr.l	ST_SHIFT(a6)
	move.l	ST_SW(a6),a3
	move.l	ST_HSIZ(a6),d1
	move.l	ST_VSIZ(a6),d2
	move.w	d0,$12(a3)
	move.w	d1,$18(a3)
	move.w	d2,$1a(a3)
	move.l	ST_SCB(a6),d0
	add.w	$24(a3),d0		; where the collision number goes
	and.l	#$ffff,d0
	lea	(a5,d0.l),a0
	tst.l	ST_COLL(a6)
	beq.b	ct1
	lea	drSOLID(pc),a1
	cmp.l	ST_DRAW(a6),a1
	beq.b	ct1
	move.b	ST_FRED+3(a6),(a0)
ct1:	btst	#2,ST_FLAGS+2(a6)	; EVERON
	beq.w	skipspr
	bset	#7,(a0)
	tst.l	ST_EVER(a6)
	beq.w	skipspr
	bclr	#7,(a0)
	bra.w	skipspr

;--- pens -------------------------------------------------------------------------
; d0/d1 = 16 pens; d7 = SPRCTL0. Keeps d4-d7, a2, a3, a5
PENS:	movem.l	d4-d7,-(sp)
	moveq	#7,d3
	movem.l	d0/d1,ST_K0(a6)
	and.l	d7,d3
	lsr.l	#1,d3
	subq.l	#1,d3
	seq	d3
	extb.l	d3
	lea	ST_PV+16*4(a6),a0
	move.l	d3,ST_KCLS(a6)
	moveq	#99,d4			; first pen 14
	moveq	#99,d5			; first pen 15
	moveq	#15,d6
	move.l	#$01010101,d7
pe1:	moveq	#15,d2			; from the last one
	and.l	d1,d2
	cmp.l	#14,d2
	bcs.b	pe3
	bne.b	pe2
	move.l	d6,d4
	bra.b	pe3
pe2:	move.l	d6,d5
	tst.l	d3
	beq.b	pe3
	moveq	#0,d2
pe3:	mulu.l	d7,d2
	lsr.l	#4,d1
	move.l	d2,-(a0)
	moveq	#7,d2
	and.l	d6,d2
	bne.b	pe4
	move.l	d0,d1
pe4:	subq.l	#1,d6
	bpl.b	pe1
	move.l	d4,ST_MINE(a6)
	move.l	d5,ST_MINF(a6)
	movem.l	(sp)+,d4-d7
	rts

; pens that collide, for type d3. Keeps d1, d3, d6, d7
PENSC:	movem.l	d1/d3/d6,-(sp)
	lea	ST_PC+16*4(a6),a0
	movem.l	ST_K0(a6),d0/d1
	moveq	#15,d6
pc1:	moveq	#15,d2
	moveq	#0,d4
	and.l	d1,d2
	beq.b	pc2
	moveq	#-1,d4
	cmp.l	#14,d2
	bne.b	pc3
	cmp.l	#3,d3
	beq.b	pc3
	moveq	#0,d4
	bra.b	pc3
pc2:	tst.l	d3			; backgrounds: pen 0 counts
	bne.b	pc3
	moveq	#-1,d4
pc3:	and.l	#$01010101,d4
	lsr.l	#4,d1
	move.l	d4,-(a0)
	moveq	#7,d2
	and.l	d6,d2
	bne.b	pc4
	move.l	d0,d1
pc4:	subq.l	#1,d6
	bpl.b	pc1
	movem.l	(sp)+,d1/d3/d6
	rts

; by type: bit 7 no collisions; bit 0, 1: pens 14, 15 are special
CMODE:	dc.b	1,$80,3,2,0,$80,1,1
; quadrant order for each start; it goes around
	cnop	0,8
QSEQ:	dc.b	0,2,3,1,0,2,3,1
	dc.b	1,0,2,3,1,0,2,3
	dc.b	2,3,1,0,2,3,1,0
	dc.b	3,1,0,2,3,1,0,2
QFLIP:	dc.b	0,2,1,3
	even

; void suzy_key(u32 k0, u32 k1): the 16 pens from outside (reset, snapshots)
_suzy_key:
	movem.l	4(sp),d0/d1
	movem.l	d2-d7/a2-a6,-(sp)
	lea	STATE,a6
	moveq	#0,d7
	bsr.w	PENS
	movem.l	(sp)+,d2-d7/a2-a6
	rts

	section	suzybss,bss
	cnop	0,16
STATE:	ds.b	ST_SIZE
	cnop	0,16
	ds.b	16
LINEBUF: ds.b	GUARD*2+160+32
