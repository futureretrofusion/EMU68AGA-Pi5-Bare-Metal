/*
    Copyright © 2019 Michal Schulz <michal.schulz@gmx.de>
    Copyright © Emu68 contributors, see AUTHORS
    https://github.com/michalsc

    This Source Code Form is subject to the terms of the
    Mozilla Public License, v. 2.0. If a copy of the MPL was not distributed
    with this file, You can obtain one at http://mozilla.org/MPL/2.0/.
*/

#include <stdint.h>
#include "A64.h"
#include "config.h"
#include "support.h"
#include "mmu.h"
#include "tlsf.h"
#include "M68k.h"
#include "cache.h"
#include "intc.h"
#include "globals.h"
#if defined(BCM2712) && defined(STORMAGA) && defined(FRF_PI5_P44_RTG)
#include "devicetree.h"
#include "../stormaga/frf_pi5_p44_p96_mailbox.h"
#include "../stormaga/frf_pi5_p49_screen_switch.h"
#endif

#define FULL_CONTEXT 0

static const int REGMAP[32] = {
    0, 1, 2, 3, 4, 5, 6, 7,
    8, 9, 10, 11, 12, 13, 14, 15, 16, 17,
    18, -1, -1, -1, -1, -1, -1, -1, -1, -1,
    -1, -1, 19, -1
};

#define SAVE_SHORT_CONTEXT \
    "       stp x0, x1, [sp, -10*16]!         \n" \
    "       stp x2, x3, [sp, #1*16]         \n" \
    "       stp x4, x5, [sp, #2*16]         \n" \
    "       stp x6, x7, [sp, #3*16]         \n" \
    "       stp x8, x9, [sp, #4*16]         \n" \
    "       stp x10, x11, [sp, #5*16]       \n" \
    "       stp x12, x13, [sp, #6*16]       \n" \
    "       stp x14, x15, [sp, #7*16]       \n" \
    "       stp x16, x17, [sp, #8*16]       \n" \
    "       stp x18, x30, [sp, #9*16]       \n"

#define SAVE_FULL_CONTEXT \
    "       stp x0, x1, [sp, -256]!         \n" \
    "       stp x2, x3, [sp, #1*16]         \n" \
    "       stp x4, x5, [sp, #2*16]         \n" \
    "       stp x6, x7, [sp, #3*16]         \n" \
    "       stp x8, x9, [sp, #4*16]         \n" \
    "       stp x10, x11, [sp, #5*16]       \n" \
    "       stp x12, x13, [sp, #6*16]       \n" \
    "       stp x14, x15, [sp, #7*16]       \n" \
    "       stp x16, x17, [sp, #8*16]       \n" \
    "       stp x18, x19, [sp, #9*16]       \n" \
    "       stp x20, x21, [sp, #10*16]      \n" \
    "       stp x22, x23, [sp, #11*16]      \n" \
    "       stp x24, x25, [sp, #12*16]      \n" \
    "       stp x26, x27, [sp, #13*16]      \n" \
    "       stp x28, x29, [sp, #14*16]      \n" \
    "       mov x0, sp                      \n" \
    "       stp x30, x0, [sp, #15*16]       \n"

#define LOAD_FULL_CONTEXT \
    "       ldp x2, x3, [sp, #1*16]         \n" \
    "       ldp x4, x5, [sp, #2*16]         \n" \
    "       ldp x6, x7, [sp, #3*16]         \n" \
    "       ldp x8, x9, [sp, #4*16]         \n" \
    "       ldp x10, x11, [sp, #5*16]       \n" \
    "       ldp x12, x13, [sp, #6*16]       \n" \
    "       ldp x14, x15, [sp, #7*16]       \n" \
    "       ldp x16, x17, [sp, #8*16]       \n" \
    "       ldp x18, x19, [sp, #9*16]       \n" \
    "       ldp x20, x21, [sp, #10*16]      \n" \
    "       ldp x22, x23, [sp, #11*16]      \n" \
    "       ldp x24, x25, [sp, #12*16]      \n" \
    "       ldp x26, x27, [sp, #13*16]      \n" \
    "       ldp x28, x29, [sp, #14*16]      \n" \
    "       ldr x30, [sp, #15*16]           \n" \
    "       ldp x0, x1, [sp], #256          \n"

#define LOAD_SHORT_CONTEXT \
    "       ldp x2, x3, [sp, #1*16]         \n" \
    "       ldp x4, x5, [sp, #2*16]         \n" \
    "       ldp x6, x7, [sp, #3*16]         \n" \
    "       ldp x8, x9, [sp, #4*16]         \n" \
    "       ldp x10, x11, [sp, #5*16]       \n" \
    "       ldp x12, x13, [sp, #6*16]       \n" \
    "       ldp x14, x15, [sp, #7*16]       \n" \
    "       ldp x16, x17, [sp, #8*16]       \n" \
    "       ldp x18, x30, [sp, #9*16]       \n" \
    "       ldp x0, x1, [sp], #10*16          \n"

#if FULL_CONTEXT
#define SAVE_CONTEXT    SAVE_FULL_CONTEXT
#define LOAD_CONTEXT    LOAD_FULL_CONTEXT
#else
#define SAVE_CONTEXT    SAVE_SHORT_CONTEXT
#define LOAD_CONTEXT    LOAD_SHORT_CONTEXT
#endif

struct INT_shadow {
    uint16_t INTENA;
    uint16_t INTREQ;
    uint8_t  ARMPending;
} INT_shadow;

extern struct M68KState *__m68k_state;

void  __attribute__((used)) __stub_vectors()
{ __asm__ volatile(
"       .section .vectors               \n"
"       .balign 0x800                   \n"
"curr_el_sp0_sync:                      \n" // The exception handler for a synchronous 
        SAVE_CONTEXT                        // exception from the current EL using SP0.
"       mov x0, #0                      \n"
"       mov x1, sp                      \n"
"       bl SYSHandler                   \n"
"       b ExceptionExit                 \n"
"                                       \n"
"       .balign 0x80                    \n"
"curr_el_sp0_irq:                       \n" // The exception handler for an IRQ exception
        SAVE_CONTEXT                        // from the current EL using SP0.
"       mov x0, #0x80                   \n"
"       mov x1, sp                      \n"
"       bl SYSHandler                   \n"
"       b ExceptionExit                 \n"
"                                       \n"
"       .balign 0x80                    \n"
"curr_el_sp0_fiq:                       \n" // The exception handler for an FIQ exception
        SAVE_CONTEXT                        // from the current EL using SP0.
"       mov x0, #0x100                  \n"
"       mov x1, sp                      \n"
"       bl SYSHandler                   \n"
"       b ExceptionExit                 \n"
"                                       \n"
"       .balign 0x80                    \n"
"curr_el_sp0_serror:                    \n" // The exception handler for a System Error 
        SAVE_CONTEXT                        // exception from the current EL using SP0.
"       mov x0, #0x180                  \n"
"       mov x1, sp                      \n"
"       bl SYSHandler                   \n"
"       b ExceptionExit                 \n"
"                                       \n"
"       .balign 0x80                    \n"
"curr_el_spx_sync:                      \n" // The exception handler for a synchrous 
        SAVE_CONTEXT                        // exception from the current EL using the
"       mov x0, #0x200                  \n" // current SP.
"       mov x1, sp                      \n"
"       bl SYSHandler                   \n"
"       b ExceptionExit                 \n"
"                                       \n"
"       .balign 0x80                    \n"
"curr_el_spx_irq:                       \n" // The exception handler for an IRQ exception from 
"       stp x0, x1, [sp, -16]!          \n" // the current EL using the current SP.
"       mrs x0, MPIDR_EL1               \n" // Check CPU core id (Aff0 on A53/A72, Aff1 on MT=1 A76)
"       lsr x1, x0, #8                  \n"
"       orr x0, x0, x1                  \n"
"       tst x0, #3                      \n" // if Core ID != 0
"       b.ne 2f                         \n" // Go to SysHandler
"       mrs x0, SPSR_EL1                \n" // Get SPSR
"       orr x0, x0, #0x080              \n" // Disable IRQ interrupt so that we are not disturbed on return
"       msr SPSR_EL1, x0                \n"
"       adrp x1, INT_shadow             \n" // Load INTENA shadow
"       add x1, x1, :lo12:INT_shadow    \n"
"       ldrh w0, [x1, #%[intena]]       \n"
"       and w0, w0, #0x6000             \n" // Check if INTEN and EXTER are active
"       cmp w0, #0x6000                 \n"
"       mov w0, #1                      \n" // Set ARM int pending so that we can fake INTREQ
"       strb w0, [x1, #%[armpend]]      \n"
"       b.ne 1f                         \n" // Skip setting pint register if interrupt was not enabled
"       mov x1, "CTX_POINTER_ASM"       \n" // Load CPU context
"       mov w0, #6                      \n" // Set level 6 IRQ
"       strb w0, [x1, #%[pint]]         \n"
"1:     ldp x0, x1, [sp], #16           \n" // Restore scratch registers
"       eret                            \n"
"2:     ldp x0, x1, [sp], #16           \n"
"       b IRQonOtherCores               \n"
"                                       \n"
"       .balign 0x80                    \n"
"curr_el_spx_fiq:                       \n" // The exception handler for an FIQ from 
"       stp x0, x1, [sp, -16]!          \n" // the current EL using the current SP.
"       mrs x0, MPIDR_EL1               \n" // Check CPU core id (Aff0 on A53/A72, Aff1 on MT=1 A76)
"       lsr x1, x0, #8                  \n"
"       orr x0, x0, x1                  \n"
"       tst x0, #3                      \n" // if Core ID != 0
"       b.ne 2b                         \n" // Go to SysHandler
"       mrs x0, SPSR_EL1                \n" // Get SPSR
"       orr x0, x0, #0x0c0              \n" // Disable IRQ and FIQ interrupts so that we are not disturbed on return
"       msr SPSR_EL1, x0                \n"
"       adrp x1, INT_shadow             \n" // Load INTENA shadow
"       add x1, x1, :lo12:INT_shadow    \n"
"       ldrh w0, [x1, #%[intena]]       \n"
"       and w0, w0, #0x6000             \n" // Check if INTEN and EXTER are active
"       cmp w0, #0x6000                 \n"
"       mov w0, #1                      \n" // Set ARM int pending so that we can fake INTREQ
"       strb w0, [x1, #%[armpend]]      \n"
"       b.ne 1f                         \n" // Skip setting pint register if interrupt was not enabled
"       mov x1, "CTX_POINTER_ASM"       \n" // Load CPU context
"       mov w0, #6                      \n" // Set level 6 IRQ
"       strb w0, [x1, #%[pint]]         \n"
"1:     ldp x0, x1, [sp], #16           \n" // Restore scratch registers
"       eret                            \n"
"                                       \n"
"       .balign 0x80                    \n"
"curr_el_spx_serror:                    \n" // The exception handler for a System Error 
"       stp x0, x1, [sp, -16]!          \n" // exception from the current EL using the
"       mrs x0, SPSR_EL1                \n" // Get SPSR
"       orr x0, x0, #0x1c0              \n" // Disable SError, IRQ and FIQ interrupts so that we are not disturbed on return
"       msr SPSR_EL1, x0                \n"
"       mov x1, "CTX_POINTER_ASM"       \n" // Load CPU context
"       mov w0, #7                      \n" // Set level 7 IRQ
"       strb w0, [x1, #%[perr]]         \n"
"       ldp x0, x1, [sp], #16           \n" // Restore scratch registers
"       eret                            \n"
"                                       \n"
"       .balign 0x80                    \n"
"lower_el_aarch64_sync:                 \n" // The exception handler for a synchronous 
        SAVE_CONTEXT                        // exception from a lower EL (AArch64).
"       mov x0, #0x400                  \n"
"       mov x1, sp                      \n"
"       bl SYSHandler                   \n"
"       b ExceptionExit                 \n"
"                                       \n"
"       .balign 0x80                    \n"
"lower_el_aarch64_irq:                  \n" // The exception handler for an IRQ from a lower EL
        SAVE_CONTEXT                        // (AArch64).
"       mov x0, #0x480                  \n"
"       mov x1, sp                      \n"
"       bl SYSHandler                   \n"
"       b ExceptionExit                 \n"
"                                       \n"
"       .balign 0x80                    \n"
"lower_el_aarch64_fiq:                  \n" // The exception handler for an FIQ from a lower EL
        SAVE_CONTEXT                        // (AArch64).
"       mov x0, #0x500                  \n"
"       mov x1, sp                      \n"
"       bl SYSHandler                   \n"
"       b ExceptionExit                 \n"
"                                       \n"
"       .balign 0x80                    \n"
"lower_el_aarch64_serror:               \n" // The exception handler for a System Error 
        SAVE_CONTEXT                        // exception from a lower EL(AArch64).
"       mov x0, #0x580                  \n"
"       mov x1, sp                      \n"
"       bl SYSHandler                   \n"
"       b ExceptionExit                 \n"
"                                       \n"
"       .balign 0x80                    \n"
"lower_el_aarch32_sync:                 \n" // The exception handler for a synchronous 
        SAVE_CONTEXT                        // exception from a lower EL (AArch32).
"       mov x0, #0x600                  \n"
"       mov x1, sp                      \n"
"       bl SYSHandler                   \n"
"       b ExceptionExit                 \n"
"                                       \n"
"       .balign 0x80                    \n"
"lower_el_aarch32_irq:                  \n" // The exception handler for an IRQ from a lower EL
        SAVE_CONTEXT                        // (AArch32).
"       mov x0, #0x680                  \n"
"       mov x1, sp                      \n"
"       bl SYSHandler                   \n"
"       b ExceptionExit                 \n"
"                                       \n"
"       .balign 0x80                    \n"
"lower_el_aarch32_fiq:                  \n" // The exception handler for an FIQ from a lower EL
        SAVE_CONTEXT                        // (AArch32).
"       mov x0, #0x700                  \n"
"       mov x1, sp                      \n"
"       bl SYSHandler                   \n"
"       b ExceptionExit                 \n"
"                                       \n"
"       .balign 0x80                    \n"
"lower_el_aarch32_serror:               \n" // The exception handler for a System Error 
        SAVE_CONTEXT                        // exception from a lower EL(AArch32).
"       mov x0, #0x780                  \n"
"       mov x1, sp                      \n"
"       bl SYSHandler                   \n"
"       b ExceptionExit                 \n"
"                                       \n"
"IRQonOtherCores:                       \n"
        SAVE_CONTEXT                        // exception from a lower EL(AArch32).
"       mov x0, #0xffff                 \n"
"       mov x1, sp                      \n"
"       bl IRQHandler                   \n"
        // Fallback to exit
"ExceptionExit:                         \n"
        LOAD_CONTEXT
"       eret                            \n"
"                                       \n"
"       .section .text                  \n"
:
:[pint]"i"(__builtin_offsetof(struct M68KState, INTF.ARM)),
 [perr]"i"(__builtin_offsetof(struct M68KState, INTF.ARM_err)),
 [intena]"i"(__builtin_offsetof(struct INT_shadow, INTENA)),
 [armpend]"i"(__builtin_offsetof(struct INT_shadow, ARMPending))

);}

static int getOPsize(uint32_t opcode)
{
    int size = 0;
    switch (opcode & 0xc0000000)
    {
        case 0x00000000:
            size = 1;
            break;
        case 0x40000000:
            size = 2;
            break;
        case 0x80000000:
            size = 4;
            break;
        case 0xc0000000:
            size = 8;
            break;
    }
    return size;
}

#undef D
#define D(x) /* x */

#ifdef PISTORM_ANY_MODEL

#include "ps_protocol.h"
#include "ps_bus_lock.h"

#include <boards.h>

int board_idx;
struct ExpansionBoard **board;

uint32_t rom_mapped = 0;
uint32_t overlay = 1;
uint32_t z2_ram_autoconf = 1;
uint64_t z2_ram_base = 0;

static uint32_t spoof_df0_id = 0;

#ifdef BCM2712
void bcm2712_reset_int_shadow(void)
{
    INT_shadow.INTENA = 0;
    INT_shadow.INTREQ = 0;
    INT_shadow.ARMPending = 0;
}
#endif

// Amiga specific registers
enum
{
    CIAAPRA = 0xBFE001,
    CIABPRB = 0xBFD100,

    VPOSR   = 0xDFF004,
    INTENA  = 0xDFF09A,
    INTENAR = 0xDFF01C,
    INTREQ  = 0xDFF09C,
    INTREQR = 0xDFF01E,
};


#if defined(BCM2712) && defined(STORMAGA) && defined(FRF_PI5_P44_RTG)
/*
 * P44: native Emu68 mailbox-property endpoint for UNMODIFIED Amiga
 * VideoCore.card. The guest's Pi4-compatible /soc/ranges maps its
 * device-tree mailbox to $F2013880; the 4KiB VA page is deliberately
 * unmapped, so the existing JIT Data-Abort read/write handlers call here.
 * Native BCM2712 property mailbox still works through KVA (separate).
 *
 * This does NOT forward an Amiga MEMF_FAST pointer into Pi5 firmware.
 * VideoCore.card uses existing standard property tags and the exact
 * existing $F2400000 HVS-shadow/RTG-handoff backend. CPU0 processes
 * these requests synchronously, so the 68k polling loop cannot starve
 * the virtual mailbox worker and physical RP1 keyboard remains on CPU1.
 */
#define FRF_P44_MBOX_REG 0xf2013880u
volatile uint32_t frf_p44_mail_tx,frf_p44_mail_rx;
volatile uint32_t frf_p44_mail_error,frf_p44_mail_tag;
volatile uint32_t frf_p44_mail_guest_ptr;
static uint32_t frf_p44_reply_token;
static uint8_t frf_p44_reply_ready;

static int frf_p44_guest_buffer_safe(uint32_t guest,unsigned len) {
    if(guest<0x02000000u || guest>=0xf0000000u ||
       (guest&15u) || len<12u || len>2048u ||
       (uint64_t)guest+len>0xf0000000u)return 0;
    uintptr_t cursor=(uintptr_t)guest;
    uintptr_t limit=(uintptr_t)guest+len;
    while(cursor<limit){
        const uintptr_t phys=mmu_virt2phys(cursor);
        if(phys==(uintptr_t)-1 || phys<0x02000000u ||
            phys>=0x3d000000u)return 0;
        uintptr_t next=((cursor>>12u)+1u)<<12u;
        if(next<=cursor)return 0;
        cursor=next;
    }
    return 1;
}
extern void stormaga_hdmi_p44_dimensions(uint32_t *,uint32_t *);
extern int stormaga_hdmi_p46_firmware_read(uint32_t tag,uint32_t id,
                                          uint32_t *returned_id,uint32_t *value);
/* Only original, bounded 32-byte getter requests. Never relay setters,
 * guest pointers, display allocation, clocks/power changes or raw commands.
 * Return -1 if not this class, 0 if real firmware rejected, 1 on success. */
static int frf_p46_read_property(volatile uint8_t *packet,uint32_t n) {
    if(n!=32u || frf_p44_rd32(packet+12u)!=8u ||
       frf_p44_rd32(packet+28u)!=0u || frf_p44_rd32(packet+4u)!=0u)
        return -1;
    const uint32_t tag=frf_p44_rd32(packet+8u);
    const uint32_t id=frf_p44_rd32(packet+20u);
    switch(tag) {
    case 0x00030041u: /* GET_GPIO_STATE */
        if(id<128u || id>255u)return -1;
        break;
    case 0x00020001u: /* GET_POWER_STATE */
    case 0x00030001u: /* GET_CLOCK_STATE */
    case 0x00030002u: /* GET_CLOCK_RATE */
    case 0x00030047u: /* GET_CLOCK_RATE_MEASURED */
        if(id>255u)return -1;
        break;
    default:return -1;
    }
    frf_p44_mail_tag=tag;
    uint32_t returned_id=0,value=0;
    if(!stormaga_hdmi_p46_firmware_read(tag,id,&returned_id,&value)) {
        frf_p44_wr32(packet+20u,returned_id);
        frf_p44_wr32(packet+24u,value);
        frf_p44_wr32(packet+16u,0x80000008u);
        frf_p44_wr32(packet+4u,0x80000000u);
        return 1;
    }
    /* Legacy mailbox.resource getters inspect word 6 rather than the
     * property status. Explicitly signal failure, never a false zero. */
    frf_p44_wr32(packet+24u,0xffffffffu);
    frf_p44_wr32(packet+16u,0u);
    frf_p44_wr32(packet+4u,0x80000001u);
    return 0;
}

static void frf_p44_mail_submit(uint32_t logical) {
    ++frf_p44_mail_tx;
    frf_p44_mail_guest_ptr=logical&~15u;
    frf_p44_reply_ready=0u;
    frf_p44_mail_tag=0u;
    if((logical&15u)!=8u || !(logical&~15u)){
        ++frf_p44_mail_error;
        frf_p44_reply_token=logical;
        frf_p44_reply_ready=1u;
        return;
    }
    const uint32_t ptr=logical&~15u;
    /* First validate the four-byte length itself before accessing it.
     * Then check every mapped page of the entire reported message. */
    if(!frf_p44_guest_buffer_safe(ptr,16u)){
        ++frf_p44_mail_error;
        frf_p44_reply_token=logical;
        frf_p44_reply_ready=1u;
        return;
    }
    volatile uint8_t *packet=(volatile uint8_t*)(uintptr_t)ptr;
    const uint32_t n=frf_p44_rd32(packet);
    if(n<12u || n>2048u || (n&3u) ||
       !frf_p44_guest_buffer_safe(ptr,n)){
        ++frf_p44_mail_error;
        frf_p44_reply_token=logical;
        frf_p44_reply_ready=1u;
        return;
    }
    of_node_t *emu=dt_find_node("/emu68");
    frf_p44_video_config_t vc={0};
    if(emu){
        vc.video_base=dt_get_property_value_u32(emu,"vc4-mem",0,0);
        vc.video_size=dt_get_property_value_u32(emu,"vc4-mem",1,0);
    }
    stormaga_hdmi_p44_dimensions(&vc.width,&vc.height);
    unsigned owner=0u;
    const int switched=frf_p49_screen_switch(packet,n,&owner);
    extern void stormaga_hdmi_p49_owner(unsigned);
    int ok;
    if(switched){
        stormaga_hdmi_p49_owner(owner);
        frf_p44_mail_tag=0x00040003u;
        ok=1;
    }else{
        const int forwarded=frf_p46_read_property(packet,n);
        ok=(forwarded>=0)?forwarded:frf_p44_property_reply(packet,n,&vc);
        if(forwarded<0)frf_p44_mail_tag=vc.tag_last;
    }
    if(!ok) {
        ++frf_p44_mail_error;
        /* For a known mapped message, return a property error response.
         * Unsupported tags are NOT fabricated as successful hardware. */
        frf_p44_wr32(packet+4u,0x80000001u);
    }
    __asm__ volatile("dsb ish":::"memory");
    frf_p44_reply_token=logical;
    frf_p44_reply_ready=1u;
    if(frf_p44_mail_tx<=8u)
        kprintf("[P44 P96] mailbox tag=%08x guest=%08x status=%d vc4=%08x size=%08x display=%ux%u\n",
             vc.tag_last,ptr,ok,vc.video_base,vc.video_size,
             vc.width,vc.height);
}
static int frf_p44_mail_read(uint32_t far,int size,uint64_t *out) {
    if(far<FRF_P44_MBOX_REG || far>=FRF_P44_MBOX_REG+0x40u)
        return 0;
    if(size!=4){*out=0u;return 1;}
    const unsigned off=far-FRF_P44_MBOX_REG;
    uint32_t logical=0u;
    if(off==0x18u) {
        /* RX_EMPTY bit 30; TX_FULL bit31 remains clear. */
        logical=frf_p44_reply_ready?0u:0x40000000u;
    }else if(off==0x38u)logical=0u; /* TX not full */
    else if(off==0x00u){
        if(frf_p44_reply_ready){
            logical=frf_p44_reply_token;
            frf_p44_reply_ready=0u;
            ++frf_p44_mail_rx;
        }
    }
    *out=__builtin_bswap32(logical); /* guest LE32() */
    return 1;
}
static int frf_p44_mail_write(uint32_t far,int size,uint64_t raw) {
    if(far<FRF_P44_MBOX_REG || far>=FRF_P44_MBOX_REG+0x40u)
        return 0;
    if(size==4 && far==FRF_P44_MBOX_REG+0x20u)
        frf_p44_mail_submit(__builtin_bswap32((uint32_t)raw));
    return 1;
}
#endif

#if defined(BCM2712) && defined(STORMAGA) && !defined(FRF_PI5_P44_RTG)
#define P126_MBOX 1
#include "bcm2712_rp1.h"
#include "mmu.h"
/* P126: the 68k's mailbox. A request for only the board revision and/or MAC address is answered here: a
 * Pi 3B, because WHDLoad-Wrapper knows no Pi 5 and would find no database, so no ICNT, WNC or BW.
 * Nothing of it reaches the firmware. Every other request goes to the real mailbox as before. */
static uint8_t *p126_ptr(uint32_t a,uint32_t n)
{
    if(a<0x1000u || n>0x2000u || a+n<a || a+n>0xf2000000u)return NULL;
    if(mmu_virt2phys(a)==(uintptr_t)-1 || mmu_virt2phys(a+n-1u)==(uintptr_t)-1)return NULL;
    return (uint8_t*)(uintptr_t)a;
}
static uint32_t p126_l32(const uint8_t *p){ return (uint32_t)p[3]<<24|(uint32_t)p[2]<<16|(uint32_t)p[1]<<8|p[0]; }
static void p126_sync(uint8_t *p,uint32_t n)
{
    __asm__ volatile("dsb sy");
    for(uintptr_t l=(uintptr_t)p&~63ull;l<(uintptr_t)p+n;l+=64)__asm__ volatile("dc civac,%0"::"r"(l));
    __asm__ volatile("dsb sy");
}
static uint32_t p126_reply;
static int p126_answer(uint32_t token)
{
    if((token&15u)!=8u)return 0;
    uint8_t *b=p126_ptr(token&~15u,12); if(!b)return 0;
    const uint32_t size=p126_l32(b); if(size<24u || size>4096u || !p126_ptr(token&~15u,size))return 0;
    for(int pass=0;pass<2;pass++){                  /* first check them all, then answer */
        int seen=0;
        for(uint32_t o=8;o+12u<=size;){
            const uint32_t tag=p126_l32(b+o),room=p126_l32(b+o+4);
            if(!tag)break;
            if(room>size-o-12u)return 0;
            if(tag==0x00010002u && room>=4u){
                if(pass){ b[o+12]=0x82; b[o+13]=0x20; b[o+14]=0xa0; b[o+15]=0; b[o+8]=4; }   /* a02082 */
            }else if(tag==0x00010003u && room>=6u){
                if(pass){ for(int i=0;i<6;i++)b[o+12+i]=0; b[o+8]=6; }
            }else return 0;
            if(pass){ b[o+9]=b[o+10]=0; b[o+11]=0x80; }
            seen=1;
            o+=12u+((room+3u)&~3u);
        }
        if(!seen)return 0;
    }
    b[4]=b[5]=b[6]=0; b[7]=0x80;
    p126_sync(b,size);
    p126_reply=token;
    return 1;
}
static int p126_mbox(uint64_t far,int size,uint64_t *v,int wr)
{
    if(far<0xf2013000ull || far>=0xf2014000ull)return 0;
    if(size!=4 || (far&3u)){ if(!wr)*v=0; return 1; }
    volatile uint32_t *r=(volatile uint32_t*)(uintptr_t)(BCM2712_BCM2712_MBOX_VA-0x880ull+(far&0xfffu));
    const uint32_t reg=(uint32_t)far&0xfffu;
    if(wr){ if(reg==0x8a0u && p126_answer(__builtin_bswap32((uint32_t)*v)))return 1; *r=(uint32_t)*v; }
    else if(p126_reply && reg==0x898u){ *v=0; return 1; }           /* an answer is waiting */
    else if(p126_reply && reg==0x880u){ *v=__builtin_bswap32(p126_reply); p126_reply=0; return 1; }
    else *v=*r;
    __asm__ volatile("dsb sy");
    return 1;
}
#endif

static int SYSWriteValToAddr_unlocked(uint64_t value, uint64_t value2, int size, uint64_t far)
{
    D(kprintf("[JIT:SYS] SYSWriteValToAddr(0x%x, %d, %p)\n", value, size, far));

    /*
        Allow single wrap around the address space. This provides mirror areas for
        simplified aarch64 pointer arithmetic
    */
    if ((far >> 32) == 1 || (far >> 32) == 0xffffffff) {
        far &= 0xffffffff;
    }

    if ((far >> 32) != 0) {
        kprintf("Write in high memory with far %p, size %d, value %08x\n", far, size, value);
        return 0;
    }

#if defined(BCM2712) && defined(STORMAGA) && defined(FRF_PI5_P44_RTG)
    if(frf_p44_mail_write((uint32_t)far,size,value))return 1;
#endif
#ifdef P126_MBOX
    if(p126_mbox(far,size,&value,1))return 1;
#endif
    if (globals.scsi_disable) {
        if (far >= 0x00da0000 && far <= 0x00da7fff) {
            return 1;
        }
    }

    if (far == INTENA) {
        if (value & 0x8000) {
            INT_shadow.INTENA |= value & 0x7fff;
        }
        else {
            INT_shadow.INTENA &= ~(value & 0x7fff);
        }
        if (INT_shadow.ARMPending) {
            struct M68KState *ctx;
            __asm__ volatile("mov %0, "CTX_POINTER_ASM"\n":"=r"(ctx));
            ctx->INTF.ARM = (INT_shadow.INTENA & 0x6000) == 0x6000 ? 0x01 : 0;
        }
    }

    if (far == INTREQ) {
        if (value & 0x8000) {
            INT_shadow.INTREQ |= value & 0x3fff;
        }
        else {
            INT_shadow.INTREQ &= ~(value & 0x3fff);
        }
        if ((value & 0xa000) == 0x2000) {
            struct M68KState *ctx;
            __asm__ volatile("mov %0, "CTX_POINTER_ASM"\n":"=r"(ctx));
            ctx->INTF.ARM = 0;
            INT_shadow.ARMPending = 0;
        }
    }

    if (far == globals.debug_port_addr && size == 1) {
        kprintf("%c", value);
        return 1;
    }

    if (far == globals.putmsg_port_addr) {
        if (size == 4) {
            kprintf("%s", (const char *)value);
            return 1;
        }
        else if (size == 1) {
            kprintf("%c", value);
            return 1;
        }
    }

    if (far >= 0xff000000 && far <= 0xff00ffff) {
        kprintf("Z3 write access with far %08x, size %d, value %08x\n", far, size, value);
    }

    if (far >= 0x1000000) {
        return 1; // Unmapped Z3 address
    }

#ifndef STORMAGA
    /* P21: original PiStorm hardware handles OVL via this legacy path.
     * StormAGA MUST defer the state/mapping change to its CIA write
     * backend: sw_write() compares the new effective DDRA/PRA bit with
     * the OLD overlay, remaps the low 512KiB ROM->Chip pages, and only
     * then updates overlay. Setting overlay here made that test silently
     * skip the MMU transition, leaving 68k address zero in ROM! */
    if (far == CIAAPRA && size == 1) {
        if ((value & 1) != overlay) {
            kprintf("[JIT:SYS] OVL bit changing to %d\n", value & 1);
            overlay = value & 1;

            /* If fast_page_zero is active either map to ROM or to physical ARM RAM at address 0 */
            if (globals.fast_page_zero)
            {
                if (overlay)
                    mmu_map(0xf80000, 0x0, 4096, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_READ_ONLY | MMU_ATTR_CACHED, 0);
                else
                    mmu_map(0x0, 0x0, 4096, MMU_ACCESS | MMU_ISHARE | MMU_ALLOW_EL0 | MMU_ATTR_CACHED, 0);
            }
        }
    }
#endif /* !STORMAGA -- CIA writes forwarded to virtual StormAGA */

    if (far == CIABPRB) {
        if (globals.swap_df0_with_dfx) {
            const int SEL0_BITNUM = 3;

            if ((value & ((1 << (SEL0_BITNUM + globals.swap_df0_with_dfx)) | 0x80)) == 0x80) {
              // If drive selected but motor off, Amiga is reading drive ID.
              spoof_df0_id = 1;
            } else {
              spoof_df0_id = 0;
            }

            // If the value for SEL0/SELx differ
            if (((value >> SEL0_BITNUM) & 1) != ((value >> (SEL0_BITNUM + globals.swap_df0_with_dfx)) & 1)) {
              // Invert both bits to swap them around
              value ^= ((1 << SEL0_BITNUM) | (1 << (SEL0_BITNUM + globals.swap_df0_with_dfx)));
            }
        }
    }

    if (!globals.zorro_disable && far >= 0xe80000 && far <= 0xe8ffff && board[board_idx])
    {
        if (board[board_idx]->is_z3)
        {
            if (far == 0xe80044) {
                board[board_idx]->map_base = (value & 0xffff) << 16;
                board[board_idx]->map(board[board_idx]);
                board_idx++;
            }
        }
        else
        {
            if (far == 0xe80048) {
                board[board_idx]->map_base = (value & 0xff) << 16;
                board[board_idx]->map(board[board_idx]);
                board_idx++;
            }
        }
        
        if (far == 0xe8004c || far == 0xe8004e) {
            board_idx++;
        }
 
        return 1;
    }

    if (globals.move_slow_to_chip) {
        if (far >= 0x080000 && far <= 0x0FFFFF) {
            // A500 JP2 connects Agnus' A19 input to A23 instead of A19 by default, and decodes trapdoor memory at 0xC00000 instead of 0x080000.
            // We can move the trapdoor to chipram simply by rewriting the address.
            far += 0xB80000;
        } else if (far >= 0xC00000 && far <= 0xC7FFFF) {
            // Block accesses through to trapdoor at slow ram address, otherwise it will be detected at 0x080000 and 0xC00000.
            return 1;
        }
    }

    if ((far >= 0xc00000 && far <= 0xc7ffff) && globals.block_c0)
    {
        return 1;
    }

    switch(size)
    {
        case 1:
            ps_write_8(far, value);
            break;
        case 2:
            ps_write_16(far, value);
            break;
        case 4:
            ps_write_32(far, value);
            break;
        case 8:
            ps_write_64(far, value);
            break;
        case 16:
        {
            uint128_t val;
            val.hi = value;
            val.lo = value2;
            ps_write_128(far, val);
            break;
        }
    }
    return 1;
}

static int SYSReadValFromAddr_unlocked(uint64_t *value, uint64_t *value2, int size, uint64_t far)
{  
    D(kprintf("[JIT:SYS] SYSReadValFromAddr(%d, %p)\n", size, far));

    /*
        Allow single wrap around the address space. This provides mirror areas for
        simplified aarch64 pointer arithmetic
    */
    if ((far >> 32) == 1 || (far >> 32) == 0xffffffff) {
        far &= 0xffffffff;
    }

    if ((far >> 32) != 0) {
        kprintf("Read from high memory with far %p, size %d\n", far, size);
        return 0;
    }

#if defined(BCM2712) && defined(STORMAGA) && defined(FRF_PI5_P44_RTG)
    if(frf_p44_mail_read((uint32_t)far,size,value))return 1;
#endif
#ifdef P126_MBOX
    if(p126_mbox(far,size,value,0))return 1;
#endif
    if (globals.scsi_disable) {
        if (far >= 0x00da0000 && far <= 0x00da7fff) {
            if (value) { *value = 0xffffffff; }
            if (value2) { *value2 = 0xffffffff; }
            return 1;
        }
    }

    if (far >= 0x1000000) {
        // Unmapped Z3 address

        static const uint64_t u64[5] = {
            0xBAD00BAD00BAD00BULL, 0xAD00BAD00BAD00BAULL,
            0x00BAD00BAD00BAD0ULL, 0x0BAD00BAD00BAD00ULL
        };
        uintptr_t p64 = (uintptr_t)&u64[2] - (15 - (far & 15));

        switch (size)
        {
            case 1:
                *value = *(uint8_t*)p64;
                break;
            case 2:
                *value = *(uint16_t*)p64;
                break;
            case 4:
                *value = *(uint32_t*)p64;
                break;
            case 8:
                *value = *(uint64_t*)p64;
                break;
            case 16:
                *value = *(uint64_t*)p64;
                *value2 = *(uint64_t*)(p64 + 8);
                break;
        }

        return 1;
    }

    if ((far >= 0xc00000 && far <= 0xc7ffff) && globals.block_c0)
    {
        *value = 0;
        return 1;
    }

    if (!globals.zorro_disable && far >= 0xe80000 && far <= 0xe8ffff && size == 1)
    {
        while(board[board_idx] && !board[board_idx]->enabled) {
            board_idx++;
        }

        if (board[board_idx])
        {
            
            const uint8_t *rom = board[board_idx]->rom_file;
            *value = rom[far - 0xe80000];

            return 1;
        }
    }

    /* P27: low-ROM read trap must use the main F8 Kickstart half.
     * The E0 region is an extended ROM on CaffeineOS 1MiB images. */
    if (rom_mapped && overlay)
    {
        if (far < 0x80000)
        {
            switch (size)
            {
                case 1:
                    *value = *(uint8_t*)(0xffffff9000f80000 + far);
                    break;
                case 2:
                    *value = *(uint16_t*)(0xffffff9000f80000 + far);
                    break;
                case 4:
                    *value = *(uint32_t*)(0xffffff9000f80000 + far);
                    break;
                case 8:
                    *value = *(uint64_t*)(0xffffff9000f80000 + far);
                    break;
            }

            return 1;
        }
    }

    if (globals.move_slow_to_chip) {
        if (far >= 0x080000 && far <= 0x0FFFFF) {
            // A500 JP2 connects Agnus' A19 input to A23 instead of A19 by default, and decodes trapdoor memory at 0xC00000 instead of 0x080000.
            // We can move the trapdoor to chipram simply by rewriting the address.
            far += 0xB80000;
        } else if (far >= 0xC00000 && far <= 0xC7FFFF) {
            // Block accesses through to trapdoor at slow ram address, otherwise it will be detected at 0x080000 and 0xC00000.
            *value = 0;
            return 1;
        }
    }

    switch(size)
    {
        case 1:
            *value = ps_read_8(far);
            break;
        case 2:
            *value = ps_read_16(far);
            break;
        case 4:
            *value = ps_read_32(far);
            break;
        case 8:
            *value = ps_read_64(far);
            break;
        case 16:
        {
            uint128_t v = ps_read_128(far);
            *value = v.hi;
            *value2 = v.lo;
        }
    }

    /*
        INTENAR (0xDFF01C) and INTREQR (0xDFF01E) as seen by byte, word and longword
        reads (move.l $dff01c reads both). The shadows keep what the chipset returned;
        the request bits of Emu68's own interrupt sources are added to the value only
        and never stored, so an INTREQ write by the guest neither clears nor sets them.
    */
    if (size <= 8 && far <= INTREQR + 1 && far + size > INTENAR)
    {
        for (uint64_t a = far; a < far + size; a++)
        {
            if (a < INTENAR || a > INTREQR + 1)
                continue;

            uint16_t b = (*value >> (8 * (far + size - 1 - a))) & 0xff;

            switch (a - INTENAR)
            {
                case 0: INT_shadow.INTENA = (INT_shadow.INTENA & 0x00ff) | (b << 8); break;
                case 1: INT_shadow.INTENA = (INT_shadow.INTENA & 0xff00) | b;        break;
                case 2: INT_shadow.INTREQ = (INT_shadow.INTREQ & 0x00ff) | (b << 8); break;
                case 3: INT_shadow.INTREQ = (INT_shadow.INTREQ & 0xff00) | b;        break;
            }
        }

        /* ARM interrupt pending: EXTER, bit 13 = bit 5 of the byte at 0xDFF01E */
        if (INT_shadow.ARMPending && far <= INTREQR && far + size > INTREQR)
            *value |= 0x20ULL << (8 * (far + size - 1 - INTREQR));

        /*
            PPC interrupt pending: PORTS, bit 3 of the byte at 0xDFF01F. Taken from the
            live flag, which only powerpc.library's server clears (MOVEC JITCTRL2 bit 30).
        */
        if (__m68k_state->INTF.PPC && far <= INTREQR + 1 && far + size > INTREQR + 1)
            *value |= 0x08ULL << (8 * (far + size - 1 - (INTREQR + 1)));
    }

    if (far == CIAAPRA) {
        if (globals.swap_df0_with_dfx && spoof_df0_id) {
            // DF0 doesn't emit a drive type ID on RDY pin
            // If swapping DF0 with DF1-3 we need to provide this ID so that DF0 continues to function.
            *value = (*value & 0xDF); // Spoof drive id for swapped DF0 by setting RDY low
        }
    }

    if (far == CIABPRB) {
        if (globals.swap_df0_with_dfx) {
            const int SEL0_BITNUM = 3;

            // SEL0 = 0x80, SEL1 = 0x10, SEL2 = 0x20, SEL3 = 0x40
            // If the value for SEL0/SELx differ
            if (((*value >> SEL0_BITNUM) & 1) != ((*value >> (SEL0_BITNUM + globals.swap_df0_with_dfx)) & 1)) {
              // Invert both bits to swap them around
              *value ^= ((1 << SEL0_BITNUM) | (1 << (SEL0_BITNUM + globals.swap_df0_with_dfx)));
            }
        }
    }

    if (far == VPOSR && size == 2)
    {
        if (globals.beamcon0_pal_set) {
            *value &= 0xef00;
        }
        else if (globals.beamcon0_pal_clear) {
            *value |= 0x1000;
        }
    } 

    return 1;
}


/* Amiga bus lock, shared by the m68k and PPC cores (see ps_bus_lock.h) */
struct ps_bus_ticket ps_bus;

int SYSWriteValToAddr(uint64_t value, uint64_t value2, int size, uint64_t far)
{
    if (likely(!globals.ppc_enable))
        return SYSWriteValToAddr_unlocked(value, value2, size, far);

    ps_bus_lock();
    int ret = SYSWriteValToAddr_unlocked(value, value2, size, far);
    ps_bus_unlock();

    return ret;
}

int SYSReadValFromAddr(uint64_t *value, uint64_t *value2, int size, uint64_t far)
{
    if (likely(!globals.ppc_enable))
        return SYSReadValFromAddr_unlocked(value, value2, size, far);

    ps_bus_lock();
    int ret = SYSReadValFromAddr_unlocked(value, value2, size, far);
    ps_bus_unlock();

    return ret;
}

#else

int SYSWriteValToAddr(uint64_t value, uint64_t value2, int size, uint64_t far)
{
    D(kprintf("[JIT:SYS] SYSWriteValToAddr(0x%x, %d, %p)\n", value, size, far));
    
    if (far == globals.debug_port_addr && size == 1) {
        kprintf("%c", value);
        return 1;
    }

    switch(size)
    {
        case 1:
            *(uint8_t*)(far + 0xffffff9000000000) = value;
            break;
        case 2:
            *(uint16_t*)(far + 0xffffff9000000000) = value;
            break;
        case 4:
            *(uint32_t*)(far + 0xffffff9000000000) = value;
            break;
        case 8:
            *(uint64_t*)(far + 0xffffff9000000000) = value;
            break;
        case 16:
            *(uint64_t*)(far + 0xffffff9000000000) = value;
            *(uint64_t*)(far + 0xffffff9000000008) = value2;
            break;
    }

    return 1;
}

int SYSReadValFromAddr(uint64_t *value, uint64_t *value2, int size, uint64_t far)
{
    D(kprintf("[JIT:SYS] SYSReadValFromAddr(%d, %p)\n", size, far));
    
    switch(size)
    {
        case 1:
            *value = *(uint8_t*)(far + 0xffffff9000000000);
            break;
        case 2:
            *value = *(uint16_t*)(far + 0xffffff9000000000);
            break;
        case 4:
            *value = *(uint32_t*)(far + 0xffffff9000000000);
            break;
        case 8:
            *value = *(uint64_t*)(far + 0xffffff9000000000);
            break;
        case 16:
            *value = *(uint64_t*)(far + 0xffffff9000000000);
            *value2 = *(uint64_t*)(far + 0xffffff9000000008);
            break;
    }

    return 1;
}
#endif

#undef D
#define D(x) /* x  */

#define DWARN(x) /* x */

int SYSValidateUnit(uint32_t vector, uint64_t *ctx, uint64_t elr, uint64_t spsr, uint64_t esr, uint64_t far)
{
    (void)vector;
    (void)ctx;
    (void)elr;
    (void)spsr;
    (void)esr;
    struct M68KTranslationUnit *unit;
    uint16_t *m68k_pc;
    uintptr_t corrected_far = far | (0xff00000000000000ULL);    // Fix the topmost bits
    uintptr_t unit_far = corrected_far & ~0x0000001000000000;   // Clear the executable region bit

    /* Adjust far of the M68KTranslationUnit */
    unit_far = unit_far - __builtin_offsetof(struct M68KTranslationUnit, mt_HostCode);

    unit = (void*)unit_far;

    m68k_pc = (void*)(uintptr_t)unit->mt_M68kAddress;

    /* Check the unit. The function will free entry if unit was wrong */
    unit = M68K_VerifyUnit(unit);

    if (unit)
    {
        unit->mt_HostEntryPoint = (void*)corrected_far;
        elr = corrected_far;
        __asm__ volatile("msr ELR_EL1, %0"::"r"(elr));
        return 1;
    }
    else
    {
        unit = M68K_GetTranslationUnit(m68k_pc);
        
        if (unit)
        {
            // Put simple return function to elr
            __asm__ volatile("msr ELR_EL1, %0"::"r"(unit->mt_HostEntryPoint));

            // Avoid short loop path by invalidating the "last m68k PC" counter. That should trigger full search and translation
            __asm__ volatile("mov "CTX_LAST_PC_ASM", %w0"::"r"(0xffffffff));
            return 1;
        }
    }

    return 0;
}

uint32_t get_fpn_as_single(int fpn) {
    uint32_t ret = 0;

    switch (fpn) {
        case 0:  __asm__ volatile("mov %w0,  v0.s[0]":"=r"(ret));   break;
        case 1:  __asm__ volatile("mov %w0,  v1.s[0]":"=r"(ret));   break;
        case 2:  __asm__ volatile("mov %w0,  v2.s[0]":"=r"(ret));   break;
        case 3:  __asm__ volatile("mov %w0,  v3.s[0]":"=r"(ret));   break;
        case 4:  __asm__ volatile("mov %w0,  v4.s[0]":"=r"(ret));   break;
        case 5:  __asm__ volatile("mov %w0,  v5.s[0]":"=r"(ret));   break;
        case 6:  __asm__ volatile("mov %w0,  v6.s[0]":"=r"(ret));   break;
        case 7:  __asm__ volatile("mov %w0,  v7.s[0]":"=r"(ret));   break;
        case 8:  __asm__ volatile("mov %w0,  v8.s[0]":"=r"(ret));   break;
        case 9:  __asm__ volatile("mov %w0,  v9.s[0]":"=r"(ret));   break;
        case 10: __asm__ volatile("mov %w0, v10.s[0]":"=r"(ret));   break;
        case 11: __asm__ volatile("mov %w0, v11.s[0]":"=r"(ret));   break;
        case 12: __asm__ volatile("mov %w0, v12.s[0]":"=r"(ret));   break;
        case 13: __asm__ volatile("mov %w0, v13.s[0]":"=r"(ret));   break;
        case 14: __asm__ volatile("mov %w0, v14.s[0]":"=r"(ret));   break;
        case 15: __asm__ volatile("mov %w0, v15.s[0]":"=r"(ret));   break;
        case 16: __asm__ volatile("mov %w0, v16.s[0]":"=r"(ret));   break;
        case 17: __asm__ volatile("mov %w0, v17.s[0]":"=r"(ret));   break;
        case 18: __asm__ volatile("mov %w0, v18.s[0]":"=r"(ret));   break;
        case 19: __asm__ volatile("mov %w0, v19.s[0]":"=r"(ret));   break;
        case 20: __asm__ volatile("mov %w0, v20.s[0]":"=r"(ret));   break;
        case 21: __asm__ volatile("mov %w0, v21.s[0]":"=r"(ret));   break;
        case 22: __asm__ volatile("mov %w0, v22.s[0]":"=r"(ret));   break;
        case 23: __asm__ volatile("mov %w0, v23.s[0]":"=r"(ret));   break;
        case 24: __asm__ volatile("mov %w0, v24.s[0]":"=r"(ret));   break;
        case 25: __asm__ volatile("mov %w0, v25.s[0]":"=r"(ret));   break;
        case 26: __asm__ volatile("mov %w0, v26.s[0]":"=r"(ret));   break;
        case 27: __asm__ volatile("mov %w0, v27.s[0]":"=r"(ret));   break;
        case 28: __asm__ volatile("mov %w0, v28.s[0]":"=r"(ret));   break;
        case 29: __asm__ volatile("mov %w0, v29.s[0]":"=r"(ret));   break;
        case 30: __asm__ volatile("mov %w0, v30.s[0]":"=r"(ret));   break;
        case 31: __asm__ volatile("mov %w0, v31.s[0]":"=r"(ret));   break;
        default:
            break;
    }

    return ret;
}

uint64_t get_fpn_as_double(int fpn) {
    uint64_t ret = 0;

    switch (fpn) {
        case 0:  __asm__ volatile("mov %0,  v0.d[0]":"=r"(ret));    break;
        case 1:  __asm__ volatile("mov %0,  v1.d[0]":"=r"(ret));    break;
        case 2:  __asm__ volatile("mov %0,  v2.d[0]":"=r"(ret));    break;
        case 3:  __asm__ volatile("mov %0,  v3.d[0]":"=r"(ret));    break;
        case 4:  __asm__ volatile("mov %0,  v4.d[0]":"=r"(ret));    break;
        case 5:  __asm__ volatile("mov %0,  v5.d[0]":"=r"(ret));    break;
        case 6:  __asm__ volatile("mov %0,  v6.d[0]":"=r"(ret));    break;
        case 7:  __asm__ volatile("mov %0,  v7.d[0]":"=r"(ret));    break;
        case 8:  __asm__ volatile("mov %0,  v8.d[0]":"=r"(ret));    break;
        case 9:  __asm__ volatile("mov %0,  v9.d[0]":"=r"(ret));    break;
        case 10: __asm__ volatile("mov %0, v10.d[0]":"=r"(ret));    break;
        case 11: __asm__ volatile("mov %0, v11.d[0]":"=r"(ret));    break;
        case 12: __asm__ volatile("mov %0, v12.d[0]":"=r"(ret));    break;
        case 13: __asm__ volatile("mov %0, v13.d[0]":"=r"(ret));    break;
        case 14: __asm__ volatile("mov %0, v14.d[0]":"=r"(ret));    break;
        case 15: __asm__ volatile("mov %0, v15.d[0]":"=r"(ret));    break;
        case 16: __asm__ volatile("mov %0, v16.d[0]":"=r"(ret));    break;
        case 17: __asm__ volatile("mov %0, v17.d[0]":"=r"(ret));    break;
        case 18: __asm__ volatile("mov %0, v18.d[0]":"=r"(ret));    break;
        case 19: __asm__ volatile("mov %0, v19.d[0]":"=r"(ret));    break;
        case 20: __asm__ volatile("mov %0, v20.d[0]":"=r"(ret));    break;
        case 21: __asm__ volatile("mov %0, v21.d[0]":"=r"(ret));    break;
        case 22: __asm__ volatile("mov %0, v22.d[0]":"=r"(ret));    break;
        case 23: __asm__ volatile("mov %0, v23.d[0]":"=r"(ret));    break;
        case 24: __asm__ volatile("mov %0, v24.d[0]":"=r"(ret));    break;
        case 25: __asm__ volatile("mov %0, v25.d[0]":"=r"(ret));    break;
        case 26: __asm__ volatile("mov %0, v26.d[0]":"=r"(ret));    break;
        case 27: __asm__ volatile("mov %0, v27.d[0]":"=r"(ret));    break;
        case 28: __asm__ volatile("mov %0, v28.d[0]":"=r"(ret));    break;
        case 29: __asm__ volatile("mov %0, v29.d[0]":"=r"(ret));    break;
        case 30: __asm__ volatile("mov %0, v30.d[0]":"=r"(ret));    break;
        case 31: __asm__ volatile("mov %0, v31.d[0]":"=r"(ret));    break;

        default:
            break;
    }

    return ret;
}

void set_fpn_as_single(int fpn, uint32_t value) {

    switch (fpn) {
        case 0:  __asm__ volatile("mov  v0.s[0], %w0"::"r"(value)); break;
        case 1:  __asm__ volatile("mov  v1.s[0], %w0"::"r"(value)); break;
        case 2:  __asm__ volatile("mov  v2.s[0], %w0"::"r"(value)); break;
        case 3:  __asm__ volatile("mov  v3.s[0], %w0"::"r"(value)); break;
        case 4:  __asm__ volatile("mov  v4.s[0], %w0"::"r"(value)); break;
        case 5:  __asm__ volatile("mov  v5.s[0], %w0"::"r"(value)); break;
        case 6:  __asm__ volatile("mov  v6.s[0], %w0"::"r"(value)); break;
        case 7:  __asm__ volatile("mov  v7.s[0], %w0"::"r"(value)); break;
        case 8:  __asm__ volatile("mov  v8.s[0], %w0"::"r"(value)); break;
        case 9:  __asm__ volatile("mov  v9.s[0], %w0"::"r"(value)); break;
        case 10: __asm__ volatile("mov v10.s[0], %w0"::"r"(value)); break;
        case 11: __asm__ volatile("mov v11.s[0], %w0"::"r"(value)); break;
        case 12: __asm__ volatile("mov v12.s[0], %w0"::"r"(value)); break;
        case 13: __asm__ volatile("mov v13.s[0], %w0"::"r"(value)); break;
        case 14: __asm__ volatile("mov v14.s[0], %w0"::"r"(value)); break;
        case 15: __asm__ volatile("mov v15.s[0], %w0"::"r"(value)); break;
        case 16: __asm__ volatile("mov v16.s[0], %w0"::"r"(value)); break;
        case 17: __asm__ volatile("mov v17.s[0], %w0"::"r"(value)); break;
        case 18: __asm__ volatile("mov v18.s[0], %w0"::"r"(value)); break;
        case 19: __asm__ volatile("mov v19.s[0], %w0"::"r"(value)); break;
        case 20: __asm__ volatile("mov v20.s[0], %w0"::"r"(value)); break;
        case 21: __asm__ volatile("mov v21.s[0], %w0"::"r"(value)); break;
        case 22: __asm__ volatile("mov v22.s[0], %w0"::"r"(value)); break;
        case 23: __asm__ volatile("mov v23.s[0], %w0"::"r"(value)); break;
        case 24: __asm__ volatile("mov v24.s[0], %w0"::"r"(value)); break;
        case 25: __asm__ volatile("mov v25.s[0], %w0"::"r"(value)); break;
        case 26: __asm__ volatile("mov v26.s[0], %w0"::"r"(value)); break;
        case 27: __asm__ volatile("mov v27.s[0], %w0"::"r"(value)); break;
        case 28: __asm__ volatile("mov v28.s[0], %w0"::"r"(value)); break;
        case 29: __asm__ volatile("mov v29.s[0], %w0"::"r"(value)); break;
        case 30: __asm__ volatile("mov v30.s[0], %w0"::"r"(value)); break;
        case 31: __asm__ volatile("mov v31.s[0], %w0"::"r"(value)); break;
        default:
            break;
    }
}

void set_fpn_as_double(int fpn, uint64_t value) {

    switch (fpn) {
        case 0:  __asm__ volatile("mov  v0.d[0], %0"::"r"(value));  break;
        case 1:  __asm__ volatile("mov  v1.d[0], %0"::"r"(value));  break;
        case 2:  __asm__ volatile("mov  v2.d[0], %0"::"r"(value));  break;
        case 3:  __asm__ volatile("mov  v3.d[0], %0"::"r"(value));  break;
        case 4:  __asm__ volatile("mov  v4.d[0], %0"::"r"(value));  break;
        case 5:  __asm__ volatile("mov  v5.d[0], %0"::"r"(value));  break;
        case 6:  __asm__ volatile("mov  v6.d[0], %0"::"r"(value));  break;
        case 7:  __asm__ volatile("mov  v7.d[0], %0"::"r"(value));  break;
        case 8:  __asm__ volatile("mov  v8.d[0], %0"::"r"(value));  break;
        case 9:  __asm__ volatile("mov  v9.d[0], %0"::"r"(value));  break;
        case 10: __asm__ volatile("mov v10.d[0], %0"::"r"(value));  break;
        case 11: __asm__ volatile("mov v11.d[0], %0"::"r"(value));  break;
        case 12: __asm__ volatile("mov v12.d[0], %0"::"r"(value));  break;
        case 13: __asm__ volatile("mov v13.d[0], %0"::"r"(value));  break;
        case 14: __asm__ volatile("mov v14.d[0], %0"::"r"(value));  break;
        case 15: __asm__ volatile("mov v15.d[0], %0"::"r"(value));  break;
        case 16: __asm__ volatile("mov v16.d[0], %0"::"r"(value));  break;
        case 17: __asm__ volatile("mov v17.d[0], %0"::"r"(value));  break;
        case 18: __asm__ volatile("mov v18.d[0], %0"::"r"(value));  break;
        case 19: __asm__ volatile("mov v19.d[0], %0"::"r"(value));  break;
        case 20: __asm__ volatile("mov v20.d[0], %0"::"r"(value));  break;
        case 21: __asm__ volatile("mov v21.d[0], %0"::"r"(value));  break;
        case 22: __asm__ volatile("mov v22.d[0], %0"::"r"(value));  break;
        case 23: __asm__ volatile("mov v23.d[0], %0"::"r"(value));  break;
        case 24: __asm__ volatile("mov v24.d[0], %0"::"r"(value));  break;
        case 25: __asm__ volatile("mov v25.d[0], %0"::"r"(value));  break;
        case 26: __asm__ volatile("mov v26.d[0], %0"::"r"(value));  break;
        case 27: __asm__ volatile("mov v27.d[0], %0"::"r"(value));  break;
        case 28: __asm__ volatile("mov v28.d[0], %0"::"r"(value));  break;
        case 29: __asm__ volatile("mov v29.d[0], %0"::"r"(value));  break;
        case 30: __asm__ volatile("mov v30.d[0], %0"::"r"(value));  break;
        case 31: __asm__ volatile("mov v31.d[0], %0"::"r"(value));  break;
        default:
            break;
    }
}


static inline void SYSPutValueToReg(uint64_t value, uint8_t regNr, uint64_t *ctx)
{
#if FULL_CONTEXT
    ctx[regNr] = value;
#else
    switch(regNr)
    {
        case 19:
            __asm__ volatile("mov x19, %0"::"r"(value));
            break;
        case 20:
            __asm__ volatile("mov x20, %0"::"r"(value));
            break;
        case 21:
            __asm__ volatile("mov x21, %0"::"r"(value));
            break;
        case 22:
            __asm__ volatile("mov x22, %0"::"r"(value));
            break;
        case 23:
            __asm__ volatile("mov x23, %0"::"r"(value));
            break;
        case 24:
            __asm__ volatile("mov x24, %0"::"r"(value));
            break;
        case 25:
            __asm__ volatile("mov x25, %0"::"r"(value));
            break;
        case 26:
            __asm__ volatile("mov x26, %0"::"r"(value));
            break;
        case 27:
            __asm__ volatile("mov x27, %0"::"r"(value));
            break;
        case 28:
            __asm__ volatile("mov x28, %0"::"r"(value));
            break;
        case 29:
            __asm__ volatile("mov x29, %0"::"r"(value));
            break;
        default:
            ctx[REGMAP[regNr]] = value;
            break;
    }
#endif
}

static inline uint64_t SYSGetValueFromReg(uint8_t regNr, uint64_t *ctx)
{
    uint64_t value;
#if FULL_CONTEXT
    value = ctx[regNr];
#else
    switch(regNr)
    {
        case 19:
            __asm__ volatile("mov %0, x19":"=r"(value));
            break;
        case 20:
            __asm__ volatile("mov %0, x20":"=r"(value));
            break;
        case 21:
            __asm__ volatile("mov %0, x21":"=r"(value));
            break;
        case 22:
            __asm__ volatile("mov %0, x22":"=r"(value));
            break;
        case 23:
            __asm__ volatile("mov %0, x23":"=r"(value));
            break;
        case 24:
            __asm__ volatile("mov %0, x24":"=r"(value));
            break;
        case 25:
            __asm__ volatile("mov %0, x25":"=r"(value));
            break;
        case 26:
            __asm__ volatile("mov %0, x26":"=r"(value));
            break;
        case 27:
            __asm__ volatile("mov %0, x27":"=r"(value));
            break;
        case 28:
            __asm__ volatile("mov %0, x28":"=r"(value));
            break;
        case 29:
            __asm__ volatile("mov %0, x29":"=r"(value));
            break;
        default:
            value = ctx[REGMAP[regNr]];
            break;
    }
#endif
    return value;
}

int SYSPageFaultWriteHandler(uint32_t vector, uint64_t *ctx, uint64_t elr, uint64_t spsr, uint64_t esr, uint64_t far)
{
    int handled = 0;
    int size = 0;
    uint64_t value = 0;
    uint32_t opcode = LE32(*(uint32_t *)elr);
    (void)vector;
    (void)spsr;

    if (esr & (1 << 24))
    {
        kprintf("PageFault with valid instruction syndrome: %08x\n", esr);
    }

    size = getOPsize(opcode);

    D(kprintf("[JIT:SYS] Fage fault: opcode %08x, %s %p size %d\n", opcode, "write to", far, size));

    /**** MISC ****/
    if ((opcode & 0xffffffe0) == 0xd50b7e20)
    {
        /* Cache flushes on PiStorm-mapped region, ignore */
        handled = 1;
    }
    /**** Floating point stores ****/
    /* STUR */
    if ((opcode & 0xbfe00c00) == 0xbc000000)
    {
        if (size == 8)
        {
            value = get_fpn_as_double(opcode & 31);
        }
        else
        {
            value = get_fpn_as_single(opcode & 31);
        }
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        ptr += ((int16_t)(opcode >> 5)) >> 7;

        handled = SYSWriteValToAddr(value, 0, size, ptr);
    }
    /* STS/STD post- and pre-index*/
    else if ((opcode & 0xbfe00400) == 0xbc000400)
    {
        int pre_index = opcode & 0x800;
        if (size == 8)
        {
            value = get_fpn_as_double(opcode & 31);
        }
        else
        {
            value = get_fpn_as_single(opcode & 31);
        }
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        int16_t offset = ((int16_t)(opcode >> 5)) >> 7;

        // Pre-index?
        if (pre_index) ptr += offset;
        
        handled = SYSWriteValToAddr(value, 0, size, ptr);

        if (!pre_index) ptr += offset;

        SYSPutValueToReg(ptr, (opcode >> 5) & 31, ctx);
    }
    /* STS/STD unsigned offset */
    else if ((opcode & 0xbfc00000) == 0xbd000000)
    {
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);

        if (size == 8)
        {
            value = get_fpn_as_double(opcode & 31);
        }
        else
        {
            value = get_fpn_as_single(opcode & 31);
        }

        ptr += ((opcode >> 10) & 0xfff) * size;

        handled = SYSWriteValToAddr(value, 0, size, ptr);
    }
    /* STS/STD reg */
    else if ((opcode & 0xbfe04c00) == 0xbc204800)
    {
        int option = (opcode >> 13) & 7;
        int s = (opcode & 0x1000);

        if (size == 8)
        {
            value = get_fpn_as_double(opcode & 31);
        }
        else
        {
            value = get_fpn_as_single(opcode & 31);
        }

        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        uint64_t rm = SYSGetValueFromReg((opcode >> 16) & 31, ctx);

        switch (option)
        {
            case 0b010: // UXTW
                rm &= 0xffffffffULL;
                break;
            case 0b110: // SXTW
                if (rm & 0x80000000)
                    rm |= 0xffffffff00000000ULL;
                else
                    rm &= 0x00000000ffffffffULL;
                break;
        }

        if (s)
        {
            if (size == 4)
                rm <<= 2;
            else
                rm <<= 3;
        }

        handled = SYSWriteValToAddr(value, 0, size, ptr + rm);
    }
    /**** Integer stores ****/
    /* STUR */
    else if ((opcode & 0x3fe00c00) == 0x38000000)
    {   
        if ((opcode & 31) == 31)
            value = 0;
        else
            value = SYSGetValueFromReg(opcode & 31, ctx);

        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        ptr += ((int16_t)(opcode >> 5)) >> 7;

        handled = SYSWriteValToAddr(value, 0, size, ptr);
    }
    /* STR immediate post-/pre-index */
    else if ((opcode & 0x3fe00400) == 0x38000400)
    {
        int pre_index = opcode & 0x800;
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        int16_t offset = ((int16_t)(opcode >> 5)) >> 7;

        // Pre-index?
        if (pre_index) 
        {
            ptr += offset;
        }

        if ((opcode & 31) == 31)
            value = 0;
        else
            value = SYSGetValueFromReg(opcode & 31, ctx);
        
        handled = SYSWriteValToAddr(value, 0, size, ptr);
        
        if (!pre_index) 
        {
            ptr += offset;
        }

        SYSPutValueToReg(ptr, (opcode >> 5) & 31, ctx);
    }
    /* STR unsigned offset */
    else if ((opcode & 0x3fc00000) == 0x39000000)
    {
        if ((opcode & 31) == 31)
            value = 0;
        else
            value = SYSGetValueFromReg(opcode & 31, ctx);

        uint16_t offset = ((opcode >> 10) & 0xfff) * size;
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);

        handled = SYSWriteValToAddr(value, 0, size, ptr + offset);
    }
    /* STR register */
    else if ((opcode & 0x3fe00c00) == 0x38200800)
    {
        if ((opcode & 31) == 31)
            value = 0;
        else
            value = SYSGetValueFromReg(opcode & 31, ctx);

        int option = (opcode >> 13) & 7;
        int s = (opcode & 0x1000);

        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        uint64_t rm = SYSGetValueFromReg((opcode >> 16) & 31, ctx);

        switch (option)
        {
            case 0b010: // UXTW
                rm &= 0xffffffffULL;
                break;
            case 0b110: // SXTW
                if (rm & 0x80000000)
                    rm |= 0xffffffff00000000ULL;
                else
                    rm &= 0x00000000ffffffffULL;
                break;
        }

        if (s)
        {
            switch(size)
            {
                case 2:
                    rm <<= 1;
                    break;
                case 4:
                    rm <<= 2;
                    break;
                case 8:
                    rm <<= 3;
                    break;
            }
        }

        handled = SYSWriteValToAddr(value, 0, size, ptr + rm);
    }
    /* ST(L)XR register - no exclusive in this case!!! But m68k bus does not support it anyway */
    else if ((opcode & 0x3fe07c00) == 0x08007c00)
    {
        if ((opcode & 31) == 31)
            value = 0;
        else
            value = SYSGetValueFromReg(opcode & 31, ctx);

        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);

        // Mark the store as successful
        SYSPutValueToReg(0, (opcode >> 16) & 31, ctx);

        handled = SYSWriteValToAddr(value, 0, size, ptr);
    }
    /* STP */
    else if ((opcode & 0x7fc00000) == 0x29000000)
    {
        if (opcode & 0x80000000)
            size = 8;
        else
            size = 4;

        int16_t offset = size * (((int16_t)(opcode >> 6)) >> 9);
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        
        ptr += offset;

        if (size == 4)
        {
            if ((opcode & 31) == 31)
                value = 0;
            else
                value = SYSGetValueFromReg(opcode & 31, ctx);

            value <<= 32;

            if (((opcode >> 10) & 31) != 31)
                value |= (SYSGetValueFromReg((opcode >> 10) & 31, ctx)) & 0xFFFFFFFFULL;

            handled = SYSWriteValToAddr(value, 0, 8, ptr);
        }
        else
        {
            uint128_t v;
            
            if ((opcode & 31) == 31)
                v.hi = 0;
            else
                v.hi = SYSGetValueFromReg(opcode & 31, ctx);

            if (((opcode >> 10) & 31) == 31)
                v.lo = 0;
            else
                v.lo = SYSGetValueFromReg((opcode >> 10) & 31, ctx);

            handled = SYSWriteValToAddr(v.hi, v.lo, 16, ptr);
        }
    }
    /* STP post index */
    else if ((opcode & 0x7fc00000) == 0x28800000)
    {
        int16_t offset = ((int16_t)(opcode >> 6)) >> 9;
        if (opcode & 0x80000000)
            size = 8;
        else
            size = 4;

        offset *= size;
    
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);

        if (size == 4)
        {
            if ((opcode & 31) == 31)
                value = 0;
            else
                value = SYSGetValueFromReg(opcode & 31, ctx);

            value <<= 32;

            if (((opcode >> 10) & 31) != 31)
                value |= (SYSGetValueFromReg((opcode >> 10) & 31, ctx)) & 0xFFFFFFFFULL;

            handled = SYSWriteValToAddr(value, 0, 8, ptr);
        }
        else
        {
            uint128_t v;
            
            if ((opcode & 31) == 31)
                v.hi = 0;
            else
                v.hi = SYSGetValueFromReg(opcode & 31, ctx);

            if (((opcode >> 10) & 31) == 31)
                v.lo = 0;
            else
                v.lo = SYSGetValueFromReg((opcode >> 10) & 31, ctx);

            handled = SYSWriteValToAddr(v.hi, v.lo, 16, ptr);
        }
        SYSPutValueToReg(ptr + offset, (opcode >> 5) & 31, ctx);
    }
    /* STP pre index */
    else if ((opcode & 0x7fc00000) == 0x29800000)
    {
        int16_t offset = ((int16_t)(opcode >> 6)) >> 9;
        if (opcode & 0x80000000)
            size = 8;
        else
            size = 4;

        offset *= size;
        
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        ptr += offset;
        
        if (size == 4)
        {
            if ((opcode & 31) == 31)
                value = 0;
            else
                value = SYSGetValueFromReg(opcode & 31, ctx);

            value <<= 32;

            if (((opcode >> 10) & 31) != 31)
                value |= (SYSGetValueFromReg((opcode >> 10) & 31, ctx)) & 0xFFFFFFFFULL;

            handled = SYSWriteValToAddr(value, 0, 8, ptr);
        }
        else
        {
            uint128_t v;
            
            if ((opcode & 31) == 31)
                v.hi = 0;
            else
                v.hi = SYSGetValueFromReg(opcode & 31, ctx);

            if (((opcode >> 10) & 31) == 31)
                v.lo = 0;
            else
                v.lo = SYSGetValueFromReg((opcode >> 10) & 31, ctx);

            handled = SYSWriteValToAddr(v.hi, v.lo, 16, ptr);
        }
        SYSPutValueToReg(ptr, (opcode >> 5) & 31, ctx);
    }

    if (!handled)
    {    
        kprintf("[JIT:SYS] Unhandled page fault: opcode %08x, write to %p\n", opcode, far);
    }

    elr += 4;
    __asm__ volatile("msr ELR_EL1, %0"::"r"(elr));

    return handled;
}


int SYSPageFaultReadHandler(uint32_t vector, uint64_t *ctx, uint64_t elr, uint64_t spsr, uint64_t esr, uint64_t far)
{
    int handled = 0;
    int size = 0;
    uint64_t value = 0;
    uint32_t opcode = LE32(*(uint32_t *)elr);
    (void)vector;
    (void)spsr;

    if (esr & (1 << 24))
    {
        kprintf("PageFault with valid instruction syndrome: %08x\n", esr);
    }

    size = getOPsize(opcode);

    D(kprintf("[JIT:SYS] Fage fault: opcode %08x, %s %p size %d\n", opcode, "read from", far, size));

    /**** Floating point loads ****/
    /* FLDS */
    if ((opcode & 0xfee00c00) == 0xbc400000)
    {
        handled = SYSReadValFromAddr(&value, NULL, 4, far);
        if (handled)
        {
            set_fpn_as_single(opcode & 31, value);
        }
    }
    /* FLDS unsigned offset */
    else if ((opcode & 0xff400000) == 0xbd400000)
    {
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        ptr += ((opcode >> 10) & 0xfff) * 4;

        handled = SYSReadValFromAddr(&value, NULL, 4, ptr);
        if (handled)
        {
            set_fpn_as_single(opcode & 31, value);
        }
    }
    /* FLDS pre-index */
    else if ((opcode & 0xfee00c00) == 0xbc400400)
    {
        int16_t offset = ((int16_t)(opcode >> 5)) >> 7;
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);

        ptr += offset;

        handled = SYSReadValFromAddr(&value, NULL, 4, ptr);
        if (handled)
        {
            set_fpn_as_single(opcode & 31, value);
            SYSPutValueToReg(ptr, (opcode >> 5) & 31, ctx);
        }
    }
    /* FLDS post-index */
    else if ((opcode & 0xfee00c00) == 0xbc400c00)
    {
        int16_t offset = ((int16_t)(opcode >> 5)) >> 7;
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);

        handled = SYSReadValFromAddr(&value, NULL, 4, ptr);
        if (handled)
        {
            set_fpn_as_single(opcode & 31, value);
            SYSPutValueToReg(ptr + offset, (opcode >> 5) & 31, ctx);
        }
    }
    /* FLDD */
    else if ((opcode & 0xfee00c00) == 0xfc400000)
    {
        handled = SYSReadValFromAddr(&value, NULL, 8, far);
        if (handled)
        {
            set_fpn_as_double(opcode & 31, value);
        }
    }
    /* FLDD unsigned offset */
    else if ((opcode & 0xff400000) == 0xfd400000)
    {
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        ptr += ((opcode >> 10) & 0xfff) * 8;

        handled = SYSReadValFromAddr(&value, NULL, 8, ptr);
        if (handled)
        {
            set_fpn_as_double(opcode & 31, value);
        }
    }
    /* FLDD reg offset */
    else if ((opcode & 0xfee00c00) == 0xfc600800)
    {
        handled = SYSReadValFromAddr(&value, NULL, 8, far);
        if (handled)
        {
            set_fpn_as_double(opcode & 31, value);
        }
    }
    /* FLDD pre-index */
    else if ((opcode & 0xfee00c00) == 0xfc400400)
    {
        int16_t offset = ((int16_t)(opcode >> 5)) >> 7;
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);

        ptr += offset;

        handled = SYSReadValFromAddr(&value, NULL, 8, ptr);
        if (handled)
        {
            set_fpn_as_double(opcode & 31, value);
            SYSPutValueToReg(ptr, (opcode >> 5) & 31, ctx);
        }
    }
    /* FLDD post-index */
    else if ((opcode & 0xfee00c00) == 0xfc400c00)
    {
        int16_t offset = ((int16_t)(opcode >> 5)) >> 7;
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);

        handled = SYSReadValFromAddr(&value, NULL, 8, ptr);
        if (handled)
        {
            set_fpn_as_double(opcode & 31, value);
            SYSPutValueToReg(ptr + offset, (opcode >> 5) & 31, ctx);
        }
    }
    /**** Integer loads ****/
    /* LDP */
    else if ((opcode & 0x7fc00000) == 0x29400000)
    {
        if (opcode & 0x80000000)
            size = 8;
        else
            size = 4;

        int16_t offset = size * (((int16_t)(opcode >> 6)) >> 9);
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        
        ptr += offset;

        if (size == 4)
        {
            uint64_t tmp;
            handled = SYSReadValFromAddr(&tmp, NULL, 8, ptr);
            if (handled) {
                SYSPutValueToReg(tmp >> 32, opcode & 31, ctx);
                SYSPutValueToReg(tmp & 0xffffffffULL, (opcode >> 10) & 31, ctx);
            }
        }
        else
        {
            uint64_t tmp1, tmp2;
            handled = SYSReadValFromAddr(&tmp1, &tmp2, 16, ptr);

            if (handled) {
                SYSPutValueToReg(tmp1, opcode & 31, ctx);
                SYSPutValueToReg(tmp2, (opcode >> 10) & 31, ctx);
            }
        }
    }
    /* LDP post- and pre-index */
    else if ((opcode & 0x7ec00000) == 0x28c00000)
    {
        int16_t offset = ((int16_t)(opcode >> 6)) >> 9;
        if (opcode & 0x80000000)
            size = 8;
        else
            size = 4;

        offset *= size;

        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);

        if (opcode & 0x01000000) {
            far = ptr + offset; 
        }
        else
        {
            far = ptr;
        }

        if (size == 4)
        {
            uint64_t tmp;
            handled = SYSReadValFromAddr(&tmp, NULL, 8, far);
            if (handled) {
                SYSPutValueToReg(tmp >> 32, opcode & 31, ctx);
                SYSPutValueToReg(tmp & 0xffffffffULL, (opcode >> 10) & 31, ctx);
            }
        }
        else
        {
            uint64_t tmp1, tmp2;
            handled = SYSReadValFromAddr(&tmp1, &tmp2, 16, far);

            if (handled) {
                SYSPutValueToReg(tmp1, opcode & 31, ctx);
                SYSPutValueToReg(tmp2, (opcode >> 10) & 31, ctx);
            }
        }
            
        SYSPutValueToReg(ptr + offset, (opcode >> 5) & 31, ctx);
    }
    /* LDPSW */
    else if ((opcode & 0xffc00000) == 0x69400000)
    {
        size = 4;
        
        int16_t offset = size * (((int16_t)(opcode >> 6)) >> 9);
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        
        ptr += offset;

        uint64_t tmp;
        handled = SYSReadValFromAddr(&tmp, NULL, 2 * size, ptr);

        if (handled) {
            uint64_t tmp1, tmp2;

            tmp1 = tmp >> 32;
            if (tmp1 & 0x80000000)
                tmp1 |= 0xffffffff00000000ULL;

            SYSPutValueToReg(tmp1, opcode & 31, ctx);

            tmp2 = tmp & 0xffffffffULL;
            if (tmp2 & 0x80000000)
                tmp2 |= 0xffffffff00000000ULL;

            SYSPutValueToReg(tmp2, (opcode >> 10) & 31, ctx);
        }
    }
    /* LDPSW post index */
    else if ((opcode & 0xffc00000) == 0x68c00000)
    {
        int16_t offset = ((int16_t)(opcode >> 6)) >> 9;
        size = 4;
        offset *= size;
        
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);

        uint64_t tmp;
        handled = SYSReadValFromAddr(&tmp, NULL, 2 * size, ptr);

        if (handled) {
            uint64_t tmp1, tmp2;

            tmp1 = tmp >> 32;
            if (tmp1 & 0x80000000)
                tmp1 |= 0xffffffff00000000ULL;

            SYSPutValueToReg(tmp1, opcode & 31, ctx);

            tmp2 = tmp & 0xffffffffULL;
            if (tmp2 & 0x80000000)
                tmp2 |= 0xffffffff00000000ULL;

            SYSPutValueToReg(tmp2, (opcode >> 10) & 31, ctx);
        }

        SYSPutValueToReg(ptr + offset, (opcode >> 5) & 31, ctx);
    }
    /* LDPSW pre index */
    else if ((opcode & 0xffc00000) == 0x69c00000)
    {
        int16_t offset = ((int16_t)(opcode >> 6)) >> 9;
        size = 4;
        offset *= size;

        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        ptr += offset;

        uint64_t tmp;
        handled = SYSReadValFromAddr(&tmp, NULL, 2 * size, ptr);

        if (handled) {
            uint64_t tmp1, tmp2;

            tmp1 = tmp >> 32;
            if (tmp1 & 0x80000000)
                tmp1 |= 0xffffffff00000000ULL;

            SYSPutValueToReg(tmp1, opcode & 31, ctx);

            tmp2 = tmp & 0xffffffffULL;
            if (tmp2 & 0x80000000)
                tmp2 |= 0xffffffff00000000ULL;

            SYSPutValueToReg(tmp2, (opcode >> 10) & 31, ctx);
        }

        SYSPutValueToReg(ptr, (opcode >> 5) & 31, ctx);
    }
    /* LDR (literal) */
    else if ((opcode & 0xbf000000) == 0x18000000 || (opcode & 0xff000000) == 0x98000000)
    {
        uint64_t tmp;
        int sext = 0;
        if (opcode & 0x40000000)
            size = 8;
        else
            size = 4;
        if (opcode & 0x80000000)
            sext = 1;
        
        handled = SYSReadValFromAddr(&tmp, NULL, size, far);
        if (handled & sext) {
            if (tmp & 0x80000000)
                tmp |= 0xffffffff00000000ULL;
            SYSPutValueToReg(tmp, opcode & 31, ctx);
        }
    }
    /* LDR register */
    else if ((opcode & 0x3fe00c00) == 0x38600800)
    {
        int option = (opcode >> 13) & 7;
        int s = (opcode & 0x1000);

        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        uint64_t rm = SYSGetValueFromReg((opcode >> 16) & 31, ctx);

        switch (option)
        {
            case 0b010: // UXTW
                rm &= 0xffffffffULL;
                break;
            case 0b110: // SXTW
                if (rm & 0x80000000)
                    rm |= 0xffffffff00000000ULL;
                else
                    rm &= 0x00000000ffffffffULL;
                break;
        }

        if (s)
        {
            switch(size)
            {
                case 2:
                    rm <<= 1;
                    break;
                case 4:
                    rm <<= 2;
                    break;
                case 8:
                    rm <<= 3;
                    break;
            }
        }

        ptr += rm;
        
        uint64_t tmp = 0;

        handled = SYSReadValFromAddr(&tmp, NULL, size, ptr);
        if (handled) {
            SYSPutValueToReg(tmp, opcode & 31, ctx);
        }
    }
    /* LD(A)XR register - no exclusive in this case!!! But m68k bus does not support it anyway */
    else if ((opcode & 0x3fff7c00) == 0x085f7c00)
    {
        uint64_t tmp = 0;
        handled = SYSReadValFromAddr(&tmp, NULL, size, far);
        if (handled) {
            SYSPutValueToReg(tmp, opcode & 31, ctx);
        }
    }
    /* LDR immediate */
    else if ((opcode & 0x3fc00000) == 0x39400000)
    {
        uint64_t offset = (opcode >> 10) & 0xfff;
        offset *= size;

        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        ptr += offset;

        uint64_t tmp = 0;
        handled = SYSReadValFromAddr(&tmp, NULL, size, ptr);
        if (handled) {
            SYSPutValueToReg(tmp, opcode & 31, ctx);
        }
    }
    /* LDUR(B/W) */
    else if ((opcode & 0x3fe00c00) == 0x38400000)
    {
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        ptr += ((int16_t)(opcode >> 5)) >> 7;

        uint64_t tmp = 0;
        handled = SYSReadValFromAddr(&tmp, NULL, size, ptr);
        if (handled) {
            SYSPutValueToReg(tmp, opcode & 31, ctx);
        }
    }
    /* LDR immediate, post- and pre-index */
    else if ((opcode & 0x3fe00400) == 0x38400400)
    {
        int64_t offset = ((int16_t)(opcode >> 5)) >> 7;
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        if (opcode & (1 << 11 ))
        {
            far = ptr + offset;
        }
        else
        {
            far = ptr;
        }
        
        uint64_t tmp = 0;
        handled = SYSReadValFromAddr(&tmp, NULL, size, far);
        
        if (handled) {
            SYSPutValueToReg(tmp, opcode & 31, ctx);
            SYSPutValueToReg(ptr + offset, (opcode >> 5) & 31, ctx);
        }
    }
    /* LDRSW/LDRSB/LDRSH register */
    else if ((opcode & 0x3fa00c00) == 0x38a00800)
    {
        int sext64 = 1;
        if (opcode & (1 << 22))
            sext64 = 0;
        
        int option = (opcode >> 13) & 7;
        int s = (opcode & 0x1000);

        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        uint64_t rm = SYSGetValueFromReg((opcode >> 16) & 31, ctx);

        switch (option)
        {
            case 0b010: // UXTW
                rm &= 0xffffffffULL;
                break;
            case 0b110: // SXTW
                if (rm & 0x80000000)
                    rm |= 0xffffffff00000000ULL;
                else
                    rm &= 0x00000000ffffffffULL;
                break;
        }

        if (s)
        {
            switch(size)
            {
                case 2:
                    rm <<= 1;
                    break;
                case 4:
                    rm <<= 2;
                    break;
                case 8:
                    rm <<= 3;
                    break;
            }
        }

        ptr += rm;

        uint64_t tmp = 0;

        handled = SYSReadValFromAddr(&tmp, NULL, size, ptr);
        if (handled) {
            int sext = 0;
            switch (size)
            {
                case 1:
                    sext = tmp & 0x80;
                    if (sext) tmp |= 0xffffff00;
                    break;
                case 2:
                    sext = tmp & 0x8000;
                    if (sext) tmp |= 0xffff0000;
                    break;
                case 4:
                    sext = tmp & 0x80000000;
                    break;
            }

            if (sext && sext64) {
                tmp |= 0xffffffff00000000ULL;
            }

            SYSPutValueToReg(tmp, opcode & 31, ctx);
        }
    }
    /* LDRSW/LDRSB/LDRSH immediate */
    else if ((opcode & 0x3f800000) == 0x39800000)
    {
        int sext64 = 1;
        if (opcode & (1 << 22))
            sext64 = 0;
        
        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        ptr += ((opcode >> 10) & 0xfff) * size;

        uint64_t tmp = 0;
        handled = SYSReadValFromAddr(&tmp, NULL, size, ptr);
        if (handled) {
            int sext = 0;
            switch (size)
            {
                case 1:
                    sext = tmp & 0x80;
                    if (sext) tmp |= 0xffffff00;
                    break;
                case 2:
                    sext = tmp & 0x8000;
                    if (sext) tmp |= 0xffff0000;
                    break;
                case 4:
                    sext = tmp & 0x80000000;
                    break;
            }

            if (sext && sext64) {
                tmp |= 0xffffffff00000000ULL;
            }

            SYSPutValueToReg(tmp, opcode & 31, ctx);
        }
    }
    /* LDURSW/LDURSB/LDURSH immediate */
    else if ((opcode & 0x3fa00c00) == 0x38800000)
    {
        int sext64 = 1;
        if (opcode & (1 << 22))
            sext64 = 0;

        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);
        ptr += ((int16_t)(opcode >> 5)) >> 7;

        uint64_t tmp = 0;
        handled = SYSReadValFromAddr(&tmp, NULL, size, ptr);
        if (handled) {
            int sext = 0;
            switch (size)
            {
                case 1:
                    sext = tmp & 0x80;
                    if (sext) tmp |= 0xffffff00;
                    break;
                case 2:
                    sext = tmp & 0x8000;
                    if (sext) tmp |= 0xffff0000;
                    break;
                case 4:
                    sext = tmp & 0x80000000;
                    break;
            }

            if (sext && sext64) {
                tmp |= 0xffffffff00000000ULL;
            }

            SYSPutValueToReg(tmp, opcode & 31, ctx);
        }
    }
    /* LDRSW/LDRSB/LDRSH post- and pre-index */
    else if ((opcode & 0x3fa00400) == 0x38800400)
    {
        int16_t offset = ((int16_t)(opcode >> 5)) >> 7;
        int sext64 = 1;
        if (opcode & (1 << 22))
            sext64 = 0;

        uint64_t ptr = SYSGetValueFromReg((opcode >> 5) & 31, ctx);

        if (opcode & 0x800)
        {
            far = ptr + offset;
        }
        else far = ptr;
        
        uint64_t tmp = 0;
        handled = SYSReadValFromAddr(&tmp, NULL, size, far);
        if (handled) {
            int sext = 0;
            switch (size)
            {
                case 1:
                    sext = tmp & 0x80;
                    if (sext) tmp |= 0xffffff00;
                    break;
                case 2:
                    sext = tmp & 0x8000;
                    if (sext) tmp |= 0xffff0000;
                    break;
                case 4:
                    sext = tmp & 0x80000000;
                    break;
            }

            if (sext && sext64) {
                tmp |= 0xffffffff00000000ULL;
            }

            SYSPutValueToReg(tmp, opcode & 31, ctx);
            SYSPutValueToReg(ptr + offset, (opcode >> 5) & 31, ctx);
        }
    }

    if (!handled)
    {    
        kprintf("[JIT:SYS] Unhandled page fault: opcode %08x, read from %p\n", opcode, far);
    }

    elr += 4;
    __asm__ volatile("msr ELR_EL1, %0"::"r"(elr));

    return handled;
}

#undef D
#define D(x)  x 

#include "disasm.h"

__attribute__((used))
void SYSHandler(uint32_t vector, uint64_t *ctx)
{
    int handled = 0;
    uint64_t elr, spsr, esr, far, cpu_id;
    __asm__ volatile("mrs %0, ELR_EL1; mrs %1, SPSR_EL1":"=r"(elr),"=r"(spsr));
    __asm__ volatile("mrs %0, ESR_EL1":"=r"(esr));
    __asm__ volatile("mrs %0, FAR_EL1":"=r"(far));
    __asm__ volatile("mrs %0, MPIDR_EL1":"=r"(cpu_id));
   
    /* Cortex-A76 (MT=1) encodes core ID in Aff1 (bits 15:8); older cores use Aff0. */
    cpu_id = (cpu_id & (1ULL << 24)) ? ((cpu_id >> 8) & 3) : (cpu_id & 3);

    if ((vector & 0x1ff) == 0x00 && (esr & 0xf8000000) == 0x90000000)
    {
        int writeFault = (esr & (1 << 6)) != 0;

        handled = writeFault ? SYSPageFaultWriteHandler(vector, ctx, elr, spsr, esr, far) : SYSPageFaultReadHandler(vector, ctx, elr, spsr, esr, far);
    }
    else if ((vector & 0x1ff) == 0x00 && (esr & 0xf8000000) == 0x80000000)
    {
        if ((far >> 56) == 0xaa)
        {
            handled = SYSValidateUnit(vector, ctx, elr, spsr, esr, far);
        }
    }
    else if ((esr & ~0xffff) == 0x56000000)
    {
        handled = 1;

        if ((esr & 0xffff) == 0x100)
        {
            kprintf("[JIT:SYS] AArch64 RegDump:\n");
            for (int i=0; i < 8; i++)
            {
                kprintf("[JIT:SYS]   X%02d=%p   X%02d=%p   X%02d=%p   X%02d=%p\n", 
                    4*i, SYSGetValueFromReg(4*i, ctx),
                    4*i+1, SYSGetValueFromReg(4*i+1, ctx),
                    4*i+2, SYSGetValueFromReg(4*i+2, ctx),
                    4*i+3, SYSGetValueFromReg(4*i+3, ctx));
            }
            uint64_t spsr;

            __asm__ volatile("mrs %0, SPSR_EL1":"=r"(spsr));
            kprintf("[JIT:SYS]   SPSR=%08x\n", spsr);
        }

        if ((esr & 0xffff) == 0x101)
        {
            uint64_t sr;

            __asm__ volatile("umov %w0, "REG_SR_ASM:"=r"(sr));

            kprintf("[JIT:SYS] M68k RegDump:\n[JIT] ");
            int reg_dn[] = {REG_D0, REG_D1, REG_D2, REG_D3, REG_D4, REG_D5, REG_D6, REG_D7};
            int reg_an[] = {REG_A0, REG_A1, REG_A2, REG_A3, REG_A4, REG_A5, REG_A6, REG_A7};

            for (int i=0; i < 8; i++) {
                if (i==4)
                    kprintf("\n[JIT] ");
                kprintf("    D%d = 0x%08x", i, BE32(SYSGetValueFromReg(reg_dn[i], ctx)));
            }
            kprintf("\n[JIT] ");

            for (int i=0; i < 8; i++) {
                if (i==4)
                    kprintf("\n[JIT] ");
                kprintf("    A%d = 0x%08x", i, BE32(SYSGetValueFromReg(reg_an[i], ctx)));
            }
            kprintf("\n[JIT] ");

            kprintf("    PC = 0x%08x    SR = ", BE32(SYSGetValueFromReg(REG_PC, ctx)));

            kprintf("T%d|", sr >> 14);
    
            if (sr & SR_S)
                kprintf("S");
            else
                kprintf(".");
    
            if (sr & SR_M)
                kprintf("M|");
            else
                kprintf(".|");

            kprintf("IPM%d|", (sr >> 8) & 7);

            if (sr & SR_X)
                kprintf("X");
            else
                kprintf(".");

            if (sr & SR_N)
                kprintf("N");
            else
                kprintf(".");

            if (sr & SR_Z)
                kprintf("Z");
            else
                kprintf(".");

            if (sr & SR_V)
                kprintf("V");
            else
                kprintf(".");

            if (sr & SR_C)
                kprintf("C");
            else
                kprintf(".");
            
            kprintf("\n");
        }

        if ((esr & 0xffff) == 0x102)
        {
            uint8_t *from = (uint8_t*)(intptr_t)(*(uint32_t *)elr);
            uint32_t len = *(uint32_t *)(elr + 4);

            kprintf("[SYS:JIT] RAM dump from 0x%08x, len 0x%x\n[SYS:JIT]   ", from, len);

            while (len) {
                if ((len & 15) == 0)
                    kprintf("\n[SYS:JIT]   ");
                kprintf("%02x ", *from++);
                len--;
            }

            kprintf("\n");

            elr += 8;
            __asm__ volatile("msr ELR_EL1, %0"::"r"(elr));
        }

        if ((esr & 0xffff) == 0x103)
        {
            uint16_t *from = (uint16_t*)(intptr_t)(*(uint32_t *)elr);
            uint32_t len = (*(uint32_t *)(elr + 4)) / 2;

            kprintf("[SYS:JIT] RAM dump from 0x%08x, len 0x%x\n[SYS:JIT]   ", from, len);

            while (len) {
                if ((len & 7) == 0)
                    kprintf("\n[SYS:JIT]   ");
                kprintf("%04x ", *from++);
                len--;
            }

            kprintf("\n");

            elr += 8;
            __asm__ volatile("msr ELR_EL1, %0"::"r"(elr));
        }

        if ((esr & 0xff00) == 0x200) {
            uint8_t regnum = esr & 0xff;
            if (regnum < 32) {
                kprintf("[JIT:SYS] X%02d=%p\n", regnum, SYSGetValueFromReg(regnum, ctx));
            }
        }
    }

    if (!handled)
    {
        kprintf("[JIT:SYS] Exception with vector %04x on CPU%d. ELR=%p, SPSR=%08x, ESR=%p, FAR=%p\n", vector, cpu_id, elr, spsr, esr, far);
        kprintf("[JIT:SYS] Failed instruction: %08x\n", LE32(*(uint32_t*)elr));
        uint32_t *ptr = (uint32_t *)elr;

        for (int i=-4; i < 5; i++) {
            kprintf("[JIT:SYS] %08x\n", LE32(ptr[i]));
        }

        #ifdef EMU68_ENABLE_DISASM
        disasm_print_arm_only(ptr);
        #endif

        for (int i=0; i < 16; i++)
        {
            kprintf("[JIT:SYS]  X%02d=%p   X%02d=%p\n", 2*i, SYSGetValueFromReg(2*i, ctx), 
                                                        2*i+1, SYSGetValueFromReg(2*i+1, ctx));
        }
        
        while(1) { __asm__ volatile("wfe"); };
    }
}

__attribute__((used))
void IRQHandler(uint32_t , uint64_t *)
{
    uint64_t elr, spsr, esr, far, cpu_id;
    __asm__ volatile("mrs %0, ELR_EL1; mrs %1, SPSR_EL1":"=r"(elr),"=r"(spsr));
    __asm__ volatile("mrs %0, ESR_EL1":"=r"(esr));
    __asm__ volatile("mrs %0, FAR_EL1":"=r"(far));
    __asm__ volatile("mrs %0, MPIDR_EL1":"=r"(cpu_id));
   
    /* Cortex-A76 (MT=1) encodes core ID in Aff1 (bits 15:8); older cores use Aff0. */
    cpu_id = (cpu_id & (1ULL << 24)) ? ((cpu_id >> 8) & 3) : (cpu_id & 3);

    /* Core 3 received IRQ */
    if (cpu_id == 3) {
        uint64_t tmp;
        uint32_t id = 0;

        if (gic_available()) {
            id = gic_read_iar();
        }

        /* Check if the interrupt comes from the timer */
        __asm__ volatile("mrs %0, CNTP_CTL_EL0":"=r"(tmp));

        /* Bit 2 set == interrupt reported */
        if (tmp & 4)
        {
            /*
                Mask further interrupts but keep timer running, the timer will 
                be unmasked by next write to decrementer
            */
            __asm__ volatile("msr CNTP_CTL_EL0, %0"::"r"(3));

            void PPCReportInterrupt(int interrupt);

            PPCReportInterrupt(0x900);

            if (gic_available()) {
                gic_write_eoir(id);
            }

            return;
        }
    }
    else if (cpu_id == 0)
    {
        uint32_t id = 0;
        void M68kReportInterrupt(int);

        if (gic_available()) {
            id = gic_read_iar();
        }

        M68kReportInterrupt(1);

        if (gic_available()) {
            gic_write_eoir(id);
        }
        
        return;
    }

    kprintf("[JIT:SYS] IRQ/FIQ Exception on CPU%d %08lx\n", cpu_id);
}
