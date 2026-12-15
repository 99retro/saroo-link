! Saturn-side agent for the SAROO link. Position-fixed blob for the cartridge SDRAM at Saturn 0x02F00000
! (MCU 0x61F00000, inside the "8MB free space" of the FPGA memory map). Nothing on the SD card changes:
! the MCU side writes this blob into SDRAM and points one literal of the stock ssfirm (v0.9) at "launch".
!
!   launch  runs once per game start, in place of patch_game(): calls the real one, then installs the stock
!           per-interrupt hook (CHEAT_patch, BIOS dispatch at 0x0600090C) with our agent as its handler.
!   agent   runs on every BIOS-dispatched interrupt and keeps every register. When there is work (a snapshot
!           asked, REQ != DONE, or the MCU side's hook on) it does none of it there: it puts `deferred` in
!           place of the interrupted PC on the stack. The handlers run as always and their last rte lands in
!           deferred, which runs the hook, copies every range of the watch list into SNAP, answers DONE = REQ
!           and goes back with its own rte. Daytona USA froze for good with that work done in the interrupt
!           (13/12/2026): the agent runs in the SMPC interrupt, which the BIOS dispatcher runs with higher
!           levels let in; VBlank-in came in under a long copy and waited for the SMPC the copy held.
!
! The SH-2 has a cache and the MCU writes this memory behind its back. So: the literal is patched before the
! Saturn ever reads it (at power on, see fw-link), and everything the MCU changes later (the control block, the
! watch list) is read through the cache-through mirror of the same memory (address | 0x20000000), as the stock
! ssfirm does with its own buffers. Right by construction; a stale read was never actually seen on the console.
!
! Everything is big-endian, as the Saturn sees it. Stock ssfirm v0.9 addresses (sha256 of ssfirm.bin in RE.md).

	.equ PATCH_GAME,   0x020073cc
	.equ CHEAT_PATCH,  0x020065d8
	.equ CHEAT_ADDRES, 0x0201731c

	.equ REQ,      4	! control block at base+0x400 (word 0 = magic "SLAG")
	.equ DONE,     8
	.equ BUSY,     12
	.equ OLD,      16	! handler the stock game patch had installed, if any
	.equ LAUNCHES, 20
	.equ COPIES,   24
	.equ ENABLED,  28	! the MCU side: a host is on the cable. 0 = launch is exactly the stock call
	.equ BIOS_SET, 32	! the BIOS routine behind SYS_SETUINT, as it was at launch
	.equ GAME40,   36	! the game's own handlers for VBlank in (vector 0x40) and out (0x41), once it sets them
	.equ GAME41,   40
	.equ CALLS,    44	! times the agent was entered: tells the MCU side the hook is alive without a snapshot
	.equ HOOK_ON,  48	! the MCU side has something of its own to run in here (the pop-up painter, ss-popup):
	.equ HOOK,     52	! its address goes in first and HOOK_ON after
	.equ RUNNING,  56	! deferred is doing the work (the hook and the copy)
	.equ CHEATS,   60	! 1: the codes at `cheats` are written on every call (the Link clears it to change them)
	.equ DEFERS,   64	! diagnosis: deferrals made, work runs started (RUNS) and finished (ENDS)
	.equ RUNS,     68
	.equ ENDS,     76
	.equ PENDS,    8	! places in `pend`: (stack deferred starts on, the PC it replaced, CALLS when made)
	.equ SETUINT,  0x06000300	! BIOS pointer: void SYS_SETUINT(vector, handler)
	.ifndef THROUGH		! the self-test runs without the mirror (qemu user mode has no such thing)
	.equ THROUGH,  0x20000000
	.endif

	.section .text
	.global launch, agent, agent_chain, setuint, tramp40, tramp41, ctl, pend, cheats, list, snap, deferred
launch:				! r4 = product id string, passed through
	mov.l	.ctl, r3
	mov.l	.patch_game, r1
	mov.l	@(ENABLED, r3), r0
	tst	r0, r0
	bf	2f
	jmp	@r1
	nop
2:	sts.l	pr, @-r15
	mov.l	.patch_game, r1
	jsr	@r1
	nop
	mov.l	.cheat_addres, r1
	mov.l	.ctl, r3
	mov.l	@r1, r2
	mov.l	r2, @(OLD, r3)
	tst	r2, r2
	mov.l	.agent, r2
	bt	1f
	mov.l	.agent_chain, r2
1:	mov.l	r2, @r1
	mov.l	@(LAUNCHES, r3), r2
	add	#1, r2
	mov.l	r2, @(LAUNCHES, r3)
	mov	#0, r2			! a new game: nothing of the last one is still on its way. A RESET does not clear
	mov.l	r2, @(HOOK_ON, r3)	! this memory: a deferral cut off by a freeze left RUNNING set, and every one
	mov.l	r2, @(RUNNING, r3)	! after it skipped the work (13/12/2026: no copies, no reset, after a RESET)
	mov.l	r2, @(CHEATS, r3)	! the last game's cheats are not this one's: the Link puts this one's back
	mov.l	.pend, r1
	mov	#PENDS, r0
4:	mov.l	r2, @r1
	dt	r0
	bf/s	4b
	add	#12, r1
	mov.l	.setuint_ptr, r1	! from here on the game registers its VBlank handlers through us
	mov.l	@r1, r2
	mov.l	.setuint, r0
	cmp/eq	r0, r2			! second launch without a reset in between: already wrapped
	bt	3f
	mov.l	r2, @(BIOS_SET, r3)
	mov.l	r0, @r1
3:	mov.l	.cheat_patch, r1
	jsr	@r1
	nop
	lds.l	@r15+, pr
	rts
	nop

! The stock hook above only runs for interrupts the BIOS dispatches. A game that registers its own VBlank
! handler (SYS_SETUINT) may never come back there, so that registration goes through here: the handler it
! gives is kept and a trampoline goes in its place, which runs the agent and then enters the game's handler
! with every register as it was. Daytona USA registers both vectors this way (console, 12/12/2026).
! ponytail: a game that writes the vector table by hand, or moves VBR, is still out of reach; SYS_GETUINT
! shows the trampoline, not the game's handler. Wrap those when a game needs it.
setuint:			! r4 = vector, r5 = handler (0 = back to the BIOS default: passed through)
	mov.l	.ctl, r1
	tst	r5, r5
	bt	9f
	mov	r4, r0
	cmp/eq	#0x40, r0
	bt	1f
	cmp/eq	#0x41, r0
	bf	9f
	mov.l	r5, @(GAME41, r1)
	mov.l	.tramp41, r5
	bra	9f
	nop
1:	mov.l	r5, @(GAME40, r1)
	mov.l	.tramp40, r5
9:	mov.l	@(BIOS_SET, r1), r0
	jmp	@r0
	nop

tramp40:
	mov.l	r0, @-r15
	bra	1f
	mov	#GAME40, r0
tramp41:
	mov.l	r0, @-r15
	mov	#GAME41, r0
1:	sts.l	pr, @-r15
	bsr	agent			! keeps every register
	mov.l	r1, @-r15
tramp_ret:
	mov.l	.ctl, r1
	mov.l	@(r0, r1), r0		! the game's handler
	mov.l	@r15+, r1
	lds.l	@r15+, pr
	jmp	@r0			! the target is taken before the slot puts r0 back
	mov.l	@r15+, r0

agent_chain:			! same as agent, but first runs the stock game patch's own handler
	sts.l	pr, @-r15
	mov.l	.ctl, r1
	mov.l	@(OLD, r1), r0
	jsr	@r0
	nop
	lds.l	@r15+, pr
agent:				! keeps every register; the work itself is done after the interrupt (deferred)
	mov.l	r0, @-r15
	mov.l	r1, @-r15
	mov.l	r2, @-r15
	mov.l	r3, @-r15
	mov.l	.ctl, r1
	mov.l	@(CALLS, r1), r0
	add	#1, r0
	mov.l	r0, @(CALLS, r1)
	mov.l	@(CHEATS, r1), r0	! the cheats: a few writes, done right here as an Action Replay does in its
	tst	r0, r0			! interrupt. A code is (type << 28 | address, value): type 1 writes the value's
	bt	0f			! low 16 bits, 3 its low 8, any other is skipped; a code of 0 ends the list. The
	mov.l	r4, @-r15		! Link writes only even addresses for type 1 (an odd one would be an address
	mov.l	.cheats, r2		! error) and only addresses in work RAM.
1:	mov.l	@r2+, r3
	mov.l	@r2+, r4
	tst	r3, r3
	bt	3f
	mov	r3, r0
	shlr16	r0
	shlr8	r0
	shlr2	r0
	shlr2	r0			! r0: the type
	shll2	r3
	shll2	r3
	shlr2	r3
	shlr2	r3			! r3: the address
	cmp/eq	#1, r0
	bf	2f
	bra	1b
	mov.w	r4, @r3
2:	cmp/eq	#3, r0
	bf	1b
	bra	1b
	mov.b	r4, @r3
3:	mov.l	@r15+, r4
0:	mov.l	@(HOOK_ON, r1), r0	! 0 or 1: the two halves the bus carries differ in one only, so it is never read
	tst	r0, r0			! half written (an address would be)
	bf	1f
	mov.l	@(REQ, r1), r2
	mov.l	@(DONE, r1), r3
	cmp/eq	r2, r3
	bt	9f
1:	sts	pr, r0			! who called: ssfirm's RUN_CHEAT, inside the BIOS dispatcher, or a trampoline
	mov.l	.run_cheat_ret, r2
	cmp/eq	r2, r0
	bf	2f
	bra	3f
	mov	#48, r2			! interrupted PC: ours 16, RUN_CHEAT's pr 4, the dispatcher's 28
2:	mov.l	.tramp_ret, r2
	cmp/eq	r2, r0
	bf	9f			! ponytail: any other caller gets no work done (none seen)
	mov	#28, r2			! ours 16, the trampoline's r0, pr, r1
3:	add	r15, r2			! r2: the interrupted PC's place on the stack
	mov.l	@(4, r2), r0		! the interrupted SR: only main code (IMASK 0); an interrupt stopped inside
	tst	#0xf0, r0		! another one (RUN_CHEAT lets them nest) waits for the next interrupt
	bf	9f
	mov.l	r4, @-r15
	mov.l	r5, @-r15
	mov.l	r6, @-r15
	mov.l	r7, @-r15
	mov.l	.pend, r4		! the pending deferrals: one waiting less than STALE calls means work is
	mov	#PENDS, r5		! already on its way. One older (seen: a game's handler that let ~2 s go by
	mov	#0, r6			! before its rte) only keeps its place, so it still finds its way back.
	mov.l	@(CALLS, r1), r3
4:	mov.l	@r4, r0
	tst	r0, r0
	bf	5f
	tst	r6, r6			! a free place: the first one
	bf	6f
	bra	6f
	mov	r4, r6
5:	mov	r2, r7
	add	#8, r7
	cmp/eq	r0, r7			! one for this same stack: its frame is gone (ours is where it was). Kept, deferred
	bt	7f			! would find it first and go back to its old PC (14/12/2026: Daytona froze so)
	mov.l	@(8, r4), r7
	mov	r3, r0
	sub	r7, r0
	mov.w	.stale, r7
	cmp/hi	r7, r0
	bf	8f			! a fresh one: nothing more for now
6:	add	#12, r4
	dt	r5
	bf	4b
	tst	r6, r6
	bt	8f			! all places taken
	bra	0f
	nop
7:	mov.l	@r2, r0			! unless this interrupt came in before deferred's first instruction (it was waiting
	mov.l	.deferred, r7		! for the last one's rte): that deferral is still on its way, and its place holds
	cmp/eq	r0, r7			! the PC to go back to. Taken over, the place got deferred's own address: deferred
	bt	8f			! came back to itself, found no place and stopped (15/12/2026: Coup froze so)
	mov	r4, r6
0:	mov	r2, r0
	add	#8, r0
	mov.l	r0, @r6			! the stack deferred will start on: how it finds its own PC
	mov.l	@r2, r0
	mov.l	r0, @(4, r6)		! the interrupted PC
	mov.l	r3, @(8, r6)		! made at this call
	mov.l	.deferred, r0
	mov.l	r0, @r2			! the last rte of this interrupt comes back into deferred
	mov	#DEFERS, r0
	mov.l	@(r0, r1), r3
	add	#1, r3
	mov.l	r3, @(r0, r1)
8:	mov.l	@r15+, r7
	mov.l	@r15+, r6
	mov.l	@r15+, r5
	mov.l	@r15+, r4
9:	mov.l	@r15+, r3
	mov.l	@r15+, r2
	mov.l	@r15+, r1
	rts
	mov.l	@r15+, r0

deferred:			! in the code the interrupt stopped, at its level, every interrupt free to come in
	add	#-8, r15	! room for our own rte: PC, SR
	mov.l	r0, @-r15
	.ifdef FAKE_SR		! the self-test runs in user mode, where stc sr and rte trap: T only
	movt	r0
	.else
	stc	sr, r0		! the stopped code's SR, before anything here touches T (14/12/2026: it was taken
	.endif			! after the table search's cmp/dt, so the game came back with its T bit changed,
	mov.l	r0, @(8, r15)	! between a compare and its branch, and Daytona's demo froze under frequent deferrals)
	mov.l	r1, @-r15
	mov.l	r2, @-r15
	mov.l	r3, @-r15
	mov.l	r4, @-r15
	mov.l	r5, @-r15
	mov.l	r6, @-r15
	mov.l	r7, @-r15
	sts.l	pr, @-r15
	mov	r15, r3		! our place in the table: the stack we started on (r15 + 44 now)
	add	#44, r3
	mov.l	.pend, r4
	mov	#PENDS, r5
1:	mov.l	@r4, r0
	cmp/eq	r3, r0
	bt	2f
	dt	r5
	bf/s	1b
	add	#12, r4
0:	bra	0b		! no place of ours: cannot happen (only the agent sends us here). Stop where it
	nop			! shows, rather than go back to a PC that is not ours.
2:	mov.l	@(4, r4), r0
	mov.l	r0, @(36, r15)	! our rte goes to the PC this deferral replaced
	mov	#0, r0
	mov.l	r0, @r4		! the place is free again
	mov.l	.ctl, r1
	mov.l	@(RUNNING, r1), r0	! work already running below us (we stopped it): leave it to finish
	tst	r0, r0
	bf	9f
	mov	#1, r0
	mov.l	r0, @(RUNNING, r1)
	mov	#RUNS, r0
	mov.l	@(r0, r1), r2
	add	#1, r2
	mov.l	r2, @(r0, r1)
	mov.l	@(HOOK_ON, r1), r0	! the MCU side's own code (the pop-up painter): may use r0-r3, keeps the rest
	tst	r0, r0
	bt	5f
	mov.l	@(HOOK, r1), r0
	jsr	@r0
	nop
	mov.l	.ctl, r1
5:	mov.l	@(REQ, r1), r2
	mov.l	@(DONE, r1), r3
	cmp/eq	r2, r3
	bt	8f
	mov.l	.list, r4
	mov.l	.snap, r5
2:	mov.l	@r4+, r6	! address
	mov.l	@r4+, r7	! length, 0 ends the list
	tst	r7, r7
	bt	4f
3:	mov.b	@r6+, r0
	mov.b	r0, @r5
	dt	r7
	bf/s	3b
	add	#1, r5
	bra	2b
	nop
4:	mov.l	@(COPIES, r1), r0
	add	#1, r0
	mov.l	r0, @(COPIES, r1)
	mov.l	r2, @(DONE, r1)
8:	mov	#ENDS, r0
	mov.l	@(r0, r1), r2
	add	#1, r2
	mov.l	r2, @(r0, r1)
	mov	#0, r0
	mov.l	r0, @(RUNNING, r1)
9:	lds.l	@r15+, pr
	mov.l	@r15+, r7
	mov.l	@r15+, r6
	mov.l	@r15+, r5
	mov.l	@r15+, r4
	mov.l	@r15+, r3
	mov.l	@r15+, r2
	mov.l	@r15+, r1
	mov.l	@r15+, r0
	.ifdef FAKE_SR
	lds.l	@r15+, pr	! the frame's PC
	mov.l	r0, @-r15	! (in its place now)
	mov.l	@(4, r15), r0
	shlr	r0		! T from the frame's SR, as rte would
	mov.l	@r15+, r0
	rts
	add	#4, r15
	.else
	rte
	nop
	.endif

	.balign 4
.patch_game:	.long PATCH_GAME
.cheat_patch:	.long CHEAT_PATCH
.cheat_addres:	.long CHEAT_ADDRES
.agent:		.long agent
.agent_chain:	.long agent_chain
.setuint_ptr:	.long SETUINT
.setuint:	.long setuint
.tramp40:	.long tramp40
.tramp41:	.long tramp41
.ctl:		.long ctl + THROUGH
.list:		.long list + THROUGH
.snap:		.long snap + THROUGH
.deferred:	.long deferred
.pend:		.long pend + THROUGH
.cheats:	.long cheats + THROUGH
.tramp_ret:	.long tramp_ret
.run_cheat_ret:	.long 0x020065c4	! ssfirm v0.9: in RUN_CHEAT, right after its call to us
.stale:		.word 240	! calls (~2 s at Daytona's 120 a second)
	.balign 4

	.org 0x400
ctl:	.ascii "SLAG"
	.long 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
	.org 0x500
pend:	.space	PENDS * 12
	.org 0x600
cheats:	.long 0, 0		! (code, value) pairs, up to 0xA00 bytes of them (319 codes and the 0 that ends them)
	.org 0x1000
list:	.long 0, 0		! (address, length) pairs, up to 0x1000 bytes of them
	.org 0x2000
snap:				! copies land here, in list order, up to 0xE000 bytes
