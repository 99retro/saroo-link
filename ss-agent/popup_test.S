! Self-test of the pop-up painter under qemu-sh4eb: fake VDP1 registers and frame buffer at their real addresses.
! Exit status 0 = pass, otherwise the number of the failed check.
	.equ BASE, 0x25c80000 + (16 * 512 + 48) * 2
	.macro call f
	mov.l	9f, r0
	jsr	@r0
	nop
	bra	8f
	nop
	.balign 4
9:	.long	\f
8:
	.endm
	.macro put addr, val
	mov.l	9f, r1
	mov.l	7f, r0
	bra	8f
	mov.l	r0, @r1
	.balign 4
9:	.long	\addr
7:	.long	\val
8:
	.endm
	.macro expect n, addr, val
	mov.l	9f, r1
	mov.l	7f, r0
	mov.l	@r1, r1
	cmp/eq	r0, r1
	bt	8f
	mov	#\n, r4
	mov	#1, r3
	trapa	#0x11
	.balign 4
9:	.long	\addr
7:	.long	\val
8:
	.endm

	.section .test, "ax"
	.global _start
_start:
	put	bitmap, 0xa0000001		! pixels 0, 2 and 31 of the first row
	put	bitmap+19*28+24, 0x00000001	! the last pixel of the last row
	put	0x25d00014, 0x00001000		! MODR: version 1, TVM 0
	put	0x25d00010, 0			! EDSR: VDP1 still drawing
	put	state+4, 1
	call	popup
	expect	1, BASE, 0			! nothing painted, and the next end of frame will paint
	expect	2, state+4, 0

	put	0x25d00010, 0x00020000		! CEF
	mov	#4, r4
	mov	#5, r5
	mov	#6, r6
	mov	#7, r7
	mov	#8, r8
	mov	#9, r9
	call	popup
	mov.l	1f, r0
	mov.l	r4, @r0
	mov.l	r5, @(4, r0)
	mov.l	r6, @(8, r0)
	mov.l	r7, @(12, r0)
	mov.l	r8, @(16, r0)
	bra	2f
	mov.l	r9, @(20, r0)
	.balign 4
1:	.long	saw
2:	expect	3, BASE, 0xffff8000
	expect	4, BASE+4, 0xffff8000
	expect	5, BASE+60, 0x8000ffff
	expect	6, BASE+64, 0x80008000
	expect	7, BASE+19*1024+444, 0x8000ffff	! last two pixels of the box
	expect	8, BASE-4, 0			! and nothing outside it
	expect	9, BASE+448, 0
	expect	10, BASE+20*1024, 0
	expect	11, saw, 4
	expect	12, saw+4, 5
	expect	13, saw+8, 6
	expect	14, saw+12, 7
	expect	15, saw+16, 8
	expect	16, saw+20, 9
	expect	17, state, 0
	expect	18, state+4, 1

	put	BASE, 0x12345678		! same frame: not painted twice
	call	popup
	expect	19, BASE, 0x12345678
	put	0x25d00010, 0			! next frame, in a mode without the plain buffer: left alone
	call	popup
	put	0x25d00010, 0x00020000
	put	0x25d00014, 0x00001001
	call	popup
	expect	20, BASE, 0x12345678
	put	0x25d00010, 0			! next frame, entered while painting below: left alone
	call	popup
	put	0x25d00010, 0x00020000
	put	0x25d00014, 0x00001000
	put	state, 1
	call	popup
	expect	21, BASE, 0x12345678
	put	state, 0			! and painted once that is over
	call	popup
	expect	22, BASE, 0xffff8000
	mov	#0, r4
	mov	#1, r3
	trapa	#0x11
	.data
saw:	.space 24
