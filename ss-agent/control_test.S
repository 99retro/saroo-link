! Self-test of vpad under qemu-sh4eb: a fake pad_read at its ssfirm address. Exit 0 = pass, else the failed check.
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
	.macro callv
	mov.l	9f, r0
	jsr	@r0
	nop
	bra	8f
	mov.l	r0, @r8
	.balign 4
9:	.long	vpad
8:
	.endm

	.macro callp
	mov.l	9f, r0
	jsr	@r0
	nop
	bra	8f
	nop
	.balign 4
9:	.long	poke
8:
	.endm

	.section .pad, "ax"
	nop			! the section starts at 0x020010E0, pad_read 2 further
	mov.l	1f, r0		! returns the word at `reading`
	rts
	mov.l	@r0, r0
	.balign 4
1:	.long	reading

	.section .test, "ax"
	.global _start
_start:
	mov.l	1f, r8
	bra	2f
	nop
	.balign 4
1:	.long	got
2:	put	reading, 0x00000400	! the real pad: A held
	put	buttons, 0x00002000	! the Link: DOWN
	callv
	expect	1, got, 0x00002400
	expect	2, calls, 1
	put	reading, 0xffffffff	! no reading this call: passed through untouched
	callv
	expect	3, got, 0xffffffff
	expect	4, calls, 2
	put	poke_at, target
	put	poke_value, 0x08
	put	poke_left, 2
	put	peek_at, watched
	callp
	expect	5, target, 0x08000000	! the byte written
	expect	6, poke_left, 1
	expect	7, peek_val, 0x12345678
	put	target, 0
	callp
	callp
	expect	8, target, 0x08000000	! one more call, then none
	expect	9, poke_left, 0
	put	target, 0
	callp
	expect	10, target, 0
	mov	#0, r4			! pass (reset never returns: not run here)
	mov	#1, r3
	trapa	#0x11

	.section .data
	.balign 4
reading:	.long 0
got:		.long 0
target:		.long 0
watched:	.long 0x12345678
