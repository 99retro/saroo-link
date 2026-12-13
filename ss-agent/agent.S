! Saturn-side agent for the SAROO link. Position-fixed blob for the cartridge SDRAM at Saturn 0x02F00000
! (MCU 0x61F00000, inside the "8MB free space" of the FPGA memory map). Nothing on the SD card changes:
! the MCU side writes this blob into SDRAM and points one literal of the stock ssfirm (v0.9) at "launch".
!
!   launch  runs once per game start, in place of patch_game(): calls the real one, then installs the stock
!           per-interrupt hook (CHEAT_patch, BIOS dispatch at 0x0600090C) with our agent as its handler.
!   agent   runs on every BIOS-dispatched interrupt and keeps every register. Idle cost: 23 instructions.
!           When the MCU side asks for a
!           snapshot (REQ != DONE) it copies every range of the watch list into SNAP and answers DONE = REQ.
!
! The SH-2 has a cache and the MCU writes this memory behind its back. So: the literal is patched before the
! Saturn ever reads it (at power on, see fw-link), and everything the MCU changes later (the control block, the
! watch list) is read through the cache-through mirror of the same memory (address | 0x20000000), as the stock
! ssfirm does with its own buffers. Right by construction; a stale read was never actually seen on the console.
!
! Everything is big-endian, as the Saturn sees it. Stock ssfirm v0.9 addresses (sha256 of ssfirm.bin in docs/RE.md).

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
	.equ SETUINT,  0x06000300	! BIOS pointer: void SYS_SETUINT(vector, handler)
	.ifndef THROUGH		! the self-test runs without the mirror (qemu user mode has no such thing)
	.equ THROUGH,  0x20000000
	.endif

	.section .text
	.global launch, agent, agent_chain, setuint, tramp40, tramp41, ctl, list, snap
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
agent:				! keeps r0-r7: the stock hook goes straight back into the BIOS dispatch, which
	mov.l	r0, @-r15	! still has live values in them. Seen on the console on 12/12/2026: with a copy
	mov.l	r1, @-r15	! that used r0 and r4-r7 freely, two games answered one snapshot and froze.
	mov.l	r2, @-r15	! ponytail: the T bit is not kept (stc sr would trap in the user-mode self-test)
	mov.l	r3, @-r15
	mov.l	.ctl, r1
	mov.l	@(CALLS, r1), r0
	add	#1, r0
	mov.l	r0, @(CALLS, r1)
	mov.l	@(HOOK_ON, r1), r0	! 0 or 1: the two halves the bus carries differ in one only, so it is never read
	tst	r0, r0			! half written (an address would be). The hook may use r0-r3 and keeps the rest;
	bt	5f			! nested interrupts enter it again, that is its own business.
	sts.l	pr, @-r15
	mov.l	@(HOOK, r1), r0
	jsr	@r0
	nop
	lds.l	@r15+, pr
	mov.l	.ctl, r1
5:	mov.l	@(REQ, r1), r2
	mov.l	@(DONE, r1), r3
	cmp/eq	r2, r3
	bt	9f
	mov.l	@(BUSY, r1), r0	! a copy interrupted below us is still running: let it finish
	tst	r0, r0
	bf	9f
	mov	#1, r0
	mov.l	r0, @(BUSY, r1)
	mov.l	r4, @-r15
	mov.l	r5, @-r15
	mov.l	r6, @-r15
	mov.l	r7, @-r15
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
	mov	#0, r0
	mov.l	r0, @(BUSY, r1)
	mov.l	@r15+, r7
	mov.l	@r15+, r6
	mov.l	@r15+, r5
	mov.l	@r15+, r4
9:	mov.l	@r15+, r3
	mov.l	@r15+, r2
	mov.l	@r15+, r1
	rts
	mov.l	@r15+, r0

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

	.org 0x400
ctl:	.ascii "SLAG"
	.long 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
	.org 0x1000
list:	.long 0, 0		! (address, length) pairs, up to 0x1000 bytes of them
	.org 0x2000
snap:				! copies land here, in list order, up to 0xE000 bytes
