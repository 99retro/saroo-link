! The pop-up painter. The agent calls it on every interrupt it sees while the MCU side asks (ctl HOOK_ON); it
! writes one small two-colour box straight into the frame buffer VDP1 is drawing, once per frame, right after
! VDP1 has drawn the game's own list (EDSR.CEF), so the box is on top when that buffer goes to the screen.
! Lives at Saturn 0x02F10000 (MCU 0x61F10000), free cartridge SDRAM beside the agent. The Link writes this code
! once, then for each box the 224 x 20 bitmap (1 bit per pixel, rows of 7 longs) and only then turns the hook on.
!
! Cost while a box is up: 560 bytes read from the cartridge and 4480 pixels written per frame, some 2 ms inside
! the game's interrupt. Idle entries (frame still being drawn, or already painted) cost two reads.
! ponytail: only the plain 16-bit frame buffer (TVM 0). 8-bit high resolution and rotation buffers get no box;
! a game that never lets VDP1 reach its END command neither. Colours are RGB words (0x8000 black, 0xFFFF
! white): a game whose sprite layer is palette-only shows them as two of its own colours.
! Not seen on a console yet (13/12/2026): the self-test runs it against fake VDP1 memory under qemu.
	.equ EDSR,   0x25d00010	! bit 1 CEF: END fetched in the frame being drawn. MODR (TVM in bits 2-0) is 6 further
	.equ FB,     0x25c80000 + (16 * 512 + 48) * 2	! box at x 48, y 16 of a 512-pixel-wide buffer
	.equ ROWS,   20
	.ifndef THROUGH
	.equ THROUGH, 0x20000000	! what the MCU writes is read past the CPU's cache, like the agent's control block
	.endif

	.section .text
	.global popup, state, bitmap
popup:				! may use r0-r3 (the agent's contract), keeps everything else
	mov.l	.state, r1
	mov.l	@r1, r0		! painting already, below this interrupt
	tst	r0, r0
	bf	9f
	mov.l	.edsr, r2
	mov.w	@r2, r0
	tst	#2, r0
	bf	1f
	mov	#0, r0		! a new frame is being drawn: paint it when it ends
	rts
	mov.l	r0, @(4, r1)
1:	mov.l	@(4, r1), r0
	tst	r0, r0
	bf	9f
	mov	#1, r0
	mov.l	r0, @r1
	mov.l	r0, @(4, r1)
	mov.w	@(6, r2), r0
	tst	#7, r0
	bf	8f
	mov.l	r4, @-r15
	mov.l	r5, @-r15
	mov.l	r6, @-r15
	mov.l	r7, @-r15
	mov.l	r8, @-r15
	mov.l	r9, @-r15
	mov.l	.bitmap, r4
	mov.l	.fb, r5
	mov	#ROWS, r6
	mov.l	.colours, r8
	mov.w	.skip, r9
2:	mov	#7, r7
3:	mov.l	@r4+, r0	! 32 pixels, leftmost in the top bit
	mov	#32, r3
4:	shll	r0
	subc	r2, r2		! r2 = -bit
	or	r8, r2		! low word: 0xFFFF lit, 0x8000 not
	mov.w	r2, @r5
	dt	r3
	bf/s	4b
	add	#2, r5
	dt	r7
	bf	3b
	dt	r6
	bf/s	2b
	add	r9, r5
	mov.l	@r15+, r9
	mov.l	@r15+, r8
	mov.l	@r15+, r7
	mov.l	@r15+, r6
	mov.l	@r15+, r5
	mov.l	@r15+, r4
8:	mov	#0, r0
	mov.l	r0, @r1
9:	rts
	nop

	.balign 4
.state:		.long state + THROUGH
.bitmap:	.long bitmap + THROUGH
.edsr:		.long EDSR
.fb:		.long FB
.colours:	.long 0xffff8000
.skip:		.word (512 - 224) * 2

	.org 0x1f8
state:	.long 0, 0		! painting now; this frame painted
bitmap:	.space 20 * 28
