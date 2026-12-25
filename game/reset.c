/* The full reset (Z+START, the benchmark's end): the console started again from the cartridge's own boot code, as a flash
 * cart's menu starts a game. Nothing the game had in memory, in the RSP or in the RDP is kept. */
#include <libdragon.h>
#include "reset.h"
#include "rumble.h"

#define REG(address) (*(volatile uint32_t *)(address))
enum { BOOT_WORDS = (0x1000 - 0x40) / 4 };
#define OURS 2   /* the reset's type past the console's own two (the power, its button): Z+START, plus what is kept */

/* Until a register's bits are clear, or 200 ms: a chip that never settles must not hold the reset up. */
static void settle(uint32_t address, uint32_t bits) {
    const uint32_t t0 = TICKS_READ();
    while (REG(address) & bits && TICKS_SINCE(t0) < TICKS_FROM_MS(200)) { }
}

/* The video chip off, as at power-on and as libdragon's vi_close does it: in the vertical blank only. Its registers written
 * while it reads a picture can hang it for good (n64brew's wiki of VI_H_VIDEO; plan row 155), and left on, the
 * game's next start would set it up again while it runs. */
static void video_off(void) {
    const uint32_t t0 = TICKS_READ();
    if (REG(0xA4400000) & 3)
        for (uint32_t line = 0; (line < 2 || line > 8) && TICKS_SINCE(t0) < TICKS_FROM_MS(100);) line = REG(0xA4400010) & 0x3FF;
    for (unsigned i = 0; i < 14; ++i) REG(0xA4400000 + 4 * i) = 0;
}

int game_was_reset(unsigned *kept) {
    const int type = (int)sys_reset_type();
    if (type < OURS) return 0;
    *kept = (unsigned)type - OURS;
    return 1;
}

void game_reset(unsigned keep) {
    debugf("GAME reset\n");
    /* A save under way first: its blocks (15 ms each, all of them about 2 s) wait in memory. */
    const uint32_t t0 = TICKS_READ();
    while (eeprom_is_busy() && TICKS_SINCE(t0) < TICKS_FROM_MS(4000)) { }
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
    settle(0xA450000C, 1u << 30);        /* AI: the two buffers it holds played out (nothing refills it), then off */
    REG(0xA4500008) = 0;
    video_off();
    C1_WRITE_FCR31(0);                   /* the FPU's traps (fpu_ieee_init) off: their handler goes with the memory */
    /* The boot code of the cartridge's header into the RSP's memory, and what the console's own ROM leaves for it. */
    for (unsigned i = 0; i < BOOT_WORDS; ++i) REG(0xA4000040 + 4 * i) = io_read(0x10000040 + 4 * i);
    C0_WRITE_STATUS(C0_STATUS_CU0 | C0_STATUS_CU1 | C0_STATUS_FR);
    register uint32_t s3 asm("s3") = 0, s4 asm("s4") = tv, s5 asm("s5") = OURS + keep, s6 asm("s6") = 0x3F, s7 asm("s7") = 0;
    asm volatile("li $sp, 0xA4001FF0\n\tli $t0, 0xA4000040\n\tjr $t0\n\tnop" :: "r"(s3), "r"(s4), "r"(s5), "r"(s6), "r"(s7));
    __builtin_unreachable();
}
