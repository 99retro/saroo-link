! The pop-up painter. The agent calls it on every interrupt it sees while the MCU side asks (ctl HOOK_ON).
! Two jobs:
!  1. On every entry, a VDP2 window over the box makes the background layers (NBG0-3, RBG0) transparent inside
!     it, so the sprite layer shows there whatever priority the game gave its HUD. While `closing` is set it
!     writes the window controls back to 0 instead, and paints nothing: the Link sets it for a few frames
!     before it turns the hook off.
!  2. Once per frame, right after VDP1 has drawn the game's own list (EDSR.CEF), it paints the box straight into
!     that frame buffer: navy with a gold frame, a 32 x 32 badge in 16 colours, and 192 x 34 pixels of text in
!     one colour per row.
! Lives at Saturn 0x02F10000 (MCU 0x61F10000), free cartridge SDRAM beside the agent. The Link writes the code
! and the data below with the hook off, then turns the hook on.
!
! Measured on the console (13/12/2026, Daytona USA): a 32-bit write into the frame buffer costs ~0.25 us, a
! 16-bit one ~2 us (the first painter, 4480 word writes, took 9 ms a frame); a 32-bit read of cartridge
! SDRAM ~4.6 us. So every write here is 32 bits (two pixels) and the cartridge is read as little as possible:
! 362 longs and 4800 writes a frame, about 3 ms. A copy loop of 2240 cartridge longs plus as many writes ran
! past a whole frame inside the interrupt and froze the game: keep the reads few.
! The agent calls it after the interrupt, in the code the interrupt stopped (agent.S, deferred): a paint done
! inside the SMPC interrupt froze Daytona USA (13/12/2026).
! ponytail: only the plain 16-bit frame buffer (TVM 0) and normal resolution; other modes get neither box nor
! window. The window controls cannot be read back (VDP2 registers are write-only), so closing writes 0: a game
! that set its own windows once and never again loses them; one that rewrites them every frame does not.
	.equ EDSR,   0x25d00010	! bit 1 CEF: END fetched in the frame being drawn. MODR (TVM in bits 2-0) is 6 further
	.equ WIN,    0x25f800c0	! VDP2 WPSX0, WPSY0, WPEX0, WPEY0; WCTLA..C at +0x10..+0x14
	.equ X, 40		! box: 240 x 40 at (40, 12), centred on a 320-wide screen, near the top
	.equ Y, 12
	.equ W, 240
	.equ H, 40
	.equ FB,     0x25c80000 + (Y * 512 + X) * 2	! a 512-pixel-wide buffer
	.ifndef THROUGH
	.equ THROUGH, 0x20000000	! what the MCU writes is read past the CPU's cache, like the agent's control block
	.endif

	.macro pair		! the top byte of r3: two pixels through the palette at r15; r3 <<= 8
	mov	r3, r0
	shlr16	r0
	shlr8	r0
	mov	r0, r2
	shlr2	r0
	shlr2	r0
	add	r0, r0
	mov.w	@(r0, r15), r0
	shll16	r0
	mov	r0, r1
	mov	r2, r0
	and	#15, r0
	add	r0, r0
	mov.w	@(r0, r15), r0
	extu.w	r0, r0
	or	r1, r0
	mov.l	r0, @r5
	add	#4, r5
	shll8	r3
	.endm

	.section .text
	.global popup, closing, state, data, stats
popup:				! may use r0-r3 (the agent's contract), keeps everything else
	mov.l	.stats, r1	! diagnosis: calls, and the last EDSR (high half) and MODR seen
	mov.l	@r1, r0
	add	#1, r0
	mov.l	r0, @r1
	and	#63, r0		! every 64th call (and the first), walk VDP1's command list, while probes are asked
	cmp/eq	#1, r0		! for (stats +12, set through the bridge): one walks ~1600 commands and holds the game
	bf	0f		! up for a good part of a second
	mov.l	@(12, r1), r0
	tst	r0, r0
	bt	0f
	sts.l	pr, @-r15
	bsr	probe
	nop
	lds.l	@r15+, pr
	mov.l	.stats, r1
0:	mov.l	.edsr, r2
	mov.w	@(6, r2), r0
	extu.w	r0, r3
	mov.w	@r2, r0
	shll16	r0
	or	r3, r0
	mov.l	r0, @(4, r1)
	mov.w	@(6, r2), r0	! MODR
	tst	#7, r0
	bf	9f
	mov.l	.closing, r1
	mov.l	.win, r3
	mov.l	@r1, r0
	tst	r0, r0
	bt	1f
	mov	#0, r0		! closing: the layers come back, nothing is painted
	mov.w	r0, @(16, r3)
	mov.w	r0, @(18, r3)
	rts
	mov.w	r0, @(20, r3)
1:	mov	#X * 2, r0	! normal resolution: x in bits 9-1
	mov.w	r0, @(0, r3)
	mov	#Y, r0
	mov.w	r0, @(2, r3)
	mov.w	.wex, r0
	mov.w	r0, @(4, r3)
	mov	#Y + H - 1, r0
	mov.w	r0, @(6, r3)
	mov.w	.wctl, r0	! W0 enabled, inside transparent: NBG0/1, NBG2/3
	mov.w	r0, @(16, r3)
	mov.w	r0, @(18, r3)
	mov	#2, r0		! RBG0; the sprite layer (high byte) untouched
	mov.w	r0, @(20, r3)

	mov.l	@(8, r1), r0	! painting already, below this interrupt
	tst	r0, r0
	bf	9f
	mov.w	@r2, r0
	tst	#2, r0
	bf	2f
	mov	#0, r0		! a new frame is being drawn: paint it when it ends
	mov.l	r0, @(12, r1)
	mov.l	.mode, r3	! Some games (Daytona USA's race) are never caught with their frame done: these calls
	mov.l	@(4, r3), r0	! come right after a blank, when VDP1 has started the next one. Several frames with
	add	#1, r0		! no end seen, the box goes in as soon as a frame starts (COPR, the command VDP1 is
	mov.l	r0, @(4, r3)	! on, went back), and the game draws over it only where it draws: near the top of
	mov.w	@(4, r2), r0	! the screen that is mostly sky, from VDP2, behind it.
	extu.w	r0, r0
	mov.l	@(8, r3), r2	! diagnosis: the last 32 COPRs seen, at stats +176 (index at +172)
	add	#1, r2
	mov.l	r2, @(8, r3)
	shll	r2
	mov	#62, r1
	and	r1, r2
	add	#12, r2
	add	r3, r2
	mov.w	r0, @r2
	mov.l	.closing, r1
	mov.l	@r3, r2
	mov.l	r0, @r3
	cmp/hs	r2, r0
	bt	9f
	mov.l	@(4, r3), r0
	mov	#16, r2
	cmp/hs	r2, r0
	bf	9f
	bra	3f
	nop
2:	mov.l	.mode, r3
	mov	#0, r0
	mov.l	r0, @(4, r3)	! an end seen: paint at the end
	mov.l	@(12, r1), r0
	tst	r0, r0
	bf	9f
3:	mov	#1, r0
	mov.l	r0, @(8, r1)	! painting
	bra	paint
	mov.l	r0, @(12, r1)	! this frame painted
9:	rts
	nop

	.balign 4
.edsr:		.long EDSR
.win:		.long WIN
.closing:	.long closing + THROUGH
.wex:		.word (X + W - 1) * 2
.wctl:		.word 0x0202
	.balign 4
.mode:		.long stats + 164 + THROUGH

paint:				! the registers kept in the cartridge, not on the game's stack: Daytona USA froze with
	mov.l	.saved, r1	! them there (13/12/2026), it has little room under its stack. Only the palette goes on it.
	add	#48, r1
	mov.l	r4, @-r1
	mov.l	r5, @-r1
	mov.l	r6, @-r1
	mov.l	r7, @-r1
	mov.l	r8, @-r1
	mov.l	r9, @-r1
	mov.l	r10, @-r1
	mov.l	r11, @-r1
	mov.l	r12, @-r1
	mov.l	r13, @-r1
	mov.l	r14, @-r1
	sts.l	pr, @-r1
	mov.l	.stats, r1
	mov.l	r15, @(32, r1)	! the game's stack, for the record
	add	#-32, r15	! the badge's palette, copied where reading it costs nothing
	mov.l	.dat, r10	! data: +0 navy, gold
	mov	r10, r2
	add	#0x48, r2	! +0x48 palette
	mov	r15, r3
	mov	#8, r7
3:	mov.l	@r2+, r0
	mov.l	r0, @r3
	dt	r7
	bf/s	3b
	add	#4, r3
	mov.l	@r10+, r0	! navy << 16 | gold; r10 = +4, the colour of each text row
	extu.w	r0, r12		! r12 = navy, gold
	shlr16	r0
	mov	r0, r8
	shll16	r8
	or	r8, r12
	or	r0, r8		! r8 = navy, navy
	mov	r8, r9
	xor	r12, r9
	shll16	r9
	xor	r8, r9		! r9 = gold, navy
	mov	r10, r11
	add	#0x64, r11	! +0x68 badge, 32 rows of 16 bytes
	mov.w	.txt, r4
	add	r10, r4		! +0x268 text, 34 rows of 24 bytes
	mov.l	.fb, r5
	mov	#0, r6

row:	mov	r6, r0
	cmp/eq	#0, r0
	bt	0f
	cmp/eq	#H - 1, r0
	bf	1f
0:	bra	edge
	nop
1:
	mov.l	r9, @r5		! frame, navy
	add	#4, r5
	mov.l	r8, @r5
	add	#4, r5
	add	#-4, r0		! badge on rows 4..35, x 4..35
	mov	#32, r3
	cmp/hs	r3, r0
	bt	nobadge
	mov	#4, r7
5:	mov.l	@r11+, r3	! 8 pixels, 4 bits each, leftmost on top
	pair
	pair
	pair
	pair
	dt	r7
	bf	5b
	bra	6f
	nop
nobadge:
	mov	r8, r0
	bsr	fill
	mov	#16, r7
6:	mov	r8, r0
	bsr	fill
	mov	#2, r7
	mov	r6, r0		! text on rows 3..36, x 40..231
	add	#-3, r0
	mov	#34, r3
	cmp/hs	r3, r0
	bt	notext
	mov.w	@r10+, r0	! this row's colour
	extu.w	r0, r0
	extu.w	r8, r2
	xor	r2, r0
	mov	r0, r13		! r13 = colour ^ navy
	mov	r0, r14
	shll16	r14		! and in the high half
	mov	#6, r7
7:	mov.l	@r4+, r3	! 32 pixels, leftmost in the top bit
	mov	#16, r1
8:	shll	r3
	subc	r0, r0
	and	r14, r0
	shll	r3
	subc	r2, r2
	and	r13, r2
	or	r2, r0
	xor	r8, r0
	mov.l	r0, @r5
	dt	r1
	bf/s	8b
	add	#4, r5
	dt	r7
	bf	7b
	bra	4f
	nop
notext:	mov	r8, r0
	bsr	fill
	mov	#96, r7
4:	mov	r8, r0
	bsr	fill
	mov	#3, r7
	mov	r9, r0		! navy, frame
	swap.w	r0, r0
	mov.l	r0, @r5
	bra	next
	add	#4, r5
edge:	mov	r9, r0		! gold, gold
	extu.w	r12, r2
	shlr16	r0
	shll16	r0
	or	r2, r0
	bsr	fill
	mov	#120, r7
next:	mov.w	.skip, r0
	add	r0, r5
	add	#1, r6
	mov	r6, r0
	cmp/eq	#H, r0
	bt	0f
	bra	row
	nop
0:

	add	#32, r15
	mov.l	.stats, r2	! one more paint done
	mov.l	@(8, r2), r0
	add	#1, r0
	mov.l	r0, @(8, r2)
	mov.l	.saved, r1
	lds.l	@r1+, pr
	mov.l	@r1+, r14
	mov.l	@r1+, r13
	mov.l	@r1+, r12
	mov.l	@r1+, r11
	mov.l	@r1+, r10
	mov.l	@r1+, r9
	mov.l	@r1+, r8
	mov.l	@r1+, r7
	mov.l	@r1+, r6
	mov.l	@r1+, r5
	mov.l	@r1+, r4
	mov.l	.closing2, r1
	mov	#0, r0
	rts
	mov.l	r0, @(8, r1)	! painting done

fill:				! r7 longs of r0 at r5
	mov.l	r0, @r5
	dt	r7
	bf/s	fill
	add	#4, r5
	rts
	nop



	.balign 4
.dat:		.long data + THROUGH
.fb:		.long FB
.closing2:	.long closing + THROUGH
.saved:		.long saved + THROUGH
.txt:		.word 0x264	! +0x268, from r10 = +4
.skip:		.word (512 - W) * 2
	.balign 4
.stats:		.long stats + THROUGH

probe:				! read only: VDP1's command list as the game left it, to find where a box of ours could
	mov.l	.stats3, r1	! hang off it. stats +12 probes still asked for, +16 the END's offset (-1: none in LIM commands), +20
	mov.l	r15, @(32, r1)	! commands walked, +24 the highest command offset, +28 the highest end of a drawn
	mov.l	r4, @-r15	! sprite's texture, +32 the game's stack at the last probe, +36 one byte for each 4 KB
	mov.l	r5, @-r15	! of VRAM, set where the list, a texture, a colour table or a Gouraud table lies (all
	mov.l	r6, @-r15	! but the probes kept over probes). Nothing on the game's stack beyond the registers:
	mov.l	r7, @-r15	! a 128-byte map there froze Daytona USA at once (13/12/2026).
	mov.l	r8, @-r15
	mov.l	r9, @-r15
	mov.l	r10, @-r15
	mov.l	r11, @-r15
	sts.l	pr, @-r15
	mov	#1, r11
	mov	r1, r10
	add	#36, r10	! the map
	mov.l	@(24, r1), r5
	mov.l	@(28, r1), r6
	mov.l	.vram, r2
	mov	#0, r3		! the command's offset
	mov	#0, r4		! where a return goes
	mov	#0, r7
1:	add	#1, r7
	mov.w	.lim, r0
	cmp/hi	r0, r7
	bt	8f
	cmp/hi	r5, r3
	bf	2f
	mov	r3, r5
2:	mov	r2, r1
	add	r3, r1
	mov.w	@r1, r0		! CMDCTRL
	cmp/pz	r0
	bf	7f		! END
	tst	#8, r0		! clipping and local coordinates draw nothing
	bf	3f
	swap.b	r0, r0
	tst	#0x40, r0	! skipped
	bf	3f
	mov.w	@(4, r1), r0	! CMDPMOD
	tst	#4, r0
	bt	4f
	mov.w	@(28, r1), r0	! Gouraud table: CMDGRDA / 8, 8 bytes
	extu.w	r0, r8
	shll2	r8
	shll	r8
	mov	r8, r9
	bsr	mark
	add	#8, r9
4:	mov.w	@r1, r0
	tst	#12, r0		! sprites (0-3) from here: their colour table and texture
	bf	3f
	mov.w	@(4, r1), r0
	shlr2	r0
	shlr	r0
	and	#7, r0
	cmp/eq	#1, r0
	bf	5f
	mov.w	@(6, r1), r0	! colour mode 1: CMDCOLR / 8 is a 32-byte table
	extu.w	r0, r8
	shll2	r8
	shll	r8
	mov	r8, r9
	bsr	mark
	add	#32, r9
5:	mov.w	@(10, r1), r0	! CMDSIZE: width / 8 in bits 13-8, height below
	extu.b	r0, r9
	shlr8	r0
	and	#0x3f, r0
	mov	#0, r8
	tst	r0, r0
	bt	6f
9:	dt	r0		! no mulu: the game's MACL is live under us
	bf/s	9b
	add	r9, r8
	shll2	r8		! bytes at 4 bits a pixel
	mov.w	@(4, r1), r0	! colour mode, bits 5-3
	shlr2	r0
	shlr	r0
	and	#7, r0
	cmp/eq	#5, r0
	bf	10f
	shll	r8		! 16 bits
10:	tst	#6, r0
	bt	6f
	shll	r8		! 8 bits and up
6:	mov.w	@(8, r1), r0	! CMDSRCA / 8
	extu.w	r0, r0
	shll2	r0
	shll	r0
	mov	r8, r9
	add	r0, r9
	mov	r0, r8
	cmp/hi	r6, r9
	bf	11f
	mov	r9, r6
11:	bsr	mark
	nop
3:	mov.w	@r1, r0		! jump mode, bits 13-12: next, assign, call, return
	shlr8	r0
	shlr2	r0
	shlr2	r0
	and	#3, r0
	tst	r0, r0
	bf	9f
	bra	1b
	add	#32, r3
9:	cmp/eq	#3, r0
	bf	10f
	bra	1b
	mov	r4, r3
10:	cmp/eq	#2, r0
	bf	11f
	mov	r3, r4
	add	#32, r4
11:	mov.w	@(2, r1), r0	! CMDLINK / 8
	extu.w	r0, r3
	shll2	r3
	bra	1b
	shll	r3
8:	mov	#-1, r3
	bra	12f
	nop
7:	mov	#0, r8		! the list itself, END included
	mov	r3, r9
	bsr	mark
	add	#32, r9
12:	mov.l	.stats3, r1
	mov.l	@(12, r1), r0
	add	#-1, r0
	mov.l	r0, @(12, r1)
	mov.l	r3, @(16, r1)
	mov.l	r7, @(20, r1)
	mov.l	r5, @(24, r1)
	mov.l	r6, @(28, r1)
	lds.l	@r15+, pr
	mov.l	@r15+, r11
	mov.l	@r15+, r10
	mov.l	@r15+, r9
	mov.l	@r15+, r8
	mov.l	@r15+, r7
	mov.l	@r15+, r6
	mov.l	@r15+, r5
	rts
	mov.l	@r15+, r4

mark:				! the 4 KB pages of [r8, r9) in the map at r10 (r11 = 1); uses r0, r8, r9
	add	#-1, r9
	shlr8	r9
	shlr2	r9
	shlr2	r9
	shlr8	r8
	shlr2	r8
	shlr2	r8
1:	mov	r8, r0
	and	#127, r0	! VRAM is 512 KB
	mov.b	r11, @(r0, r10)
	cmp/hs	r9, r8
	bf/s	1b
	add	#1, r8
	rts
	nop

	.balign 4
.stats3:	.long stats + THROUGH
.vram:		.long 0x25c00000
.lim:		.word 2048


	.org 0x400
closing:	.long 0, 0	! set by the Link before it turns the hook off
state:		.long 0, 0	! painting now; this frame painted
data:		.space 0x598
stats:		.space 240	! ... +164 the last COPR seen, +168 calls since a frame's end was seen, +172 diagnosis
saved:		.space 48	! hook calls; the last EDSR << 16 | MODR; paints done; the probe's (diagnosis, read through the bridge)	! +0 navy, gold; +4 34 row colours; +0x48 16 palette colours; +0x68 badge 32 x 32 x 4 bits; +0x268 text 192 x 34 x 1 bit
