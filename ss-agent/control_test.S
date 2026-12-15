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

	.macro callf f
	mov.l	9f, r0
	jsr	@r0
	nop
	bra	8f
	nop
	.balign 4
9:	.long	\f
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
	put	plong_at, target	! plong: the long, once
	put	plong_val, 0x02f200c8
	callf	plong
	expect	11, target, 0x02f200c8
	expect	12, plong_at, 0
	put	target, 0
	callf	plong
	expect	13, target, 0
	put	gpad_real, getter	! gpad: the game's getter, with the Link's START cleared in its reading
	put	reading2, 0xffff0000
	put	reading2 + 8, 0xffff0000
	put	buttons, 0x00000800
	mov.l	3f, r4
	callf	gpad
	bra	4f
	nop
	.balign 4
3:	.long	out
4:	expect	14, reading2, 0xf7ff0000
	expect	14, reading2 + 8, 0xf7ff0000
	expect	15, out, reading2
	put	getter_ret, 0		! a good reading returns 0 too: still pressed
	put	reading2, 0xffff0000
	put	reading2 + 8, 0xffff0000
	mov.l	7f, r4
	callf	gpad
	bra	8f
	nop
	.balign 4
7:	.long	out
8:	expect	17, reading2, 0xf7ff0000
	expect	17, reading2 + 8, 0xf7ff0000
	put	getter_ret, 2		! no new reading (*r4 left as it was): an odd word, or one outside work RAM-H,
	put	reading2, 0xffff0000
	put	reading2 + 8, 0xffff0000	! is not used
	put	out, reading2 + 1
	mov.l	7f, r4
	callf	gpad
	bra	8f
	nop
	.balign 4
7:	.long	out
8:	expect	18, reading2, 0xffff0000
	expect	18, reading2 + 8, 0xffff0000
	put	out, 0x02000000
	mov.l	5f, r4
	bra	6f
	nop
	.balign 4
5:	.long	out
6:	callf	gpad
	expect	16, reading2, 0xffff0000
	expect	16, reading2 + 8, 0xffff0000
	put	p2_at, 0		! pad2: nothing to do while no word is set
	put	target, 0x12345678
	callf	pad2
	expect	19, target, 0x12345678
	put	p2_at, target		! A held: the word, and push down the first call only
	put	p2_push_at, target + 2
	put	p2_val, 0x0000fbff
	callf	pad2
	expect	20, target, 0xfbfffbff
	callf	pad2
	expect	21, target, 0xfbffffff
	put	p2_val, 0x0000ffff	! released: both up
	callf	pad2
	expect	22, target, 0xffffffff
	mov	#0, r4			! pass (reset never returns: not run here)
	mov	#1, r3
	trapa	#0x11

	.section .data
	.balign 4
reading:	.long 0
got:		.long 0
target:		.long 0
watched:	.long 0x12345678
reading2:	.long 0, 0, 0		! the getter's reading: data at +0, push at +8 (halfwords)
out:		.long 0
getter_ret:	.long 1

	.section .test, "ax"
getter:				! fake SGL getter: *r4 = &reading2 and returns getter_ret; 2: no reading, returns 0
	mov.l	1f, r0
	mov.l	@r0, r0
	cmp/eq	#2, r0
	bt	2f
	mov.l	3f, r1
	rts
	mov.l	r1, @r4
2:	rts
	mov	#0, r0
	.balign 4
1:	.long	getter_ret
3:	.long	reading2
