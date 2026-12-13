! Self-test of the pop-up painter under qemu-sh4eb: fake VDP1 registers and frame buffer at their real addresses.
! Exit status 0 = pass, otherwise the number of the failed check.
	.equ BASE, 0x25c80000 + (12 * 512 + 40) * 2
	.equ R, 1024			! one frame-buffer row
	.macro intr			! the agent calls the hook as a plain function
	mov.l	9f, r0
	jsr	@r0
	nop
	bra	8f
	nop
	.balign 4
9:	.long	popup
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
	put	0x25c00000, 0x00000000		! VDP1 list: a sprite, next
	put	0x25c00004, 0x00280000		! 16 bits a pixel
	put	0x25c00008, 0x06000208		! texture at 0x3000, 16 x 8: 256 bytes, to 0x3100
	put	0x25c00020, 0x20040010		! polygon, call 0x80
	put	0x25c00024, 0x00040000		! Gouraud
	put	0x25c0003c, 0x20000000		! its table at 0x10000
	put	0x25c00080, 0x70000000		! a skipped sprite, return: to 0x40
	put	0x25c00088, 0x0a000101		! its texture at 0x5000 is not drawn
	put	0x25c00040, 0x10040020		! assign 0x100
	put	0x25c00100, 0x80000000		! END
	put	stats+12, 1			! one probe asked for
	put	data, 0x9421833f		! navy, gold
	put	data+4, 0xffff0000		! text row 0 in white
	put	data+0x48, 0x8000801f		! palette 0 black, 1 red
	put	data+0x4c, 0xfc000000		! 2 blue
	put	data+0x68, 0x12000000		! badge row 0: pixels 0, 1 = colours 1, 2
	put	data+0x268, 0x80000001		! text row 0: pixels 0 and 31
	put	0x25d00014, 0x00001000		! MODR: version 1, TVM 0
	put	0x25d00010, 0			! EDSR: VDP1 still drawing
	put	state+4, 1
	mov	#4, r4
	mov	#5, r5
	mov	#6, r6
	mov	#7, r7
	mov	#8, r8
	mov	#9, r9
	mov	#10, r10
	mov	r15, r11
	intr
	mov	#53, r0			! the probe keeps r4-r10 and the stack
	mov	r4, r0
	cmp/eq	#4, r0
	bf	.bad
	mov	r5, r0
	cmp/eq	#5, r0
	bf	.bad
	mov	r6, r0
	cmp/eq	#6, r0
	bf	.bad
	mov	r7, r0
	cmp/eq	#7, r0
	bf	.bad
	mov	r8, r0
	cmp/eq	#8, r0
	bf	.bad
	mov	r9, r0
	cmp/eq	#9, r0
	bf	.bad
	mov	r10, r0
	cmp/eq	#10, r0
	bf	.bad
	cmp/eq	r15, r11
	bt	.good
.bad:	mov	#53, r4
	mov	#1, r3
	trapa	#0x11
.good:
	expect	1, BASE, 0			! nothing painted, and the next end of frame will paint
	expect	2, state+4, 0
	expect	45, stats+12, 0			! the probe ran once, on the first call
	expect	46, stats+16, 0x100		! END there
	expect	47, stats+20, 5
	expect	48, stats+24, 0x100
	expect	49, stats+28, 0x3100
	expect	50, stats+36, 0x01000001	! pages 0 (the list) and 3 (the texture)
	expect	51, stats+40, 0		! not 5: skipped
	expect	52, stats+52, 0x01000000	! page 16: the Gouraud table
	expect	3, 0x25f800c0, 0x0050000c	! window 0: x 40 (bits 9-1), y 12
	expect	4, 0x25f800c4, 0x022e0033	! to x 279, y 51
	expect	5, 0x25f800d0, 0x02020202	! NBG0-3 transparent inside
	expect	6, 0x25f800d4, 0x00020000	! RBG0 too, the sprite layer untouched

	put	0x25d00010, 0x00020000		! CEF
	mov	#4, r4
	mov	#5, r5
	mov	#6, r6
	mov	#7, r7
	mov	#8, r8
	mov	#9, r9
	mov	#10, r10
	mov	#11, r11
	mov	#12, r12
	mov	#13, r13
	mov	#14, r14
	intr
	mov.l	1f, r0
	mov.l	r4, @r0
	mov.l	r5, @(4, r0)
	mov.l	r6, @(8, r0)
	mov.l	r7, @(12, r0)
	mov.l	r8, @(16, r0)
	mov.l	r9, @(20, r0)
	mov.l	r10, @(24, r0)
	mov.l	r11, @(28, r0)
	mov.l	r12, @(32, r0)
	mov.l	r13, @(36, r0)
	bra	2f
	mov.l	r14, @(40, r0)
	.balign 4
1:	.long	saw
2:	expect	7, BASE, 0x833f833f		! top edge gold
	expect	8, BASE+476, 0x833f833f
	expect	9, BASE+R, 0x833f9421		! frame, navy
	expect	10, BASE+R+4, 0x94219421
	expect	11, BASE+R+8, 0x94219421	! no badge on row 1
	expect	12, BASE+R+476, 0x9421833f	! navy, frame
	expect	13, BASE+4*R+8, 0x801ffc00	! badge row 0: red, blue
	expect	14, BASE+4*R+12, 0x80008000	! then colour 0
	expect	15, BASE+3*R+80, 0xffff9421	! text row 0, pixel 0 lit, in its row colour
	expect	16, BASE+3*R+84, 0x94219421
	expect	17, BASE+3*R+140, 0x9421ffff	! pixel 31 lit
	expect	18, BASE+4*R+80, 0x94219421	! text row 1: nothing lit
	expect	19, BASE+39*R+240, 0x833f833f	! bottom edge
	expect	20, BASE-4, 0			! and nothing outside the box
	expect	21, BASE+480, 0
	expect	22, BASE+40*R, 0
	expect	23, state, 0			! not painting any more, this frame painted
	expect	24, state+4, 1
	expect	25, saw, 4
	expect	26, saw+4, 5
	expect	27, saw+8, 6
	expect	28, saw+12, 7
	expect	29, saw+16, 8
	expect	30, saw+20, 9
	expect	31, saw+24, 10
	expect	32, saw+28, 11
	expect	33, saw+32, 12
	expect	34, saw+36, 13
	expect	35, saw+40, 14

	put	BASE, 0x12345678
	intr				! same frame: painted once already
	expect	36, BASE, 0x12345678

	put	0x25d00010, 0			! the next frame is painted again
	intr
	put	0x25d00010, 0x00020000
	intr
	expect	44, BASE, 0x833f833f
	put	BASE, 0x12345678

	put	closing, 1
	put	0x25d00010, 0			! a new frame
	intr
	put	0x25d00010, 0x00020000
	intr
	expect	37, 0x25f800d0, 0		! layers back
	expect	38, 0x25f800d4, 0
	expect	39, BASE, 0x12345678		! and nothing painted

	put	closing, 0
	put	0x25d00014, 0x00001001		! TVM 1 (8-bit buffer): no window, no box
	put	0x25d00010, 0
	intr
	put	0x25d00010, 0x00020000
	intr
	expect	40, 0x25f800d0, 0
	expect	41, BASE, 0x12345678

	put	0x25d00014, 0x00001000		! TVM 0 again
	put	0x25d00010, 0			! VDP1 drawing, its end never caught
	put	stats+168, 100			! no frame end seen for a while
	put	stats+164, 0x500
	put	0x25d00014, 0x00101000		! COPR went back: a frame starts
	put	BASE, 0x12345678
	intr
	expect	54, BASE, 0x833f833f		! painted at once
	expect	55, stats+164, 0x10
	put	BASE, 0x12345678
	put	0x25d00014, 0x00201000		! the same frame, further on
	intr
	expect	56, BASE, 0x12345678
	put	stats+168, 0			! an end seen lately: wait for the next one
	put	stats+164, 0x500
	put	0x25d00014, 0x00101000
	intr
	expect	57, BASE, 0x12345678

	mov	#0, r4
	mov	#1, r3
	trapa	#0x11

	.section .data
	.balign 4
saw:	.space 44
