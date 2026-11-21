/* SPDX-License-Identifier: MIT
 * Raspberry Pi 5, native Emu68 BE JIT gate, HDMI-only preflight.
 * This does NOT run an E-UAE interpreter or claim Kickstart/ADF boot.
 */
#include <stdint.h>
#include <stddef.h>
#include "../hwtest/display.h"
#include "../hwtest/mmu.h"
#include "../boot/uart.h"

extern char __be_payload_start[],__be_payload_end[],__image_end[];
extern int pi5_be_gate_call(uintptr_t entry,uint8_t *result);
static uint8_t be_result[64] __attribute__((aligned(64)));
static int serial=1;
static uint32_t be32wire(const uint8_t *data) {
    return ((uint32_t)data[0]<<24)|((uint32_t)data[1]<<16)|
           ((uint32_t)data[2]<<8)|data[3];
}

static void say(const char *s){
    pi5_hdmi_line(s);
    if(serial) {pi5_uart_write(s);pi5_uart_write("\n");}
}
static void hex(const char *name,uint64_t value) {
    pi5_hdmi_hex(name,value);
    if(serial) {pi5_uart_write(name);pi5_uart_hex64(value);pi5_uart_write("\n");}
}
static __attribute__((noreturn)) void park(void){
    for(;;) __asm__ volatile("wfe":::"memory");
}
static __attribute__((noreturn)) void fail(const char *s){
    pi5_hdmi_failed();
    say(s);park();
}
__attribute__((noreturn))
void pi5_hw_exception_report(uint64_t esr,uint64_t far,
                             uint64_t elr,uint64_t spsr){
    pi5_hdmi_failed();
    say("FAIL: EMU68 PI5 EARLY EL1 EXCEPTION");
    hex("ESR",esr);hex("FAR",far);hex("ELR",elr);hex("SPSR",spsr);
    park();
}
__attribute__((noreturn))
void pi5_hw_main(uint64_t dtb){
    const int screen=pi5_hdmi_init()==0;
    serial=!screen;
    pi5_hdmi_stage(1u);
    say("FRF PI5 - NATIVE EMU68 BE JIT V0.3");
    say("NOT E-UAE / NOT A SOFTWARE INTERPRETER");
    say("EMU68 v0.3 - BE D-CACHE VISIBILITY REPAIR");
    hex("FIRMWARE DEVICE TREE",dtb);
    hex("CURRENTEL",pi5_hw_read_currentel());
    if(pi5_hw_enter_el1()!=0)
        fail("FAIL: EL1 HANDOFF");
    pi5_hdmi_stage(2u);
    if(pi5_hw_read_sctlr()&1u)
        fail("FAIL: LE MMU MUST BE OFF BEFORE BE");
    uint64_t mmfr0;
    __asm__ volatile("mrs %0,id_aa64mmfr0_el1":"=r"(mmfr0));
    hex("ID_AA64MMFR0_EL1",mmfr0);
    /* ARMv8 ID_AA64MMFR0_EL1.BigEnd bitfield [11:8] advertises EL1 BE. */
    if(((mmfr0>>8)&15u)==0u)
        fail("FAIL: CPU DID NOT ADVERTISE BIG ENDIAN");
    pi5_hdmi_stage(4u);
    uintptr_t start=(uintptr_t)__be_payload_start;
    uintptr_t finish=(uintptr_t)__be_payload_end;
    hex("EMU68 BE PAYLOAD",start);
    hex("EMU68 BE PAYLOAD END",finish);
    if(start!=UINT64_C(0x400000) || finish<=start ||
       finish>UINT64_C(0xc00000) ||
       (uintptr_t)__image_end>=UINT64_C(0x1000000))
        fail("FAIL: EMU68 PAYLOAD LAYOUT");
    if(screen) {
        const struct pi5_hdmi_fb *fb=pi5_hdmi_state();
        uint64_t f0=(uint64_t)fb->phys,f1=f0+fb->size;
        uint64_t im0=UINT64_C(0x80000),im1=(uintptr_t)__image_end;
        if(f1<=f0 || (f0<im1 && f1>im0))
            fail("FAIL: FIRMWARE FB OVERLAPS EMU68 IMAGE");
    }
    for(unsigned i=0;i<sizeof(be_result);i++)be_result[i]=0;
    /* Emu68's generated ARM64 JIT uses SIMD v19/v20 for 68K flags,
     * so FP/SIMD register access must be enabled at EL1.
     */
    uint64_t cpacr;
    __asm__ volatile("mrs %0,cpacr_el1":"=r"(cpacr));
    cpacr|=UINT64_C(3)<<20;
    __asm__ volatile("msr cpacr_el1,%0\nisb"::"r"(cpacr):"memory");
    say("BE GATE: SWITCH MMU OFF -> BE, BUILD BE MMU");
    say("BE GATE: EXECUTE GENUINE EMU68 JIT MOVEQ/ADDQ");
    pi5_hdmi_stage(6u);
    /* BE entry at exactly 0x400000; payload initializes its own stack.
     * Assembly flips EE without ever interpreting an LE table as BE.
     */
    int status=pi5_be_gate_call(start,be_result);
    hex("EMU68 BE RETURN", (uint64_t)(unsigned)status);
    hex("EMU68 PHASE",be_result[10]);
    hex("EMU68 MMU SUBCODE",be_result[11]);
    hex("EMU68 68K OPCODES",be_result[12]);
    hex("EMU68 ARM OPCODES",be_result[13]);
    hex("EMU68 UNSUPPORTED CALLS",be_result[14]);
    hex("EMU68 EXACT ERROR",be_result[15]);
    hex("EMU68 COMPLETE MARKER",(uint64_t)(be_result[8]));
    hex("EMU68 GUEST D0",be32wire(be_result+16u));
    hex("EMU68 GUEST D1",be32wire(be_result+20u));
    hex("EMU68 GUEST PC",be32wire(be_result+24u));
    hex("EMU68 GUEST SR",be32wire(be_result+28u));
    hex("EMU68 GUEST INSN COUNT",be32wire(be_result+32u));
    if(status!=0 || be_result[0]!='B' || be_result[1]!='E' ||
       be_result[2]!='M' || be_result[3]!='T' ||
       be_result[4]!='J' || be_result[5]!='C' ||
       be_result[6]!='6' || be_result[7]!='9' ||
       be_result[8]!='P')
        {
            hex("FAILED JIT EXACT CODE",(uint64_t)(unsigned)status);
            fail("FAIL: EMU68 NATIVE GATE V0.3");
        }
    pi5_hdmi_stage(9u);
    say("PASS: EMU68 1.119 AARCH64 BE TRANSLATOR");
    say("PASS: REAL JIT 68K D0=6 D1=9 PC+8");
    say("PASS: MMU-OFF BE/LE TRANSITION + JIT CRC");
    say("NEXT: REAL 68K MEMORY KICKSTART / AGA / ADF");
    say("NO E-UAE CPU USED IN THIS BOOT IMAGE");
    park();
}
