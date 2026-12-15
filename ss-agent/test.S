! Self-test: runs the real agent machine code under qemu-sh4eb (Linux user mode) with fake stock routines
! at the stock addresses. Exit status 0 = pass, otherwise the number of the failed check.
	.equ REQ, 4
	.equ DONE, 8
	.equ BUSY, 12
	.equ OLD, 16
	.equ LAUNCHES, 20
	.equ COPIES, 24
	.equ ENABLED, 28
	.equ BIOS_SET, 32
	.equ GAME40, 36
	.equ GAME41, 40
	.equ RUNNING, 56

	.macro irq sr=0			! an interrupt the BIOS dispatches: its frame, then ssfirm's RUN_CHEAT (fake, below)
	mov.l	9f, r0
	mov	#\sr, r1
	mov.l	r1, @-r15	! SR
	mov.l	r0, @-r15	! PC: right after this macro
	add	#-28, r15	! the dispatcher's saves
	mov.l	7f, r0
	jmp	@r0
	nop
	.balign 4
9:	.long	8f
7:	.long	0x020065b8
8:
	.endm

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
	.macro li val, reg		! reg = val, with the literal right here
	mov.l	9f, \reg
	bra	8f
	nop
	.balign 4
9:	.long	\val
8:
	.endm
	.macro callp p			! call through a pointer in memory, as games call the BIOS
	mov.l	9f, r0
	mov.l	@r0, r0
	jsr	@r0
	nop
	bra	8f
	nop
	.balign 4
9:	.long	\p
8:
	.endm
	.macro put addr, val		! *(u32*)addr = val
	mov.l	9f, r1
	mov.l	7f, r0
	bra	8f
	mov.l	r0, @r1
	.balign 4
9:	.long	\addr
7:	.long	\val
8:
	.endm
	.macro expect n, addr, val	! exit(n) unless *(u32*)addr == val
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
	put	cheat_addres, agent
	put	list, ram
	put	list+4, 5
	put	list+8, ram+100
	put	list+12, 3
	put	list+16, 0
	put	list+20, 0
	put	ctl+REQ, 1
	irq	1			! main code stopped with T set: deferred hands it back set
	movt	r5
	mov	#1, r0
	cmp/eq	r0, r5
	bt	1f
	mov	#57, r4
	mov	#1, r3
	trapa	#0x11
1:	expect	1, ctl+DONE, 1
	expect	2, ctl+BUSY, 0
	expect	3, ctl+COPIES, 1
	expect	4, snap, 0x11223344
	expect	5, snap+4, 0x55aabbcc
	irq				! nothing asked: no copy
	expect	6, ctl+COPIES, 1
	put	ctl+REQ, 2		! asked, but work is already on its way out: nothing more
	put	ctl+44, 1000
	put	pend, 1			! (a deferral made one call ago, still on its way)
	put	pend+8, 1000
	irq
	expect	7, ctl+DONE, 1
	put	pend+8, 500		! one gone for 500 calls keeps its place, but no longer holds the work back
	irq				! (T clear: deferred hands it back clear)
	movt	r5
	tst	r5, r5
	bt	1f
	mov	#58, r4
	mov	#1, r3
	trapa	#0x11
1:
	expect	8, ctl+DONE, 2
	expect	9, ctl+COPIES, 2
	expect	56, pend, 1
	put	pend, 0
	put	ctl+44, 4		! the count as before test 7 moved it

	put	cheat_addres, 0		! no host on the cable: the stock call and nothing else
	li	0x06002040, r4
	call	launch
	expect	19, seen_id, 0x06002040
	expect	20, cheat_addres, 0
	expect	21, patched, 0
	expect	22, ctl+LAUNCHES, 0
	expect	23, bios_setuint, fake_setuint

	put	ctl+ENABLED, 1		! game without a stock handler
	put	ctl+RUNNING, 1		! left over from a game that froze, through a RESET
	put	ctl+48, 1
	put	ctl+60, 1		! cheats left on by the last game
	put	pend+84, 1
	li	0x06002020, r4
	call	launch
	expect	72, ctl+60, 0
	expect	61, ctl+RUNNING, 0
	expect	62, ctl+48, 0
	expect	63, pend+84, 0
	expect	10, seen_id, 0x06002020
	expect	11, cheat_addres, agent
	expect	12, patched, 1
	expect	13, ctl+LAUNCHES, 1
	expect	14, ctl+OLD, 0

	put	fake_handler, old_handler	! game whose stock patch installs its own handler
	li	0x06002020, r4
	call	launch
	expect	15, cheat_addres, agent_chain
	expect	16, ctl+OLD, old_handler
	put	ctl+REQ, 3
	irq				! cheat_addres is agent_chain now
	expect	17, old_calls, 1
	expect	18, ctl+DONE, 3

	expect	24, bios_setuint, setuint	! launched twice: wrapped once, the BIOS routine still remembered
	expect	25, ctl+BIOS_SET, fake_setuint
	mov	#0x42, r4		! another vector: passed through untouched
	li	game_handler, r5
	callp	bios_setuint
	expect	26, set_vector, 0x42
	expect	27, set_handler, game_handler
	mov	#0x40, r4		! handler 0 (back to the BIOS default): passed through
	mov	#0, r5
	callp	bios_setuint
	expect	28, set_handler, 0
	mov	#0x41, r4		! VBlank out: the vector gets our trampoline, the game's handler is kept
	li	game_handler, r5
	callp	bios_setuint
	expect	29, set_handler, tramp41
	expect	30, ctl+GAME41, game_handler
	mov	#0x40, r4
	li	game_handler, r5
	callp	bios_setuint
	expect	31, set_handler, tramp40
	expect	32, ctl+GAME40, game_handler
	put	ctl+GAME41, 0		! so only the right slot can lead to the game's handler

	put	ctl+52, hook		! with the MCU side's hook on: it runs once per entry, and whatever it does to
	put	ctl+48, 1		! r0-r3 the game's handler still sees its own values
	put	ctl+REQ, 4		! an "interrupt" on vector 0x40: the agent answers, then the game's handler
	mov.l	3f, r0			! runs with every register and the stack exactly as they were
	mov	#0, r1
	mov.l	r1, @-r15		! the interrupt's frame: SR, PC
	bra	4f
	mov.l	r0, @-r15
	.balign 4
3:	.long	5f
4:	li	sp_before, r8
	mov.l	r15, @r8
	li	set_handler, r8
	mov.l	@r8, r8
	mov	#0x70, r0
	mov	#1, r1
	mov	#2, r2
	mov	#3, r3
	mov	#4, r4
	mov	#5, r5
	mov	#6, r6
	mov	#7, r7
	jmp	@r8
	nop
	.balign 4
5:	expect	33, ctl+DONE, 4
	expect	34, saw+36, 1
	expect	35, saw, 0x70
	expect	36, saw+4, 1
	expect	37, saw+8, 2
	expect	38, saw+12, 3
	expect	39, saw+16, 4
	expect	40, saw+20, 5
	expect	41, saw+24, 6
	expect	42, saw+28, 7
	expect	44, ctl+44, 6		! every entry counted
	li	sp_before, r1
	li	saw+32, r2
	mov.l	@r1, r1
	mov.l	@r2, r2
	cmp/eq	r1, r2
	bt	1f
	mov	#43, r4
	mov	#1, r3
	trapa	#0x11
1:
	expect	45, hook_calls, 1
	put	ctl+48, 0		! hook off: not called
	irq
	expect	46, hook_calls, 1
	expect	47, ctl+64, 4		! deferrals made (tests 1, 8, 17, the trampoline), entered, finished
	expect	48, ctl+68, 4
	expect	49, ctl+76, 4
	put	ctl+REQ, 5		! every place taken (old ones): no deferral
	put	pend+0, 1
	put	pend+8, 0x80000000
	put	pend+12, 1
	put	pend+20, 0x80000000
	put	pend+24, 1
	put	pend+32, 0x80000000
	put	pend+36, 1
	put	pend+44, 0x80000000
	put	pend+48, 1
	put	pend+56, 0x80000000
	put	pend+60, 1
	put	pend+68, 0x80000000
	put	pend+72, 1
	put	pend+80, 0x80000000
	put	pend+84, 1
	put	pend+92, 0x80000000
	irq
	expect	50, ctl+DONE, 4
	expect	51, ctl+64, 4
	put	pend+36, 0		! one free, the 4th: deferred finds its own place among the others
	irq
	expect	52, ctl+DONE, 5
	expect	57, pend+36, 0
	put	pend+0, 0
	put	pend+12, 0
	put	pend+24, 0
	put	pend+36, 0
	put	pend+48, 0
	put	pend+60, 0
	put	pend+72, 0
	put	pend+84, 0
	put	ctl+RUNNING, 1		! the work already runs below: this deferral only goes back
	put	ctl+REQ, 6
	irq
	expect	58, ctl+DONE, 5
	expect	59, pend, 0
	put	ctl+RUNNING, 0
	irq
	expect	60, ctl+DONE, 6
	put	ctl+REQ, 9		! work asked, but the interrupt stopped another handler (IMASK 7): not here
	irq	0x70
	expect	53, ctl+DONE, 6
	expect	54, ctl+64, 7
	irq				! the next one, over main code, does it
	expect	55, ctl+DONE, 9
	put	ctl+REQ, 10		! an old place left with this very stack (its frame never came back): taken over,
	put	ctl+44, 1000		! not left for deferred to find first and go back to its old PC
	put	pend+4, stale_pc
	put	pend+8, 1
	li	pend, r1
	mov.l	r15, @r1
	irq
	expect	64, ctl+DONE, 10
	expect	65, pend, 0
	expect	66, pend+12, 0
	put	ctl+REQ, 11		! a deferral on its way, and the next interrupt in before deferred's first
	put	pend+4, 1f		! instruction (it was waiting for the last one's rte): the place keeps the PC to go
	put	pend+8, 1001		! back to. Taken over as an old one, it held deferred's own address: deferred came
	li	pend, r1		! back to itself, found no place and stopped there (15/12/2026: Coup froze so)
	mov.l	r15, @r1
	mov.l	9f, r0
	mov	#0, r1
	mov.l	r1, @-r15	! SR
	mov.l	r0, @-r15	! PC: deferred
	add	#-28, r15
	mov.l	7f, r0
	jmp	@r0
	nop
	.balign 4
9:	.long	deferred
7:	.long	0x020065b8
1:	expect	68, ctl+DONE, 11
	expect	69, pend, 0
	put	cheats, 0x10000000+cheat_w	! the cheats: 16 bits, 8 bits, a type not known (skipped), the end
	put	cheats+4, 0xffff1234
	put	cheats+8, 0x30000002+cheat_w
	put	cheats+12, 0x56
	put	cheats+16, 0x50000003+cheat_w
	put	cheats+20, 0x77
	put	cheats+24, 0
	irq				! off: nothing written
	expect	70, cheat_w, 0
	put	ctl+60, 1
	irq
	expect	71, cheat_w, 0x12345600
	mov	#0, r4
	mov	#1, r3
	trapa	#0x11
	.balign 4

stale_pc:
	mov	#67, r4
	mov	#1, r3
	trapa	#0x11
hook:
	mov.l	1f, r1
	mov.l	@r1, r0
	add	#1, r0
	mov.l	r0, @r1
	mov	#-1, r2
	rts
	mov	#-1, r3
	.balign 4
1:	.long	hook_calls

game_handler:			! what a game's VBlank handler sees on entry
	mov.l	1f, r9
	mov.l	r0, @r9
	mov.l	r1, @(4, r9)
	mov.l	r2, @(8, r9)
	mov.l	r3, @(12, r9)
	mov.l	r4, @(16, r9)
	mov.l	r5, @(20, r9)
	mov.l	r6, @(24, r9)
	mov.l	r7, @(28, r9)
	mov.l	r15, @(32, r9)
	mov.l	@(36, r9), r0
	add	#1, r0
	mov.l	r0, @(36, r9)
	mov.l	@r15+, r0	! its rte, emulated: to the PC on the stack
	jmp	@r0
	add	#4, r15
	.balign 4
1:	.long	saw

fake_setuint:			! the BIOS routine: remembers what it was asked to install
	mov.l	1f, r1
	mov.l	r4, @r1
	mov.l	2f, r1
	rts
	mov.l	r5, @r1
	.balign 4
1:	.long	set_vector
2:	.long	set_handler

old_handler:
	mov.l	1f, r1
	mov.l	@r1, r0
	add	#1, r0
	rts
	mov.l	r0, @r1
	.balign 4
1:	.long	old_calls

	.section .patch_game, "ax"	! fake patch_game: remembers r4, installs fake_handler like a stock game patch
	mov.l	1f, r1
	mov.l	r4, @r1
	mov.l	2f, r1
	mov.l	@r1, r0
	mov.l	3f, r1
	rts
	mov.l	r0, @r1
	.balign 4
1:	.long	seen_id
2:	.long	fake_handler
3:	.long	cheat_addres

	.section .run_cheat, "ax"	! fake RUN_CHEAT at 0x020065B8: its call to the agent returns to 0x020065C4
	sts.l	pr, @-r15
	mov.l	1f, r1
	mov.l	@r1, r1
	nop
	jsr	@r1
	nop
	lds.l	@r15+, pr
	add	#28, r15
	mov.l	@r15+, r0	! the dispatcher's rte, emulated (T from the frame's SR)
	mov.l	@r15, r1
	shlr	r1
	jmp	@r0
	add	#4, r15
	nop
	.balign 4
1:	.long	cheat_addres

	.section .cheat_patch, "ax"	! fake CHEAT_patch
	mov.l	1f, r1
	mov	#1, r0
	rts
	mov.l	r0, @r1
	.balign 4
1:	.long	patched

	.section .cheat_addres, "aw"
cheat_addres:	.long 0

	.section .bios, "aw"
bios_setuint:	.long fake_setuint

	.data
set_vector:	.long 0
set_handler:	.long 0
sp_before:	.long 0
saw:	.space 40
seen_id:	.long 0
patched:	.long 0
old_calls:	.long 0
hook_calls:	.long 0
fake_handler:	.long 0
cheat_w:	.long 0
ram:	.byte 0x11, 0x22, 0x33, 0x44, 0x55
	.space 95
	.byte 0xaa, 0xbb, 0xcc
