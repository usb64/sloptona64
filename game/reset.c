/* The full reset (Z+START, the benchmark's end): the console started again from the cartridge's own boot code, as a flash
 * cart's menu starts a game. Nothing the game had in memory, in the RSP or in the RDP is kept. */
#include <libdragon.h>
#include "reset.h"
#include "rumble.h"

#define REG(address) (*(volatile uint32_t *)(address))
enum { BOOT_WORDS = (0x1000 - 0x40) / 4 };
#define OURS 2   /* the reset's type past the console's own two (the power, its button): Z+START, plus what is kept */

/* Until a register's bits are clear, or 100 ms: a chip that never settles must not hold the reset up. */
static void settle(uint32_t address, uint32_t bits) {
    const uint32_t t0 = TICKS_READ();
    while (REG(address) & bits && TICKS_SINCE(t0) < TICKS_FROM_MS(100)) { }
}

int game_was_reset(unsigned *kept) {
    const int type = (int)sys_reset_type();
    if (type < OURS) return 0;
    *kept = (unsigned)type - OURS;
    return 1;
}

void game_reset(unsigned keep) {
    debugf("GAME reset\n");
    rspq_wait();                         /* the RSP and the RDP done: neither writes to memory while it is cleared */
    game_rumble_stop();
    wait_ms(50);                         /* the motors' last message is sent at a vertical blank */
    const uint32_t tv = (uint32_t)get_tv_type();
    disable_interrupts();
    REG(0xA430000C) = 0x555;             /* MI: every interrupt masked */
    *SP_STATUS = SP_WSTATUS_SET_HALT | SP_WSTATUS_CLEAR_BROKE | SP_WSTATUS_CLEAR_INTR | SP_WSTATUS_CLEAR_SSTEP | SP_WSTATUS_CLEAR_INTR_BREAK |
                 SP_WSTATUS_CLEAR_SIG0 | SP_WSTATUS_CLEAR_SIG1 | SP_WSTATUS_CLEAR_SIG2 | SP_WSTATUS_CLEAR_SIG3 |
                 SP_WSTATUS_CLEAR_SIG4 | SP_WSTATUS_CLEAR_SIG5 | SP_WSTATUS_CLEAR_SIG6 | SP_WSTATUS_CLEAR_SIG7;
    settle((uint32_t)SP_STATUS, SP_STATUS_DMA_BUSY | SP_STATUS_DMA_FULL);
    settle((uint32_t)DP_STATUS, DP_STATUS_DMA_BUSY | DP_STATUS_PIPE_BUSY | DP_STATUS_BUSY);
    settle(0xA4600010, 3);               /* PI */
    settle(0xA4800018, 3);               /* SI: the pads' */
    REG(0xA4500008) = 0;                 /* AI: no more sound */
    REG(0xA4500004) = 0;
    REG(0xA440000C) = 0x3FF;             /* VI: a black picture until the game sets it up again */
    REG(0xA4400024) = 0;
    /* The boot code of the cartridge's header into the RSP's memory, and what the console's own ROM leaves for it. */
    for (unsigned i = 0; i < BOOT_WORDS; ++i) REG(0xA4000040 + 4 * i) = io_read(0xB0000040 + 4 * i);
    register uint32_t s3 asm("s3") = 0, s4 asm("s4") = tv, s5 asm("s5") = OURS + keep, s6 asm("s6") = 0x3F, s7 asm("s7") = 0;
    asm volatile("li $sp, 0xA4001FF0\n\tli $t0, 0xA4000040\n\tjr $t0\n\tnop" :: "r"(s3), "r"(s4), "r"(s5), "r"(s6), "r"(s7));
    __builtin_unreachable();
}
