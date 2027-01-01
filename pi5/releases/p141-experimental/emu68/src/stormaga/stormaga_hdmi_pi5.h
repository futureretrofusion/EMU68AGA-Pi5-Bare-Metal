#ifndef STORMAGA_HDMI_PI5_H
#define STORMAGA_HDMI_PI5_H
#include <stdint.h>
int stormaga_hdmi_init(void);
void stormaga_hdmi_boot_marker(void);
int stormaga_hdmi_present(const uint32_t *);
void stormaga_hdmi_progress(unsigned stage);
/* One short USB controller status snapshot inside the boot POST ONLY. */
void stormaga_hdmi_usb_p32(uint32_t psci_rc,unsigned stage,
                           unsigned error,unsigned ring_ready);

/* P26 Copper actual fetch proof, read-only. Field vector:
 * CR fetches, RR reloads, CP PC, CS state, CI instruction,
 * RL pending reload, FA first fetch, FI first pair,
 * LA last word address, BC copper BPLCON0 writes, WT wait,
 * P0..P7 paired first 32 bytes of programmed guest list. */
void stormaga_hdmi_copper_v26(const uint32_t *fields20);

void stormaga_hdmi_guestedge_p25(
    uint32_t seq,uint32_t from,uint32_t to,uint32_t rom_exits,
    uint32_t ex_n,uint32_t ex_vec,uint32_t ex_target,
    uint32_t guest_pa0,uint32_t chip_pa0);
void stormaga_hdmi_irqdiag_v22(uint32_t enabled,uint32_t requested,
    uint32_t level3,uint32_t level2,uint32_t level6,
    uint32_t ack,uint32_t ack_val,uint32_t before,uint32_t after,
    uint32_t irq_per_frame);
void stormaga_hdmi_diag_v21(uint32_t heartbeat,uint32_t pc_at_jit,
    uint32_t block_seq,uint32_t irq_entries,uint32_t irq_level,
    uint32_t frames,uint32_t lines,uint32_t overlay,uint32_t zorro,
    uint32_t custom_writes,uint32_t presented_ipl);
void stormaga_hdmi_live(uint32_t guest_pc,uint32_t frames,uint32_t lines,unsigned flags);
void stormaga_hdmi_telemetry(uint32_t insn,uint32_t delta,uint32_t ipl,uint32_t intena,uint32_t intreq,uint32_t writes);
void stormaga_hdmi_chipstate(uint32_t ena,uint32_t dma,uint32_t bpl,uint32_t cop,uint32_t lines,uint32_t data,uint32_t native,uint32_t last_addr,uint32_t last_val,uint32_t writes,uint32_t blits,uint32_t irq);
void stormaga_hdmi_autoconfig(uint32_t board_index,uint32_t z3_base,uint32_t z3_size,uint32_t nonirq_count,uint32_t nonirq_addr,uint32_t nonirq_value);
uint32_t stormaga_hdmi_ready(void);
#endif
