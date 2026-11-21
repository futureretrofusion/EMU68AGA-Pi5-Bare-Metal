/* SPDX-License-Identifier: MIT
 * Host-independent color framebuffer writer tests under AArch64 QEMU user.
 * This DOES NOT imply Pi5 firmware will provide a framebuffer.
 */
#include <stdint.h>
#include <stddef.h>
#include "display.h"
static uint8_t buffer[640u*480u*4u] __attribute__((aligned(64)));
static void write_syscall(const char *str, unsigned size) {
    register long x0 asm("x0")=1;
    register long x1 asm("x1")=(long)(uintptr_t)str;
    register long x2 asm("x2")=(long)size;
    register long x8 asm("x8")=64;
    __asm__ volatile("svc #0":"+r"(x0):"r"(x1),"r"(x2),"r"(x8):"memory");
}
#define SAY(s) write_syscall(s,sizeof(s)-1u)
static int test_32(void) {
    if(pi5_hdmi_attach_test(buffer,640,480,640*4u,32u)!=0)
        return 1;
    pi5_hdmi_line("PASS: HDMI SCREEN 32 BPP");
    pi5_hdmi_hex("D0",0x12345678u);
    if((pi5_hdmi_state()->depth)!=32) return 2;
    const volatile uint32_t *pix=(const volatile uint32_t *)(const void *)buffer;
    /* Header is blue; bar in first status row is green. */
    if(pix[0]==0 || pix[110u*640u+16u]==0 ||
       pix[110u*640u+16u]==pix[110u*640u+50u])
        return 3;
    pi5_hdmi_stage(1u);
    const uint32_t blue=pix[7u*640u+535u];
    pi5_hdmi_stage(6u);
    const uint32_t amber=pix[7u*640u+535u];
    pi5_hdmi_stage(9u);
    const uint32_t green=pix[7u*640u+535u];
    if(!blue || !amber || !green ||
        blue==amber || blue==green || amber==green)
        return 7;
    pi5_hdmi_failed();
    const uint32_t failed=pix[7u*640u+535u];
    if(failed==blue || failed==amber || failed==green) return 9;
    return 0;
}
static int test_16(void) {
    if(pi5_hdmi_attach_test(buffer,640,480,640*2u,16u)!=0)
        return 4;
    pi5_hdmi_line("PASS: HDMI SCREEN 16 BPP");
    pi5_hdmi_hex("ESR",0xDEADBEEFu);
    if(pi5_hdmi_state()->depth!=16) return 5;
    const volatile uint16_t *pix=(const volatile uint16_t *)(const void *)buffer;
    if(pix[0]==0 || pix[110u*640u+16u]==0 ||
       pix[110u*640u+16u]==pix[110u*640u+50u])
        return 6;
    pi5_hdmi_stage(1u);
    const uint16_t blue=pix[7u*640u+535u];
    pi5_hdmi_stage(6u);
    const uint16_t amber=pix[7u*640u+535u];
    pi5_hdmi_stage(9u);
    const uint16_t green=pix[7u*640u+535u];
    if(!blue || !amber || !green ||
        blue==amber || blue==green || amber==green)
        return 8;
    pi5_hdmi_failed();
    const uint16_t failed=pix[7u*640u+535u];
    if(failed==blue || failed==amber || failed==green) return 10;
    return 0;
}
int screen_test_main(void) {
    const int a=test_32();if(a!=0) {
        SAY("FAIL: fake Pi5 32-bit framebuffer rendering\n");return a;
    }
    SAY("PASS: Pi5 32-bit framebuffer text, flush and stage indicator\n");
    const int b=test_16();if(b!=0) {
        SAY("FAIL: fake Pi5 16-bit framebuffer rendering\n");return b;
    }
    SAY("PASS: Pi5 16-bit framebuffer text, flush and stage indicator\n");
    SAY("NOTE: HDMI scanout and mailbox still require real Pi5 hardware\n");
    return 0;
}
