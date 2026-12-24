;----------------------------------------------------------------------------
; video_060.asm - Lynx screen lines to the Amiga, two pixels for each one
;----------------------------------------------------------------------------
	xdef	_vid_diff
	xdef	_vid_chunky
	xdef	_vid_chunky16
	xdef	_vid_planar
	xdef	_vid_mktab
	section	lynxvid,code
	mc68060

; int vid_diff(const u32 *line, u32 *copy): 80 bytes; copies and tells if they
; were different
	cnop	0,16
_vid_diff:
	movem.l	4(sp),a0/a1
	move.w	#19,d1
vd1:	move.l	(a0)+,d0
	cmp.l	(a1)+,d0
	bne.b	vd2
	dbf	d1,vd1
	moveq	#0,d0
	rts
vd2:	move.l	d0,-4(a1)
	bra.b	vd4
vd3:	move.l	(a0)+,(a1)+
vd4:	dbf	d1,vd3
	moveq	#1,d0
	rts

; void vid_chunky(const u8 *line, u8 *row1, u8 *row2, const u32 *tab, int longs)
; tab: for each byte (two pixels) the four pens; longs: of the line, 8 pixels each
	cnop	0,16
_vid_chunky:
	movem.l	d2-d4/a2/a3,-(sp)
	movem.l	4+20(sp),a0-a3
	move.l	20+20(sp),d4
	add.l	d4,d4
	subq.l	#1,d4
	moveq	#0,d0
	moveq	#0,d1
vc1:	move.b	(a0)+,d0
	move.b	(a0)+,d1
	move.l	(a3,d0.l*4),d2
	move.l	(a3,d1.l*4),d3
	move.l	d2,(a1)+
	move.l	d3,(a1)+
	move.l	d2,(a2)+
	move.l	d3,(a2)+
	dbf	d4,vc1
	movem.l	(sp)+,d2-d4/a2/a3
	rts

; the same with 16 + 16 longs, high and low nibble, for lines with a palette
; of their own
	cnop	0,16
_vid_chunky16:
	movem.l	d2-d4/a2-a4,-(sp)
	movem.l	4+24(sp),a0-a3
	move.l	20+24(sp),d4
	lea	64(a3),a4
	lsl.l	#2,d4
	subq.l	#1,d4
vh1:	moveq	#0,d0
	moveq	#15,d1
	move.b	(a0)+,d0
	and.l	d0,d1
	lsr.l	#4,d0
	move.l	(a3,d0.l*4),d2
	or.l	(a4,d1.l*4),d2
	move.l	d2,(a1)+
	move.l	d2,(a2)+
	dbf	d4,vh1
	movem.l	(sp)+,d2-d4/a2-a4
	rts

; void vid_mktab(u32 *tab256, const u32 *hilo): all the pairs
	cnop	0,16
_vid_mktab:
	movem.l	4(sp),a0/a1
	movem.l	d2-d3/a2,-(sp)
	moveq	#15,d3
vm1:	move.l	12+8(sp),a2		; the low nibbles
	move.l	(a1)+,d1
	lea	64(a2),a2
	moveq	#15,d2
vm2:	move.l	(a2)+,d0
	or.l	d1,d0
	move.l	d0,(a0)+
	dbf	d2,vm2
	dbf	d3,vm1
	movem.l	(sp)+,d2-d3/a2
	rts

; void vid_planar(const u8 *line, u8 **planes, int offset, const u32 *tab)
; tab: for each byte (two pixels) plane 3-0 in its four bytes, each with the
; two pixels doubled in the low nibble. 40 bytes to each of 4 planes.
	cnop	0,16
_vid_planar:
	movem.l	d2-d7/a2-a6,-(sp)
	move.l	4+44(sp),a0
	move.l	8+44(sp),a1
	move.l	12+44(sp),d0
	move.l	16+44(sp),a6
	movem.l	(a1),a2-a5
	add.l	d0,a2
	add.l	d0,a3
	add.l	d0,a4
	add.l	d0,a5
	moveq	#0,d6
	moveq	#0,d7
	pea	10.w
vp1:	; 8 bytes of source: four longs with one byte per plane
	move.b	(a0)+,d6
	move.b	(a0)+,d7
	move.l	(a6,d6.l*4),d0
	lsl.l	#4,d0
	or.l	(a6,d7.l*4),d0		; d0 = 3a 2a 1a 0a
	move.b	(a0)+,d6
	move.b	(a0)+,d7
	move.l	(a6,d6.l*4),d1
	lsl.l	#4,d1
	or.l	(a6,d7.l*4),d1		; d1 = 3b 2b 1b 0b
	move.b	(a0)+,d6
	move.b	(a0)+,d7
	move.l	(a6,d6.l*4),d2
	lsl.l	#4,d2
	or.l	(a6,d7.l*4),d2		; d2 = 3c 2c 1c 0c
	move.b	(a0)+,d6
	move.b	(a0)+,d7
	move.l	(a6,d6.l*4),d3
	lsl.l	#4,d3
	or.l	(a6,d7.l*4),d3		; d3 = 3d 2d 1d 0d
	; 4x4 bytes transposed
	move.l	d0,d4
	move.l	d1,d5
	lsr.l	#8,d5
	eor.l	d4,d5
	and.l	#$00ff00ff,d5
	eor.l	d5,d0			; 3a 3b 1a 1b
	lsl.l	#8,d5
	eor.l	d5,d1			; 2a 2b 0a 0b
	move.l	d3,d5
	lsr.l	#8,d5
	eor.l	d2,d5
	and.l	#$00ff00ff,d5
	eor.l	d5,d2			; 3c 3d 1c 1d
	lsl.l	#8,d5
	eor.l	d5,d3			; 2c 2d 0c 0d
	move.l	d0,d4
	move.w	d2,d5
	swap	d2
	move.w	d2,d4			; 3a 3b 3c 3d
	swap	d0
	move.l	d4,(a5)+		; plane 3
	move.w	d5,d0			; 1a 1b 1c 1d
	move.l	d1,d4
	move.l	d0,(a3)+		; plane 1
	move.w	d3,d5
	swap	d3
	move.w	d3,d4			; 2a 2b 2c 2d
	swap	d1
	move.l	d4,(a4)+		; plane 2
	move.w	d5,d1			; 0a 0b 0c 0d
	move.l	d1,(a2)+		; plane 0
	subq.l	#1,(sp)
	bne.w	vp1
	addq.l	#4,sp
	movem.l	(sp)+,d2-d7/a2-a6
	rts

;----------------------------------------------------------------------------
; Games played with the console upright
;----------------------------------------------------------------------------
	xdef	_vid_turn
	xdef	_vid_diffn
	xdef	_vid_map
	xdef	_vid_chunky3

; void vid_turn(const u8 *hi, const u8 *lo, u8 *dst, int stride)
; Two screen lines become two columns, one byte wide: for each pixel along
; the lines, a byte with the one of hi and the one of lo, `stride' apart.
	cnop	0,16
_vid_turn:
	movem.l	4(sp),a0/a1
	movem.l	d2-d6/a2,-(sp)
	move.l	12+24(sp),a2
	move.l	16+24(sp),d5
	moveq	#79,d4
	moveq	#$0f,d6
vt1:	moveq	#0,d0
	moveq	#0,d1
	move.b	(a0)+,d0		; AB
	move.b	(a1)+,d1		; ab
	move.l	d6,d2
	move.l	d6,d3
	and.l	d0,d2			; B
	and.l	d1,d3			; b
	sub.l	d2,d0			; A0
	lsr.l	#4,d1			; a
	lsl.l	#4,d2			; B0
	or.l	d1,d0
	or.l	d3,d2
	move.b	d0,(a2)
	add.l	d5,a2
	move.b	d2,(a2)
	add.l	d5,a2
	dbf	d4,vt1
	movem.l	(sp)+,d2-d6/a2
	rts

; int vid_diffn(const u32 *line, u32 *copy, int longs)
	cnop	0,16
_vid_diffn:
	movem.l	4(sp),a0/a1
	move.l	12(sp),d1
	subq.l	#1,d1
dn1:	move.l	(a0)+,d0
	cmp.l	(a1)+,d0
	bne.b	dn2
	dbf	d1,dn1
	moveq	#0,d0
	rts
dn2:	move.l	d0,-4(a1)
	bra.b	dn4
dn3:	move.l	(a0)+,(a1)+
dn4:	dbf	d1,dn3
	moveq	#1,d0
	rts

; int vid_span(const u32 *line, u32 *copy, int longs)
; Copies and tells which part was different: first long << 16 | number of
; longs, 0 if none. The bus of a graphics card is slow, so only that is sent.
	xdef	_vid_span
	cnop	0,16
_vid_span:
	movem.l	4(sp),a0/a1
	move.l	12(sp),d1
	move.l	d2,-(sp)
	move.l	d1,d2			; longs
	subq.l	#1,d1
sp1:	move.l	(a0)+,d0
	cmp.l	(a1)+,d0
	bne.b	sp2
	dbf	d1,sp1
	moveq	#0,d0
	move.l	(sp)+,d2
	rts
sp2:	move.l	d0,-4(a1)		; d1 more after this one
	sub.l	d1,d2
	subq.l	#1,d2			; first
	swap	d2
	lea	(a0,d1.l*4),a0
	lea	(a1,d1.l*4),a1
	addq.l	#1,d1
sp3:	subq.l	#1,d1			; from the end back; stops at the first one
	beq.b	sp5
	move.l	-(a0),d0
	cmp.l	-(a1),d0
	beq.b	sp3
	move.l	d0,(a1)
	addq.l	#1,d1
	move.w	d1,d2			; first to last
	subq.l	#2,d1
	beq.b	sp6
sp4:	move.l	-(a0),-(a1)
	subq.l	#1,d1
	bne.b	sp4
	bra.b	sp6
sp5:	move.w	#1,d2
sp6:	move.l	d2,d0
	move.l	(sp)+,d2
	rts

; void vid_map(const u8 *src, u8 *lo, u8 *hi, const u8 *maps): 80 bytes, each
; pixel n becomes pen maps[n]: low nibbles to lo, high ones to hi.
; maps: 4 x 16 bytes: low << 4, low, high << 4, high
	cnop	0,16
_vid_map:
	movem.l	d2-d7/a2-a6,-(sp)
	movem.l	4+44(sp),a0-a3
	lea	16(a3),a4
	lea	32(a3),a5
	lea	48(a3),a6
	moveq	#79,d7
	moveq	#15,d6
ma1:	moveq	#0,d0
	move.l	d6,d1
	move.b	(a0)+,d0
	and.l	d0,d1
	lsr.l	#4,d0
	move.b	(a3,d0.l),d2
	move.b	(a5,d0.l),d3
	or.b	(a4,d1.l),d2
	or.b	(a6,d1.l),d3
	move.b	d2,(a1)+
	move.b	d3,(a2)+
	dbf	d7,ma1
	movem.l	(sp)+,d2-d7/a2-a6
	rts

; void vid_chunky3(const u8 *src, u8 *dst, int pitch, const u32 *pens, int longs)
; 8 pixels for each long, three times as wide and three rows. pens: 16 longs, the pen in
; the four bytes.
	cnop	0,16
_vid_chunky3:
	movem.l	d2-d7/a2-a6,-(sp)
	movem.l	4+44(sp),a0/a1
	move.l	12+44(sp),d0
	move.l	16+44(sp),a6
	lea	(a1,d0.l),a2
	lea	(a2,d0.l),a3
	move.l	20+44(sp),a5
	add.l	a5,a5
	subq.l	#1,a5
vq1:	moveq	#0,d0
	moveq	#0,d2
	moveq	#15,d1
	moveq	#15,d3
	move.b	(a0)+,d0		; ab
	move.b	(a0)+,d2		; cd
	and.l	d0,d1
	and.l	d2,d3
	lsr.l	#4,d0
	lsr.l	#4,d2
	move.l	(a6,d0.l*4),d0		; aaaa
	move.l	(a6,d1.l*4),d1		; bbbb
	move.l	(a6,d2.l*4),d2		; cccc
	move.l	(a6,d3.l*4),d3		; dddd
	move.b	d1,d0			; aaab
	move.w	d2,d1			; bbcc
	move.l	d3,d4
	move.l	d2,d5
	and.l	#$00ffffff,d4
	and.l	#$ff000000,d5
	or.l	d5,d4			; cddd
	move.l	d0,(a1)+
	move.l	d1,(a1)+
	move.l	d4,(a1)+
	move.l	d0,(a2)+
	move.l	d1,(a2)+
	move.l	d4,(a2)+
	move.l	d0,(a3)+
	move.l	d1,(a3)+
	move.l	d4,(a3)+
	subq.l	#1,a5
	tst.l	a5
	bpl.b	vq1
	movem.l	(sp)+,d2-d7/a2-a6
	rts

; void vid_planar3(const u8 *src, u8 **planes, int offset, const u32 *tab,
;	const u32 *x3)
; 104 pixels to 4 planes, 312 bits wide (39 bytes; the 40th gets 0).
; tab: plane 3-0 of the two pixels of a byte in the low 2 bits of each of its
; bytes. x3: each bit of a byte three times, in the low 24 bits.
	xdef	_vid_planar3
	cnop	0,16
_vid_planar3:
	movem.l	d2-d7/a2-a6,-(sp)
	lea	-64(sp),sp		; 4 planes of 16 bytes
	move.l	4+44+64(sp),a0
	move.l	16+44+64(sp),a1
	move.l	sp,a2
	moveq	#12,d7
	moveq	#0,d1
	moveq	#0,d2
vy1:	move.b	(a0)+,d1
	move.b	(a0)+,d2
	move.l	(a1,d1.l*4),d0
	lsl.l	#2,d0
	or.l	(a1,d2.l*4),d0
	move.b	(a0)+,d1
	move.b	(a0)+,d2
	lsl.l	#2,d0
	or.l	(a1,d1.l*4),d0
	lsl.l	#2,d0
	or.l	(a1,d2.l*4),d0
	move.b	d0,(a2)
	lsr.l	#8,d0
	move.b	d0,16(a2)
	lsr.l	#8,d0
	move.b	d0,32(a2)
	lsr.l	#8,d0
	move.b	d0,48(a2)
	addq.l	#1,a2
	dbf	d7,vy1
	; each plane, four bytes to three longs
	move.l	20+44+64(sp),a1
	move.l	8+44+64(sp),a3
	move.l	sp,a2
	moveq	#3,d7
vy2:	move.l	(a3)+,a4
	add.l	12+44+64(sp),a4
	moveq	#2,d6
vy3:	moveq	#0,d1
	moveq	#0,d2
	moveq	#0,d3
	moveq	#0,d4
	move.b	(a2)+,d1
	move.b	(a2)+,d2
	move.b	(a2)+,d3
	move.b	(a2)+,d4
	move.l	(a1,d1.l*4),d1
	move.l	(a1,d2.l*4),d2
	move.l	(a1,d3.l*4),d3
	move.l	(a1,d4.l*4),d4
	lsl.l	#8,d1
	move.l	d2,d0
	swap	d0
	and.l	#$ff,d0
	or.l	d0,d1			; 111 2
	move.l	d1,(a4)+
	move.l	d3,d0
	swap	d2
	clr.w	d2
	lsr.l	#8,d0
	or.l	d0,d2			; 22 33
	move.l	d2,(a4)+
	ror.l	#8,d3
	and.l	#$ff000000,d3
	or.l	d3,d4			; 3 444
	move.l	d4,(a4)+
	dbf	d6,vy3
	moveq	#0,d1
	move.b	(a2)+,d1
	move.l	(a1,d1.l*4),d1
	lsl.l	#8,d1
	move.l	d1,(a4)+
	addq.l	#3,a2
	dbf	d7,vy2
	lea	64(sp),sp
	movem.l	(sp)+,d2-d7/a2-a6
	rts
