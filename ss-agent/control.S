! Remote control of the Saturn, for the Link (firmware/src/saturn.cpp), in two pieces at 0x02F20000:
!
! reset (+0x000): run through the agent's hook (ctl HOOK) inside the game's interrupt, it asks the SMPC for
!   SYSRES, the reset button's own reset, and waits for it. Needs a game that still takes interrupts: one that
!   froze with them off cannot be reached from the cartridge at all.
!
! vpad (+0x040): the SAROO menu's controller, with buttons from the Link added. ssfirm v0.9's conio_getc calls
!   pad_read (0x020010E2) through the literal at 0x0200301C; the Link points that literal here. vpad calls the
!   real pad_read and ORs in the word at +0x100 (the menu's button bits: PAD_A 0x0400, PAD_DOWN 0x2000...) on
!   the calls that return a reading, and counts its calls at +0x104 so the Link can tell the menu is running.
!   The Saturn caches the literal while the menu runs: the patch takes hold at the next reset. Bit 31 of the
!   word asks for a reset from the menu (the same SYSRES).
!
! poke (+0x080): run through the agent's hook in a game, like reset. Each call it copies the long at peek_at to
!   peek_val, and while poke_left counts down it writes the byte poke_value at poke_at: a button held in the
!   game's own controller variable (the game reads the pad in its interrupt, the hook runs right after it).
!
! plong (+0x0B0): run through the agent's hook like poke: writes the long plong_val at plong_at once, from the
!   SH-2 itself (its cache sees the change) and in one go. For a game's literal, such as the one below.
!
! gpad (+0x0C8): a game's controller, with the Link's buttons in it. Daytona USA reads its pad by calling SGL's
!   getter (0x06039808) through a literal (0x06005224); plong points that literal here. gpad calls the getter
!   (its address in gpad_real), then clears in the reading it returns (active low) the bits set in `buttons`:
!   the same bits as the menu's (both are the SMPC's own: START 0x0800, A 0x0400, DOWN 0x2000...).
!
! pad2 (+0x140): run through the agent's hook like poke, every call while it is the hook: a second player from
!   the network. Writes the halfword p2_val (active low, the SMPC's bits) at p2_at, the game's own word for its
!   player 2, found by the Link (firmware/src/pad2.cpp). With p2_push_at set it also writes there the buttons
!   just pressed since the last call (push, active low too: what SGL keeps beside the reading).
	.equ SF,     0x20100063
	.equ COMREG, 0x2010001f
	.equ SYSRES, 0x0d
	.equ PAD_READ, 0x020010e2
	.ifndef THROUGH
	.equ THROUGH, 0x20000000
	.endif

	.section .text
	.global reset, vpad, poke, plong, gpad, gpad_real, plong_at, plong_val, buttons, calls, poke_at, poke_value, poke_left, peek_at, peek_val
	.global pad2, p2_at, p2_val, p2_push_at, p2_old
reset:				! r0-r3 only (the agent's hook contract); never returns
	mov	#0, r0		! both ways in are taken back first, or the Saturn would come back to another reset
	mov.l	.hook_on, r1
	mov.l	r0, @r1
	mov.l	r0, @(8, r1)	! and the agent's RUNNING: we run inside its deferred work, which never ends now
	mov.l	.buttons0, r1
	mov.l	r0, @r1
	mov.l	.sf, r1
1:	mov.b	@r1, r0		! SMPC busy with the game's own command: wait for it
	tst	#1, r0
	bf	1b
	mov	#1, r0
	mov.b	r0, @r1
	mov.l	.comreg, r1
	mov	#SYSRES, r0
	mov.b	r0, @r1
2:	bra	2b
	nop
	.balign 4
.sf:		.long SF
.comreg:	.long COMREG
.hook_on:	.long 0x02f00430 + THROUGH	! the agent's ctl HOOK_ON
.buttons0:	.long buttons + THROUGH

	.org 0x40
vpad:				! a C function to its caller: r0-r7 free, pr kept
	sts.l	pr, @-r15
	mov.l	.pad_read, r0
	jsr	@r0
	nop
	mov.l	.calls, r1
	mov.l	@r1, r2
	add	#1, r2
	mov.l	r2, @r1
	cmp/eq	#-1, r0		! -1: no reading this call
	bt	1f
	mov.l	.buttons, r1
	mov.l	@r1, r1
	cmp/pz	r1		! bit 31: reset, from the menu
	bf	reset
	or	r1, r0
1:	lds.l	@r15+, pr
	rts
	nop
	.balign 4
.pad_read:	.long PAD_READ
.calls:		.long calls + THROUGH
.buttons:	.long buttons + THROUGH

	.org 0x80
poke:				! r0-r3 only
	mov.l	.pk, r1
	mov.l	@(12, r1), r2
	mov.l	@r2, r0
	mov.l	r0, @(16, r1)
	mov.l	@(8, r1), r0
	tst	r0, r0
	bt	9f
	add	#-1, r0
	mov.l	r0, @(8, r1)
	mov.l	@r1, r2
	mov.l	@(4, r1), r0
	mov.b	r0, @r2
9:	rts
	nop
	.balign 4
.pk:		.long poke_at + THROUGH

	.org 0xb0
plong:				! r0-r3 only
	mov.l	.pl, r1
	mov.l	@r1, r2
	tst	r2, r2
	bt	9f
	mov.l	@(4, r1), r0
	mov.l	r0, @r2
	mov	#0, r0
	mov.l	r0, @r1
9:	rts
	nop
	.balign 4
.pl:		.long plong_at + THROUGH

gpad:				! a C function to its caller: r4 = where the getter puts the reading's address
	sts.l	pr, @-r15
	mov.l	.gbut, r0
	mov.l	@(gpad_real - buttons, r0), r0
	jsr	@r0
	mov.l	r4, @-r15
	mov.l	@r15+, r4
	lds.l	@r15+, pr
	mov.l	@r4, r1		! the reading's address. The getter's r0 tells nothing (0 after a good reading too:
	mov	r1, r0		! 14/12/2026, Daytona never saw START), and a call with no new reading leaves the
	tst	#1, r0		! caller's word as it was: only a halfword's address in work RAM-H is used
	bf	9f
	shlr16	r0
	shlr8	r0
	cmp/eq	#6, r0
	bf	9f
	mov.l	.gbut, r2
	mov.l	@r2, r2
	not	r2, r2		! the reading: data at +0 and, at +8, push (just pressed: one frame), active low.
	mov.w	@r1, r3		! Daytona's title goes by push alone (START held in data did nothing there).
	and	r2, r3		! ponytail: push stays down while the Link holds a button, so a menu may take a
	mov.w	r3, @r1		! held press more than once; an edge if that bites
	mov.w	@(8, r1), r0
	and	r2, r0
	mov.w	r0, @(8, r1)
9:	rts
	nop
	.balign 4
.gbut:		.long buttons + THROUGH

	.org 0x100
buttons:	.long 0
calls:		.long 0
poke_at:	.long 0
poke_value:	.long 0
poke_left:	.long 0
peek_at:	.long 0
peek_val:	.long 0
gpad_real:	.long 0
plong_at:	.long 0
plong_val:	.long 0
p2_at:		.long 0
p2_val:		.long 0
p2_push_at:	.long 0
p2_old:		.long 0xffff

	.org 0x140
pad2:				! r0-r3 only
	mov.l	.p2, r1
	mov.l	@r1, r2
	tst	r2, r2
	bt	9f
	mov.l	@(4, r1), r0
	mov.w	r0, @r2
	mov.l	@(8, r1), r2
	tst	r2, r2
	bt	9f
	mov.l	@(12, r1), r3	! the last value: push = now down and up before = ~(~now & old) = now | ~old
	mov.l	r0, @(12, r1)
	not	r3, r3
	or	r3, r0
	mov.w	r0, @r2
9:	rts
	nop
	.balign 4
.p2:		.long p2_at + THROUGH
