/* SPDX-License-Identifier: MIT
 * Pi5-only HDMI + UART bringup diagnostic, NOT an Amiga/Kickstart loader.
 * No Pi3/Pi4 devices or shared source trees touched.
 */
#include <stdint.h>
#include "mmu.h"
#include "display.h"
#include "../boot/uart.h"
#include "../jit/jit_address.h"

/* v0.5: disable serial accesses entirely after successful HDMI
 * initialization. An absent UART/debug header must not block progress.
 * The v0.4 serial-capable image remains available in its own ZIP.
 */
static int serial_fallback=1;
static void report(const char *message) {
    pi5_hdmi_line(message);
    if(serial_fallback) {
        pi5_uart_write(message);
        pi5_uart_write("\n");
    }
}
static void report_hex(const char *label,uint64_t val) {
    pi5_hdmi_hex(label,val);
    if(serial_fallback) {
        pi5_uart_write(label);
        pi5_uart_hex64(val);
        pi5_uart_write("\n");
    }
}
__attribute__((noreturn))
static void park(void) {
    for (;;) __asm__ volatile("wfe" ::: "memory");
}
__attribute__((noreturn))
static void fail(const char *message) {
    pi5_hdmi_failed();
    report(message);
    park();
}
__attribute__((noreturn))
void pi5_hw_exception_report(uint64_t esr,uint64_t far,
                             uint64_t elr,uint64_t spsr) {
    pi5_hdmi_failed();
    report("FAIL: PI5 EL1 EXCEPTION");
    report_hex("ESR_EL1",esr);
    report_hex("FAR_EL1",far);
    report_hex("ELR_EL1",elr);
    report_hex("SPSR_EL1",spsr);
    park();
}
__attribute__((noreturn))
void pi5_hw_main(uint64_t dtb) {
    /* Legacy Raspberry Pi mailbox display setup is a best-effort path.
     * On unsupported Pi5 firmware HDMI is not guaranteed. Serial survives.
     * This request is made BEFORE any EL1 translation is enabled.
     */
    const int screen_ok=pi5_hdmi_init()==0;
    serial_fallback=!screen_ok;
    pi5_hdmi_stage(1u);
    report("FRF PI5 HDMI + JIT HARDWARE TEST V0.5");
    report("PI5 DEVELOPMENT FORK ONLY - NO KICKSTART");
    if(!screen_ok) report("HDMI FRAMEBUFFER UNAVAILABLE - UART FALLBACK");
    report_hex("DEVICE TREE",dtb);
    report_hex("ENTRY CURRENTEL",pi5_hw_read_currentel());
    pi5_hdmi_stage(2u);
    if(pi5_hw_enter_el1()!=0)
        fail("FAIL: UNSUPPORTED EXCEPTION LEVEL");
    pi5_hdmi_stage(3u);
    report("PASS: EL1 EXCEPTION VECTOR INSTALLED");
    const uint64_t sctlr=pi5_hw_read_sctlr();
    const uint64_t parange=pi5_hw_read_parange();
    report_hex("SCTLR_EL1",sctlr);
    report_hex("PARANGE",parange);
    if(sctlr&1u)
        fail("FAIL: EL1 MMU ALREADY ENABLED");

    struct pi5_hw_mmu m={0};
    int status=pi5_hw_mmu_prepare(&m,parange);
    if(status!=0) {
        report_hex("MMU PREPARE ERROR",(uint64_t)(int64_t)status);
        fail("FAIL: MMU TABLE VALIDATION");
    }
    pi5_hdmi_stage(4u);
    if(screen_ok) {
        const struct pi5_hdmi_fb *fb=pi5_hdmi_state();
        status=pi5_hw_mmu_map_framebuffer(&m,fb->phys,fb->size);
        if(status!=0) {
            report_hex("FRAMEBUFFER MMU MAP ERROR",(uint64_t)(int64_t)status);
            fail("FAIL: HDMI FRAMEBUFFER MAPPING");
        }
        report_hex("HDMI FRAMEBUFFER PHYS",fb->phys);
        report_hex("HDMI FRAMEBUFFER SIZE",fb->size);
        report_hex("HDMI FRAMEBUFFER DEPTH",fb->depth);
        report("PASS: HDMI FRAMEBUFFER MMU MAPPED");
    }
    pi5_hdmi_stage(5u);
    report_hex("JIT BACKING PA",m.jit_physical);
    report_hex("JIT RW DESCRIPTOR",m.rw_pte);
    report_hex("JIT RX DESCRIPTOR",m.rx_pte);
    report("PASS: MMU TABLE VALIDATION");
    report("STEP: ENABLING EL1 MMU");
    pi5_hdmi_stage(6u);
    pi5_hw_mmu_enable(m.ttbr0,m.mair,m.tcr);
    if((pi5_hw_read_sctlr()&UINT64_C(0x1005))!=UINT64_C(0x1005))
        fail("FAIL: SCTLR EL1 MMU / CACHES");
    pi5_hdmi_stage(7u);
    report("PASS: EL1 MMU ENABLED");

    pi5_jit_region_t region={0};
    if(pi5_jit_region_init(&region,FRF_PI5_JIT_RW_VA,FRF_PI5_JIT_RX_VA,
                          FRF_PI5_JIT_SIZE,FRF_PI5_PAGE_SIZE,1)!=0)
        fail("FAIL: JIT REGION INIT");
    volatile uint32_t *w=(volatile uint32_t*)(uintptr_t)FRF_PI5_JIT_RW_VA;
    void *exec=0;
    w[0]=UINT32_C(0x52824680); /* movz w0,0x1234 */
    w[1]=UINT32_C(0xd65f03c0); /* ret */
    pi5_hdmi_stage(8u);
    report("STEP: JIT EXECUTABLE ALIAS TEST");
    if(pi5_jit_publish_code(&region,(void*)(uintptr_t)FRF_PI5_JIT_RW_VA,
                            8u,1,&exec)!=0 ||
       (uintptr_t)exec!=FRF_PI5_JIT_RX_VA)
        fail("FAIL: JIT CACHE SYNC / EXEC ALIAS");
    uint32_t (*const fn)(void)=(uint32_t (*)(void))(uintptr_t)FRF_PI5_JIT_RX_VA;
    const uint32_t result1=fn();
    if(result1!=0x1234u) {
        report_hex("FAIL: JIT RETURN VALUE",result1);
        park();
    }
    report("PASS: ARM64 JIT CODE EXECUTED");
    w[0]=UINT32_C(0x528acf00); /* movz w0,0x5678 */
    if(pi5_jit_publish_code(&region,(void*)(uintptr_t)FRF_PI5_JIT_RW_VA,
                            8u,1,&exec)!=0)
        fail("FAIL: REPUBLISHING JIT CODE");
    const uint32_t result2=fn();
    if(result2!=0x5678u) {
        report_hex("FAIL: MODIFIED JIT VALUE",result2);
        park();
    }
    pi5_hdmi_stage(9u);
    report("PASS: JIT MODIFICATION RE-EXECUTED");
    report("PASS: PI5 EL1 MMU + JIT ALIASES");
    report("NEXT: PHYSICAL HARDWARE VALIDATION");
    report("KICKSTART AND AGA NOT CONNECTED");
    park();
}
