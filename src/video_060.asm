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

; void vid_chunky(const u8 *line, u8 *row1, u8 *row2, const u32 *tab)
; tab: for each byte (two pixels) the four pens
	cnop	0,16
_vid_chunky:
	movem.l	d2-d4/a2/a3,-(sp)
	movem.l	4+20(sp),a0-a3
	moveq	#39,d4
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
	lea	64(a3),a4
	moveq	#79,d4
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
