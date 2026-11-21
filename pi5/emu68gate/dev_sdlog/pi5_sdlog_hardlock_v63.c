/* SPDX-License-Identifier: MIT
 * FRF Pi5 v0.63 temporary hard SD-write interlock.
 *
 * The unverified BCM2712 SDHCI writer has not proved its LBA mapping.
 * The v0.62 hardware experiment coincided with loss of the Amiga RDB
 * header bytes, now matching a validated pre-boot backup again.
 *
 * This unit replaces the entire raw SDHC driver at LINK TIME, so no
 * path can issue CMD24 or reset the card controller from these symbols.
 * UART+HDMI diagnostics remain available until physical read/write
 * access can be validated without any user data at risk.
 */
#include <stdint.h>
enum { FRF_PI5_SD_LOG_PROTECTED = 0x1ffu };
int pi5_sdlog_init(void) { return -1; }
int pi5_sdlog_record(uint32_t slice,uint32_t pc,uint32_t insns,
                     uint32_t frames,uint32_t error) {
    (void)slice;(void)pc;(void)insns;(void)frames;(void)error;
    return -1;
}
int pi5_sdlog_record_detail(uint32_t build,uint32_t event,
                            uint32_t pc,uint32_t insns,uint32_t a7,
                            uint32_t isp,uint32_t slice,uint32_t flags){
    (void)build;(void)event;(void)pc;(void)insns;(void)a7;
    (void)isp;(void)slice;(void)flags;
    return -1;
}
void pi5_sdlog_prepare_detail(uint32_t build,uint32_t event,
                              uint32_t pc,uint32_t insns,uint32_t a7,
                              uint32_t isp,uint32_t slice,uint32_t flags) {
    (void)build;(void)event;(void)pc;(void)insns;(void)a7;
    (void)isp;(void)slice;(void)flags;
}
int pi5_sdlog_record_pending(void) { return -1; }
uint32_t pi5_sdlog_count(void) { return 0u; }
uint32_t pi5_sdlog_error(void) { return FRF_PI5_SD_LOG_PROTECTED; }
uint32_t pi5_sdlog_phase(void) { return 0u; }
uint32_t pi5_sdlog_host_version(void) { return 0u; }
uint32_t pi5_sdlog_clock(void) { return 0u; }
uint32_t pi5_sdlog_present(void) { return 0u; }
uint32_t pi5_sdlog_irq(void) { return 0u; }
