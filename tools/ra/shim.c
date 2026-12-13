// Game memory for rcheevos on the host: a mirror of the Saturn's two work RAMs in RetroAchievements'
// address space (0x000000 = Work RAM Low, 0x100000 = Work RAM High), filled by ra.py from the agent's
// snapshots. rcheevos reads through ra_read(), and that is also how we learn which bytes it needs.
//
// All reads of a frame happen before any achievement is tested, so when a read lands on memory that is
// not mirrored yet (typically the target of a pointer that just moved) the frame is abandoned: testing
// it on made-up zeroes could unlock something. Same scheme as SC64 Link's ra.cpp.
// Needs rcheevos built with RC_NO_THREADS: the frame is left with longjmp.
#include <setjmp.h>
#include <string.h>

#include "rc_client.h"
#include "rc_runtime.h"

#define RAM 0x200000
#define BLOCK 16

uint8_t ra_mem[RAM];
uint8_t ra_state[RAM / BLOCK];  // per block: 0 not needed, 1 needed but not mirrored yet, 2 mirrored
int ra_changed;                 // a block went from 0 to 1; ra.py clears it after rebuilding the watch list
static int in_frame;
static jmp_buf abort_frame;

uint32_t ra_read(uint32_t address, uint8_t *buffer, uint32_t n, rc_client_t *client) {
    (void)client;
    if (!n || address >= RAM || n > RAM - address) return 0;
    int missing = 0;
    for (uint32_t b = address / BLOCK; b <= (address + n - 1) / BLOCK; b++) {
        if (!ra_state[b]) ra_state[b] = ra_changed = 1;
        missing |= ra_state[b] != 2;
    }
    if (missing) {
        if (in_frame) longjmp(abort_frame, 1);
        memset(buffer, 0, n);  // load-time validation: the answer only has to be "this address exists"
        return n;
    }
    memcpy(buffer, ra_mem + address, n);
    return n;
}

// One rc_client frame on the current mirror. 0 = abandoned (needs memory we do not have yet).
int ra_frame(rc_client_t *client) {
    in_frame = 1;
    if (setjmp(abort_frame)) return in_frame = 0;
    rc_client_do_frame(client);
    in_frame = 0;
    return 1;
}

// ---- self-test hooks (ra.py test): one achievement on the bare runtime, no server, same read path

static rc_runtime_t test_runtime;
static int test_fired;

static void test_event(const rc_runtime_event_t *event) {
    if (event->type == RC_RUNTIME_EVENT_ACHIEVEMENT_TRIGGERED) test_fired = event->id;
}

int ra_test_load(const char *memaddr) {
    rc_runtime_init(&test_runtime);
    return rc_runtime_activate_achievement(&test_runtime, 1, memaddr, 0, 0);
}

// -1 = frame abandoned, 0 = nothing, otherwise the id of the achievement that triggered
int ra_test_frame(void) {
    in_frame = 1;
    if (setjmp(abort_frame)) return (in_frame = 0) - 1;
    rc_runtime_do_frame(&test_runtime, test_event, (rc_runtime_read_memory_func_t)ra_read, 0, 0);
    in_frame = 0;
    return test_fired;
}
