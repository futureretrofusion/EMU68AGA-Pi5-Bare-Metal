/* v87 isolated native C-region byte-open-bus fix; based on v85 tested JIT.
 * Native guest code, Fast RAM, ARM video and PiStormAGA unchanged.
 */
/* SPDX-License-Identifier: MIT
 * Pi5-only Emu68 1.119 genuine BE AArch64 translation-unit hardware gate.
 * Uses the actual Emu68 opcode translator, no E-UAE and no fake instruction
 * engine. An isolated early boot test; NOT yet Kickstart/ADF/AGA boot.
 *
 * Firmware -> LE HDMI preflight -> MMU-OFF BE handoff -> BE MMU ->
 * genuine Emu68 68K MOVEQ/ADDQ JIT -> MMU-OFF return to LE HDMI report.
 */
#include <stdint.h>
#include "pi5_fb_rgb_v131.h"
#include "pi5_usb_ring_v130.h"
#include "pi5_guest_exec_v88.h"
#include "pi5_aga_sync_mmio_v91.h"
#include <stddef.h>
#include "M68k.h"
#include "cache.h"
#include "tlsf.h"
#include "pi5_beam_timing_v122.h"
#include "jit_address.h"
#include "jit_sync.h"
#include "pi5_cia_v61.h"
#include "pi5_cia_timers_v98.h"
#include "pi5_cia_irq_v106.h"
#include "pi5_ciab_irq_v112.h"
#include "pi5_aga_irq_exter_v112.h"
#include "pi5_cia_disk_status_v107.h"
#include "pi5_ciab_control_v108.h"
#include "pi5_aga_drive_trace_v109.h"
#include "pi5_aga_probe_v106.h"
#include "pi5_blit_clock_v104.h"
#include "../chipset119/bridge.h"

/* Dedicated 68K JIT smoke-test page, OUTSIDE the 320MiB Fast RAM
 * window $08000000..$1BFFFFFF. Avoid shadowing genuine Fast RAM
 * L2 blocks when adding l3_src below. */
#define GUEST_VA UINT64_C(0x1e010000)
#define WRITER_VA UINT64_C(0x20000000)
#define EXEC_VA UINT64_C(0x1020000000)
#define EXEC_OR UINT64_C(0x1000000000)
#define JIT_BYTES (512u*4096u)
#define KICK_ROM_PA UINT64_C(0x01001000)
#define MEDIA_PA UINT64_C(0x01000000)
#define MEDIA_BYTES UINT32_C(1953792)
#define SYSINFO_ADF_PA UINT64_C(0x01101000)
#define SYSINFO_ADF_BYTES UINT32_C(901120)
#define CHIP_RAM_PA UINT64_C(0x02000000)
#define CHIP_RAM_BYTES UINT32_C(0x00200000)
/* 512KiB A500-style Slow RAM (ranger expansion), separate from AGA Chip.
 * Guest VA C00000-C7FFFF maps physical backing at 0x02400000-0247FFFF.
 * It is real storage: reads/writes persist. The remaining C80000-DFFFFF
 * is NOT treated as RAM; custom/Gayle pages retain their existing table.
 * The physical backing lies between Chip RAM at 0x02000000 and the
 * existing AGA heap at 0x02800000.
 */
#define SLOW_RAM_GUEST UINT64_C(0x00c00000)
#define SLOW_RAM_PA UINT64_C(0x02400000)
#define SLOW_RAM_BYTES UINT32_C(0x00080000)
#define SLOW_RAM_PAGES (SLOW_RAM_BYTES/PAGE_BYTES)

#define AGA_HEAP_PA UINT64_C(0x02800000)
#define AGA_HEAP_BYTES UINT32_C(0x00800000)
#define KICK_ROM_SIZE 1048576u
#define KICK_ROM_E0 UINT64_C(0x00e00000)
#define KICK_ROM_F8 UINT64_C(0x00f80000)
#define KICK_ENTRY UINT32_C(0x00f800d2)
#define RO_GUEST (VALID|AF|SHARE|AP_RO|PXN|UXN)

#define PAGE_BYTES 4096u
#define FB_ALIAS_VA UINT64_C(0x30000000)
/* ARM-side AGA video staging pool: physically disjoint from Fast RAM and
 * from the firmware HDMI framebuffer. This is NOT legacy gpu_mem VRAM. */
#define VIDEO_VA UINT64_C(0x34000000)
#define VIDEO_SURFACE_BYTES UINT32_C(0x00100000)
#define AGA_STAGING_PIXELS (800u*286u)

#define FB_MAP_MB 48u
#define FB_L2_BLOCK (RW_XN & ~UINT64_C(2))
#define FB_ENTRY_MAGIC 0x35u

/* BE payload comprises RO/X code and RW/XN state. The translation tables
 * MUST be written in BE at EE=1, before enabling stage-1 translation.
 */
#define VALID UINT64_C(3)
#define AF (UINT64_C(1)<<10)
#define SHARE (UINT64_C(3)<<8)
#define AP_RO (UINT64_C(2)<<6)
#define PXN (UINT64_C(1)<<53)
#define UXN (UINT64_C(1)<<54)
#define RW_XN (VALID|AF|SHARE|PXN|UXN)
/* Pi5 core1 LE (uncached) and core0 BE (cached): shared FIFO is Attr1 NC. */
#define USB_NC_XN (RW_XN|UINT64_C(4))
/* Guest CINVA IC dispatch copies its still-live native continuation to
 * Emu68's icache_epilogue[] in BSS and jumps there. Its page must therefore
 * be executable, unlike ordinary data. This 4KiB RWX development exception
 * is intentionally isolated to the sole Emu68 continuation page; all other
 * BE data remains RW/XN and all 68k source pages remain XN.
 * Future revision: replace with dual RW/RX alias to recover strict W^X.
 */
#define RW_EPILOGUE (VALID|AF|SHARE|UXN)
/* Direct 2MiB L2 block for physical Chip RAM.
 * Pi5 v0.46 fault: ESR=0x96000046, FAR=0x02000000 (L2 translation fault,
 * write). A block leaf eliminates the extra L3 walker for the full 2MiB.
 * Guest VA 0..0x1FFFFF still maps to the same host RAM independently.
 * L2 descriptor is 01 (block), not 11 (table).
 */
#define CHIP_L2_BLOCK (RW_XN & ~UINT64_C(2))
extern uint32_t icache_epilogue[256];

#define RO_EXEC (VALID|AF|SHARE|AP_RO|UXN)
#define MASK UINT64_C(0x0000fffffffff000)
#define L1_IDX(p) (((p)>>30)&511u)
#define L2_IDX(p) (((p)>>21)&511u)
#define L3_IDX(p) (((p)>>12)&511u)

uint64_t l0[512] __attribute__((aligned(4096)));
uint64_t l1[512] __attribute__((aligned(4096)));
static uint64_t pi5_fast_ram_phys_v78;
volatile uint32_t pi5_fast_ram_size_v81; /* shared with strict bus decoder */
static uint64_t pi5_video_phys_v82;
static uint32_t pi5_video_bytes_v82;
static uint32_t pi5_video_zeroed_v82;
static uint32_t pi5_video_staged_frames_v82;

static uint32_t pi5_fast_ram_zeroed_v78;
uint64_t l2_lo[512] __attribute__((aligned(4096)));
static uint64_t l2_rx[512] __attribute__((aligned(4096)));
static uint64_t l3_le[512] __attribute__((aligned(4096)));
static uint64_t l3_be[4][512] __attribute__((aligned(4096)));
static uint64_t l3_src[512] __attribute__((aligned(4096)));
static uint64_t l3_rw[512] __attribute__((aligned(4096)));
static uint64_t l3_rx[512] __attribute__((aligned(4096)));
/* Separate E0/F8 guest ROM second-level block: 1MiB file at 16MiB PA.
 * Physical immutable 68K source pages are NON-executable to ARM64.
 */
static uint64_t l3_rom[512] __attribute__((aligned(4096)));
static uint64_t l3_io[512] __attribute__((aligned(4096)));
static uint64_t l3_cia[512] __attribute__((aligned(4096)));
static uint64_t l3_media[512] __attribute__((aligned(4096)));
/* v130: dedicated ARM-only real USB mouse FIFO page.
 * Circle USB host on LE CPU core0 owns producer; Emu68 BE on
 * CPU core1 consumes. It is NOT mapped as Amiga Chip/Slow/Fast RAM.
 * PAGE at PHYS=0x02600000 is disjoint from all actual 68K storage.
 */
static uint64_t l3_usb_ring[512] __attribute__((aligned(4096)));
static volatile pi5_usb_ring_v130_t * const pi5_usb_ring_v130 =
    (volatile pi5_usb_ring_v130_t *)(uintptr_t)PI5_USB_RING_PA;
static volatile uint32_t pi5_usb_rx_packets_v130;
static volatile uint32_t pi5_usb_rx_bad_v130;
static volatile uint32_t pi5_usb_rx_last_buttons_v130;

uint64_t l3_chip[512] __attribute__((aligned(4096)));
static uint64_t l3_heap[4][512] __attribute__((aligned(4096)));
static uint8_t guest_backing[PAGE_BYTES] __attribute__((aligned(4096)));
uint8_t jit_backing[JIT_BYTES] __attribute__((aligned(4096)));
static uint8_t mmio_custom[4096] __attribute__((aligned(4096)));
static uint8_t mmio_ciaa[4096] __attribute__((aligned(4096)));
/* BE-private CIA port snapshot used by the native MainLoop diagnostics. */
volatile uint32_t pi5_v120_ciaa_debug_pra;
static uint8_t mmio_ciab[4096] __attribute__((aligned(4096)));
/* Kickstart probes the unset F0 ROM-bank and DA8000 reset latch after
 * computing checksum. A missing guest page must not become an EL1
 * translation abort. Unpopulated ROM reads return open bus 0xffff.
 * Gayle latch is a shadow, not yet a complete chipset device.
 */
static uint8_t rom_open_bus[4096] __attribute__((aligned(4096)));
static uint8_t gayle_reset_shadow[4096] __attribute__((aligned(4096)));
/* Physical framebuffer description arrives byte-packed through the existing
 * LE->BE report pointer on the second entry. No extra bridge roundtrips.
 * Map a 48MiB aperture at a high VA separate from the 68K address space.
 */
static uintptr_t pi5_fb_pa,pi5_fb_va;
static uint32_t pi5_fb_size,pi5_fb_width,pi5_fb_height,pi5_fb_pitch;
static uint8_t pi5_fb_depth,pi5_fb_order,pi5_fb_mapped;
static uint32_t pi5_fb_presented_frames,pi5_fb_heartbeat;
static uint32_t pi5_wire32(const uint8_t *b) {
    return ((uint32_t)b[0]<<24)|((uint32_t)b[1]<<16)|
           ((uint32_t)b[2]<<8)|b[3];
}
extern char __be_start[], __be_text_end[], __be_ro_end[], __be_end[];
static uintptr_t ptr(const void *v) {return (uintptr_t)v;}
static uint64_t tab(const void *v) {return ((uint64_t)ptr(v)&MASK)|VALID;}
static uint64_t page(uint64_t pa,uint64_t flags) {return (pa&MASK)|flags;}

static int be_mmu_setup(uintptr_t report_pa, uintptr_t rom_pa, uint32_t rom_bytes) {
    const uintptr_t start=(uintptr_t)__be_start;
    const uintptr_t finish=(uintptr_t)__be_end;
    if(start!=UINT64_C(0x00400000) || finish<=start ||
       finish>UINT64_C(0x00c00000) ||
       (ptr(guest_backing)&4095u) || (ptr(jit_backing)&4095u) ||
       L1_IDX(GUEST_VA)!=0 || L1_IDX(WRITER_VA)!=0 ||
       L1_IDX(EXEC_VA)==L1_IDX(WRITER_VA) ||
       rom_pa!=KICK_ROM_PA || rom_bytes!=KICK_ROM_SIZE)return 1;
    l0[0]=tab(l1);
    l1[0]=tab(l2_lo);
    l1[L1_IDX(EXEC_VA)]=tab(l2_rx);
    /* The LE boot image/report is data only during the BE guest test. */
    l2_lo[0]=tab(l3_le);
    /* Original 1.119 AGA chipset requires actual guest Chip RAM. Both
     * 68K low 2MiB and the AGA core's host-side pointer alias refer to
     * the same backing physical bytes at 32MiB. BE code itself starts
     * at physical/virtual 4MiB; LE boot isn't running with BE tables.
     */
    for(unsigned i=0;i<512u;i++) {
        l3_le[i]=page(CHIP_RAM_PA+i*PAGE_BYTES,RW_XN);
        l3_chip[i]=page(CHIP_RAM_PA+i*PAGE_BYTES,RW_XN);
        l3_media[i]=page(MEDIA_PA+i*PAGE_BYTES,RO_GUEST);
    }
    /* 0x02000000 physical Chip RAM: direct 2MiB L2 leaf.
     * No guest accesses can write through a stale/damaged l3_chip pointer.
     */
    if((CHIP_RAM_PA & UINT64_C(0x1fffff))!=0 ||
       CHIP_RAM_BYTES!=UINT32_C(0x00200000))return 47;
    l2_lo[L2_IDX(CHIP_RAM_PA)]=page(CHIP_RAM_PA,CHIP_L2_BLOCK);
    /* Host physical identity alias for Slow RAM, same backing as guest
     * 0xC00000..0xC7FFFF. This is not an extra guest RAM bank.
     */
    if((SLOW_RAM_PA & UINT64_C(0x1fffff))!=0 ||
       SLOW_RAM_PA<CHIP_RAM_PA+CHIP_RAM_BYTES ||
       SLOW_RAM_PA+SLOW_RAM_BYTES>AGA_HEAP_PA ||
       SLOW_RAM_PAGES!=128u ||
       L2_IDX(SLOW_RAM_GUEST)!=L2_IDX(UINT64_C(0x00dff000)) ||
       L3_IDX(SLOW_RAM_GUEST)!=0u ||
       L3_IDX(SLOW_RAM_GUEST+SLOW_RAM_BYTES-1u)!=127u)
        return 54;
    l2_lo[L2_IDX(SLOW_RAM_PA)]=page(SLOW_RAM_PA,CHIP_L2_BLOCK);
    /* v78: the guest sees RAM at $08000000, but physical $08000000
     * is reserved by firmware on this Pi5. The LE FDT scanner
     * selected a distinct unreserved PHYSICAL range; each 2MiB leaf
     * maps guest VA to that PA. No synthetic memory or MMIO handling. */
    if(!pi5_fast_ram_phys_v78 ||
       (pi5_fast_ram_phys_v78&UINT64_C(0x01ffffff)) ||
       pi5_fast_ram_phys_v78<UINT64_C(0x10000000) ||
       pi5_fast_ram_phys_v78>UINT64_C(0xfe000000))
        return 78;
    /* 320MiB ends at guest $1BFFFFFF, well BEFORE JIT writer VA
     * $20000000. Smaller firmware-approved fallbacks use same mapping.
     * No invented RAM or further virtual devices. */
    if(pi5_fast_ram_size_v81!=UINT32_C(320u<<20) &&
       pi5_fast_ram_size_v81!=UINT32_C(256u<<20) &&
       pi5_fast_ram_size_v81!=UINT32_C(192u<<20) &&
       pi5_fast_ram_size_v81!=UINT32_C(128u<<20))return 81;
    /* No guest alias or diagnostics may overwrite these Fast RAM L2
     * entries. Keep the two CPU/JIT smoke-test apertures disjoint. */
    const uint64_t fast_end=UINT64_C(0x08000000)+pi5_fast_ram_size_v81;
    if((GUEST_VA>=UINT64_C(0x08000000) && GUEST_VA<fast_end) ||
       (WRITER_VA>=UINT64_C(0x08000000) && WRITER_VA<fast_end) ||
       L2_IDX(GUEST_VA)==L2_IDX(WRITER_VA) ||
       L2_IDX(GUEST_VA)==L2_IDX(FB_ALIAS_VA))
        return 82;
    for(unsigned n=0;n<pi5_fast_ram_size_v81/(2u<<20);n++) {
        const uint64_t va=UINT64_C(0x08000000)+(uint64_t)n*UINT64_C(0x200000);
        const uint64_t pa=pi5_fast_ram_phys_v78+(uint64_t)n*UINT64_C(0x200000);
        const uint64_t descriptor=(pa&MASK)|CHIP_L2_BLOCK;
        const unsigned at=L2_IDX(va);
        if(l2_lo[at]!=0u && l2_lo[at]!=descriptor)return 77;
        l2_lo[at]=descriptor;
    }
    /* v82: a separate 16/32MiB real ARM render/staging pool.
     * XN, writable Normal RAM, 2MiB block leaves; never 68K-visible.
     * Keep 48MiB firmware scanout VA $30000000..$32FFFFFF intact. */
    if((pi5_video_bytes_v82!=UINT32_C(16u<<20) &&
        pi5_video_bytes_v82!=UINT32_C(32u<<20)) ||
       !pi5_video_phys_v82 ||
       (pi5_video_phys_v82&UINT64_C(0x00ffffff)) ||
       pi5_video_phys_v82<UINT64_C(0x10000000) ||
       pi5_video_phys_v82+pi5_video_bytes_v82>UINT64_C(0x100000000) ||
       (pi5_video_phys_v82<pi5_fast_ram_phys_v78+pi5_fast_ram_size_v81 &&
        pi5_fast_ram_phys_v78<pi5_video_phys_v82+pi5_video_bytes_v82))
        return 83;
    for(unsigned n=0;n<pi5_video_bytes_v82/(2u<<20);n++) {
        const uint64_t va=VIDEO_VA+(uint64_t)n*UINT64_C(0x200000);
        const uint64_t pa=pi5_video_phys_v82+(uint64_t)n*UINT64_C(0x200000);
        const uint64_t desc=(pa&MASK)|CHIP_L2_BLOCK;
        if(l2_lo[L2_IDX(va)]!=0u &&
           l2_lo[L2_IDX(va)]!=desc)return 84;
        l2_lo[L2_IDX(va)]=desc;
    }
    /* Separate 4KiB inner-shareable ARM-only FIFO, NO guest alias.
     * The LE Circle host owns this exact physical page; it is not
     * part of the private ROM/ADF, video staging pool, Chip/Slow RAM
     * or the 320MiB FastRAM. Never initialize/clear from BE,
     * since active real HID events may already be enqueued.
     */
    if(PI5_USB_RING_PA!=UINT64_C(0x02600000) ||
       L2_IDX(PI5_USB_RING_PA)==L2_IDX(CHIP_RAM_PA) ||
       L2_IDX(PI5_USB_RING_PA)==L2_IDX(SLOW_RAM_PA) ||
       L2_IDX(PI5_USB_RING_PA)==L2_IDX(AGA_HEAP_PA) ||
       (l2_lo[L2_IDX(PI5_USB_RING_PA)]!=0u &&
        l2_lo[L2_IDX(PI5_USB_RING_PA)]!=tab(l3_usb_ring)))
        return 130;
    const uint64_t rp_usb_pte=page(PI5_USB_RING_PA,USB_NC_XN);
    if(l3_usb_ring[L3_IDX(PI5_USB_RING_PA)]!=0u &&
       l3_usb_ring[L3_IDX(PI5_USB_RING_PA)]!=rp_usb_pte)
        return 131;
    l2_lo[L2_IDX(PI5_USB_RING_PA)]=tab(l3_usb_ring);
    l3_usb_ring[L3_IDX(PI5_USB_RING_PA)]=rp_usb_pte;
    l2_lo[L2_IDX(MEDIA_PA)]=tab(l3_media);
    for(unsigned n=0;n<4u;n++) {
        l2_lo[L2_IDX(AGA_HEAP_PA)+n]=tab(l3_heap[n]);
        for(unsigned i=0;i<512u;i++)
            l3_heap[n][i]=page(AGA_HEAP_PA+
                  n*UINT64_C(0x200000)+i*PAGE_BYTES,RW_XN);
    }
    /* Map only the BE payload's actual pages; W^X code/data separation. */
    for(uintptr_t va=start;va<finish;va+=4096u) {
        unsigned seg=(unsigned)((va-start)>>21);
        if(seg>=4u)return 2;
        l2_lo[L2_IDX(va)]=tab(l3_be[seg]);
        const uint64_t flags=va<(uintptr_t)__be_text_end?RO_EXEC:
                             va<(uintptr_t)__be_ro_end?(RO_EXEC|PXN):RW_XN;
        l3_be[seg][L3_IDX(va)]=page(va,flags);
    }
    /* v61: native Emu68 CINVA instruction continuation.
     * In v45 this is in .bss (RW/XN). trampoline_icache_invalidate
     * returns the icache_epilogue address, so the CPU fetch faults at the
     * first continuation instruction. Only this 4KiB PTE is changed.
     */
    {
        const uintptr_t ep=(uintptr_t)icache_epilogue;
        const uintptr_t last=ep+256u*sizeof(uint32_t)-1u;
        const unsigned seg=(unsigned)((ep-start)>>21);
        if(ep<(uintptr_t)__be_ro_end || last>=(uintptr_t)__be_end ||
           (ep>>12)!=(last>>12) || seg>=4u)
            return 46;
        l3_be[seg][L3_IDX(ep)]=page(ep & ~(uintptr_t)4095, RW_EPILOGUE);
    }
    /* LE caller's byte-granular result is after the embedded BE image,
     * not within the 0x80000..2MiB first-stage boot area.
     * Map ONLY its exact physical 4KiB page as writable nonexecutable.
     */
    if(report_pa<finish || report_pa>=UINT64_C(0x00c00000))return 5;
    const uintptr_t rp=report_pa & ~(uintptr_t)4095;
    const unsigned rpseg=(unsigned)((rp-start)>>21);
    if(rpseg>=4u)return 6;
    if(l2_lo[L2_IDX(rp)]==0u)
        l2_lo[L2_IDX(rp)]=tab(l3_be[rpseg]);
    else if(l2_lo[L2_IDX(rp)]!=tab(l3_be[rpseg]))
        return 7;
    /* Live Emu68 re-enters this BE MMU setup on every CPU slice.
     * An identical status-buffer PTE is expected on subsequent calls. */
    const uint64_t report_pte=page(rp,RW_XN);
    if(l3_be[rpseg][L3_IDX(rp)]!=0u &&
       l3_be[rpseg][L3_IDX(rp)]!=report_pte)return 8;
    l3_be[rpseg][L3_IDX(rp)]=report_pte;
    /* v0.14: report at 0xAA4000 is outside linked BE image.
     * Last 2MiB segment contains ONLY BE data/stack + LE status buffer.
     * Use an explicit L2 block, writable and execute-never, avoiding
     * the L3 miss seen on Pi5 (ESR=0x90000047 FAR=0xAA400A).
     * L2 block descriptor bits[1:0]=01; tables use 11.
     */
    if((uintptr_t)__be_ro_end>=UINT64_C(0x00a00000) ||
       finish>UINT64_C(0x00c00000) ||
       (rp & ~(uintptr_t)0x1fffff)!=UINT64_C(0x00a00000))
        return 12;
    /* BE data/report and CIA share L2 index 5: NEVER replace this
     * table entry with a block or separate CIA L3 table. */
    l2_lo[L2_IDX(rp)]=tab(l3_be[rpseg]);
    /* The Pi5 LE boot phase already checked FDT /chosen/initrd,
     * exact 1MiB length, both ROM headers and CRC32, before BE entry.
     * The original Emu68 AGA map uses E0 and F8 for these ROM banks.
     */
    if(L2_IDX(KICK_ROM_E0)!=L2_IDX(KICK_ROM_F8) ||
       (l2_lo[L2_IDX(KICK_ROM_E0)]!=0u &&
        l2_lo[L2_IDX(KICK_ROM_E0)]!=tab(l3_rom)) ||
       l2_lo[L2_IDX(MEDIA_PA)]!=tab(l3_media))return 9;
    l2_lo[L2_IDX(KICK_ROM_E0)]=tab(l3_rom);
    /* L2 covers E00000..FFFFFF. Guest reads of unpopulated F00000
     * otherwise generate an ARM EL1 fault before Kickstart initializes.
     */
    for(unsigned i=0;i<4096u;i++)rom_open_bus[i]=0xffu;
    for(unsigned i=0;i<512u;i++)
        l3_rom[i]=page(ptr(rom_open_bus),RO_GUEST);
    for(unsigned i=0u;i<128u;i++) {
        l3_rom[L3_IDX(KICK_ROM_E0)+i]=page(rom_pa+i*PAGE_BYTES,RO_GUEST);
        l3_rom[L3_IDX(KICK_ROM_F8)+i]=
             page(rom_pa+524288u+i*PAGE_BYTES,RO_GUEST);
    }
    /* V0.8 shadows only for guest register access. Real donor writes
     * are committed after every 68K block, with no physical PiStorm bus. */
    /* 512KiB Slow RAM shares L2 index 6 with Gayle + custom registers.
     * Exactly L3 entries [0..127] are backed by contiguous physical RAM.
     * Leave 0xC80000..0xDFFFFF unmapped except existing MMIO pages.
     * Guest ROM sizing probes will now detect the real 512KiB expansion.
     */
    l2_lo[L2_IDX(SLOW_RAM_GUEST)]=tab(l3_io);
    for(unsigned i=0;i<SLOW_RAM_PAGES;i++)
        l3_io[L3_IDX(SLOW_RAM_GUEST)+i]=
            page(SLOW_RAM_PA+(uintptr_t)i*PAGE_BYTES,RW_XN);
    /* v89: the GUEST custom alias is readable but write-protected.
     * The same physical 4KiB shadow is still writable through the
     * native BE payload pointer and only the A64 guest write faults.
     * EVERY DSKLEN write, including identical consecutive writes,
     * can therefore be delivered synchronously to PiStormAGA 1.119. */
    /* v118: NO read-only shadow alias. Force stage-1 L3 translation
     * abort on ALL guest custom reads/writes. The synchronous decoder
     * dispatches each exact LDR/STR to original AGA 1.119, so DSKBYTR
     * and CLXDAT no longer lose their read-to-clear semantics. */
    l3_io[L3_IDX(UINT64_C(0xdff000))]=0u;
    /* Kickstart probes the Gayle/reset latch at DA8000. This 4KiB
     * shadow is mapped so guest access cannot abort the ARM64 runtime.
     */
    l3_io[L3_IDX(UINT64_C(0xda8000))]=
        page(ptr(gayle_reset_shadow),RW_XN);
    /* Critical v0.16 fix: CIA pages at 0xBFD/0xBFE occupy the very same
     * L2 2MiB region as BE stack + LE status at 0xAAxxxx.
     * Keep the shared l3_be[3] table, map individual CIA pages into it.
     */
    if(L2_IDX(UINT64_C(0xbfd000))!=L2_IDX(rp) ||
       L2_IDX(UINT64_C(0xbfe000))!=L2_IDX(rp) ||
       (l3_be[rpseg][L3_IDX(UINT64_C(0xbfd000))] &&
        l3_be[rpseg][L3_IDX(UINT64_C(0xbfd000))]!=0u) ||
       (l3_be[rpseg][L3_IDX(UINT64_C(0xbfe000))] &&
        l3_be[rpseg][L3_IDX(UINT64_C(0xbfe000))]!=0u))
        return 13;
    l3_be[rpseg][L3_IDX(UINT64_C(0xbfd000))]=0u;
    l3_be[rpseg][L3_IDX(UINT64_C(0xbfe000))]=0u;
    /* v0.43 test: Kickstart CLR.B BFA001/BFA201 before BFE001.
     * Tentative one-page alias to CIA-A shadow. Do not map entire BF region.
     * Preserve actual store semantics; this is not a final CIA implementation.
     */
    if(l3_be[rpseg][L3_IDX(UINT64_C(0xbfa000))] &&
       l3_be[rpseg][L3_IDX(UINT64_C(0xbfa000))]!=0u)
        return 43;
    l3_be[rpseg][L3_IDX(UINT64_C(0xbfa000))]=0u;
    l2_lo[L2_IDX(GUEST_VA)]=tab(l3_src);
    l3_src[L3_IDX(GUEST_VA)]=page(ptr(guest_backing),RW_XN);
    l2_lo[L2_IDX(WRITER_VA)]=tab(l3_rw);
    l2_rx[L2_IDX(EXEC_VA)]=tab(l3_rx);
    for(unsigned i=0;i<JIT_BYTES/PAGE_BYTES;i++) {
        l3_rw[L3_IDX(WRITER_VA)+i]=page(ptr(jit_backing)+i*PAGE_BYTES,RW_XN);
        l3_rx[L3_IDX(EXEC_VA)+i]=page(ptr(jit_backing)+i*PAGE_BYTES,RO_EXEC);
    }
    /* LE firmware framebuffer is already allocated before BE entry. When
     * the persistent mode is selected, map it into a separate BE virtual
     * aperture. These are 2MiB L2 BLOCK descriptors (low bits 01), not
     * 4K page descriptors. Reject invalid values rather than scribbling.
     */
    pi5_fb_mapped=0u;
    if(pi5_fb_pa && pi5_fb_size) {
        uintptr_t base=pi5_fb_pa&~(uintptr_t)0x1fffffu;
        uintptr_t off=pi5_fb_pa-base;
        if((pi5_fb_depth!=16u && pi5_fb_depth!=32u) ||
           pi5_fb_width<640u || pi5_fb_width>4096u ||
           pi5_fb_height<620u || pi5_fb_height>2160u ||
           pi5_fb_pitch < pi5_fb_width*(pi5_fb_depth/8u) ||
           (uint64_t)pi5_fb_pitch*pi5_fb_height>pi5_fb_size ||
           pi5_fb_size>40u*1024u*1024u ||
           off+pi5_fb_size>FB_MAP_MB*1024u*1024u ||
           pi5_fb_pa+pi5_fb_size>UINT64_C(0x40000000))
            return 14;
        for(unsigned j=0;j<FB_MAP_MB/2u;j++) {
            uintptr_t va=(uintptr_t)FB_ALIAS_VA+(uintptr_t)j*0x200000u;
            uintptr_t pa=base+(uintptr_t)j*0x200000u;
            if(l2_lo[L2_IDX(va)]!=0u)return 15;
            l2_lo[L2_IDX(va)]=((uint64_t)pa&MASK)|FB_L2_BLOCK;
        }
        pi5_fb_va=(uintptr_t)FB_ALIAS_VA+off;
        pi5_fb_mapped=1u;
    }
    uint64_t pa_range;
    __asm__ volatile("mrs %0,id_aa64mmfr0_el1":"=r"(pa_range));
    pa_range&=15u;
    if(pa_range<2u || pa_range>5u)return 3;
    /* v61: force NON-CACHEABLE stage-1 table walks for TTBR0. The Pi5
     * v47 hardware reports a valid 0x02000701 physical ChipRAM L2 block,
     * but ESR=0x96000046 says its cached walker saw an invalid L2 leaf.
     * SH0 stays inner-shareable; IRGN0[9:8]=00 and ORGN0[11:10]=00,
     * meaning Normal Non-cacheable for translation-table walks only.
     * This is a conservative bring-up setting, not an optimized release.
     */
    const uint64_t tcr=16u|(3u<<12)|(1u<<23)|(pa_range<<32);
    /* Attr0=FF original Normal Write-Back guest RAM; Attr1=44 Normal
     * Non-Cacheable ONLY used by PI5_USB_RING_PA, to keep physical
     * core1 USB producer and BE core0 consumer coherent without
     * invalidating a shared cache line holding ARM transport metadata.
     */
    const uint64_t mair=UINT64_C(0x000044ff);
    __asm__ volatile(
        "dsb sy\n"
        "msr mair_el1,%0\n"
        "msr tcr_el1,%1\n"
        "msr ttbr0_el1,%2\n"
        "isb\n"
        "tlbi vmalle1\n"
        "dsb ish\n"
        "isb\n"
        :: "r"(mair),"r"(tcr),"r"((uint64_t)ptr(l0)):"memory");
    /* The LE bridge has already switched EL1 and EL0 into BE mode while
     * the MMU was OFF. The BE-written tables must NOT be reused in LE mode.
     */
    uint64_t sctlr;
    __asm__ volatile("mrs %0,sctlr_el1":"=r"(sctlr));
    if(!(sctlr&(UINT64_C(1)<<25)))return 4;
    /* On the persistent BE runtime only, switch to Normal WB caching.
     * The diagnostic first-stage LE/BE round-trip remains unchanged.
     * WXN remains set: the JIT writer is RW+XN, its executable alias
     * RO+X. The existing pi5_jit_sync_aliases() performs DC CVAU /
     * IC IVAU + barriers after code generation.
     * Pre-cache firmware boot operated with C/I off (v0.37 hardware).
     * Re-run after a cache/MMU hardware audit if upstream state differs.
     */
    if(((const uint8_t *)report_pa)[126]==FB_ENTRY_MAGIC) {
        __asm__ volatile("dsb sy\nic iallu\ndsb sy\nisb":::"memory");
        /* v61 A/B: retain non-cacheable table-walk policy but restore
         * D-cache for the native JIT. v48 (C=0) failed near F800DC
         * while v47 (C=1) passed it but faulted on the ChipRAM walker.
         */
        /* v61 controlled A/B: restore D-cache enabled while retaining
         * v48's non-cacheable translation-table walks. This isolates the
         * premature undefined-instruction exception with SCTLR.C=0 from
         * the ChipRAM L2 fault previously seen with cached table walks.
         * WXN stays enabled and writer/executable JIT aliases remain
         * RW+XN / RO+X. No other MMU code is changed.
         */
        sctlr|=(UINT64_C(1)<<12)|(UINT64_C(1)<<2)|UINT64_C(1);
        sctlr&=~(UINT64_C(1)<<1);
    } else {
        sctlr|=1u;
    }
    __asm__ volatile("dsb sy\nmsr sctlr_el1,%0\nisb"::"r"(sctlr):"memory");
    /* v61: preserve v48's EL1-write ChipRAM PAR probe. It
     * distinguishes a physical L2 fault from a valid translation.
     */
    if(((const uint8_t *)report_pa)[126]==FB_ENTRY_MAGIC) {
        uint64_t addr=CHIP_RAM_PA,par=0;
        __asm__ volatile("at s1e1w, %1\nisb\nmrs %0,par_el1"
                         :"=r"(par):"r"(addr):"memory");
        *(volatile uint64_t *)(uintptr_t)(report_pa+784u)=par;
    }
    /* v78: verify the actual ARM64 stage-1 result for the guest's
     * $08000000 address. The returned physical address MUST equal
     * the distinct RAM backing selected and validated by firmware.
     * AT S1E1W is a translation probe only: no guest RAM write. */
    {
        uint64_t par=0u;
        const uint64_t guest_va=UINT64_C(0x08000000);
        __asm__ volatile("at s1e1w, %1\nisb\nmrs %0,par_el1"
                         :"=r"(par):"r"(guest_va):"memory");
        *(volatile uint64_t *)(uintptr_t)(report_pa+2632u)=par;
        if((par&1u) || (par&MASK)!=pi5_fast_ram_phys_v78)
            return 80;
        const uint64_t last_va=guest_va+pi5_fast_ram_size_v81-4u;
        __asm__ volatile("at s1e1w, %1\nisb\nmrs %0,par_el1"
                         :"=r"(par):"r"(last_va):"memory");
        if((par&1u) ||
           (par&MASK)!=(pi5_fast_ram_phys_v78+
                        pi5_fast_ram_size_v81-4096u))return 81;
        const uint64_t video_va=VIDEO_VA;
        __asm__ volatile("at s1e1w, %1\nisb\nmrs %0,par_el1"
                         :"=r"(par):"r"(video_va):"memory");
        if((par&1u)||(par&MASK)!=pi5_video_phys_v82)return 83;
        const uint64_t video_last=VIDEO_VA+pi5_video_bytes_v82-4u;
        __asm__ volatile("at s1e1w, %1\nisb\nmrs %0,par_el1"
                         :"=r"(par):"r"(video_last):"memory");
        if((par&1u) ||
           (par&MASK)!=(pi5_video_phys_v82+
                        pi5_video_bytes_v82-4096u))return 84;
    }
    return 0;
}

/* In v0.2 the ARM64 JIT actually returned x0==0 but the LE display
 * observed only pre-MMU PHASE=2. The BE stage wrote later status bytes
 * while SCTLR.C was set; disabling stage-1 translation without flushing
 * the 64-byte status line lost those dirty writes to physical DRAM.
 *
 * Clean and invalidate by VA to PoC while the BE identity mapping and
 * D-cache are still live. CTR_EL0.DminLine specifies the true cache-line
 * size in units of 4 bytes, so this works beyond Pi5's 64-byte lines.
 */
static void be_clean_report_to_poc(const uint8_t *result, uint32_t bytes) {
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    const uint32_t shift=(uint32_t)((ctr>>16)&15u);
    const uintptr_t line=(uintptr_t)4u<<shift;
    const uintptr_t start=(uintptr_t)result & ~(line-1u);
    const uintptr_t finish=((uintptr_t)result+bytes+line-1u)&~(line-1u);
    __asm__ volatile("dsb sy":::"memory");
    for(uintptr_t va=start;va<finish;va+=line)
        __asm__ volatile("dc civac, %0"::"r"(va):"memory");
    __asm__ volatile("dsb sy":::"memory");
}
extern void be_restore_le_vectors(void);
static void be_mmu_off(const uint8_t *report) {
    /* All v0.3 diagnostic bytes written while BE MMU+cache were enabled
     * must be visible at the Point of Coherency when the LE boot phase
     * reads them with its original MMU-off identity addressing.
     */
    be_clean_report_to_poc(report,128u);
    uint64_t s;
    __asm__ volatile("mrs %0,sctlr_el1":"=r"(s)::"memory");
    /* Clear M, C and I together. The original v0.2 left D/I caches
     * enabled while switching to a non-translated, LE boot environment.
     * The explicit C clean above prevents silent BE results being lost.
     */
    s &= ~((UINT64_C(1)<<12)|(UINT64_C(1)<<2)|UINT64_C(1));
    __asm__ volatile("dsb sy\nmsr sctlr_el1,%0\nisb\n"
                     :: "r"(s):"memory");
    be_restore_le_vectors();
    /* The BE ROM/JIT experiment owns no persistent modified guest RAM.
     * LE trampoline can now flip EE/E0 safely without a BE MMU table.
     */
}
static pi5_jit_region_t region;
volatile uintptr_t pi5_native_jit_allocated;
#define allocated pi5_native_jit_allocated
static uint8_t heap[1048576] __attribute__((aligned(64)));
static size_t heap_used;
static struct M68KState state;
struct M68KState *__m68k_state=&state;
void *jit_tlsf;
void *tlsf;
int debug_not_implemented;
static int publish_error;
static uintptr_t publish_fail_writer_v61, publish_fail_rx_v61;
static uint32_t publish_fail_n_v61, publish_fail_rc_v61;
extern volatile uint32_t unsupported_test_calls;
extern volatile uint32_t pi5_stub_last_id_v61;
extern volatile uint64_t pi5_cache_clean_calls_v61;
extern volatile uint64_t pi5_icache_invalidate_calls_v61;
extern volatile uint64_t pi5_guest_cache_invalidate_calls_v61;
extern volatile uintptr_t pi5_stub_last_lr_v61;
typedef struct {uint64_t pc,far,insn,value,flags;} pi5_bus_record_v61_t;
extern volatile pi5_bus_record_v61_t pi5_bus_last16_v61[16];
extern volatile uint64_t pi5_bus_accepted_v61;

static void report_u32(uint8_t *b,uint32_t value) {
    b[0]=(uint8_t)(value>>24);
    b[1]=(uint8_t)(value>>16);
    b[2]=(uint8_t)(value>>8);
    b[3]=(uint8_t)value;
}
static void report_u64_v61(uint8_t *b,uint64_t v) {
    report_u32(b,(uint32_t)(v>>32));
    report_u32(b+4,(uint32_t)v);
}
static void clear(void *p,size_t n){uint8_t*b=p;while(n--)*b++=0;}
/* v121: reuse the original Emu68 TLSF allocator, including real free,
 * realloc and 64-byte aligned cache units. Both areas are private to the
 * BE native runtime. Reset ONLY at a complete guest restart, never when
 * a block is in-flight or between ordinary native CPU quanta. */
void bzero(void *p,size_t n){clear(p,n);}
static void pi5_allocator_reset_v121(void) {
    jit_tlsf=tlsf_init_with_memory((void *)(uintptr_t)WRITER_VA,JIT_BYTES);
    tlsf=tlsf_init_with_memory(heap,sizeof(heap));
    allocated=WRITER_VA;
    heap_used=0u;
}
static void pi5_allocator_metrics_v121(void) {
    uintptr_t jfree=tlsf_get_free_size(jit_tlsf);
    uintptr_t hfree=tlsf_get_free_size(tlsf);
    if(jfree>JIT_BYTES)jfree=JIT_BYTES;
    if(hfree>sizeof(heap))hfree=sizeof(heap);
    allocated=WRITER_VA+(JIT_BYTES-jfree);
    heap_used=sizeof(heap)-hfree;
}

/* Continuous native Emu68 execution slices. Unlike the old first-opcode
 * hardware gate there is no fixed five-instruction stopping condition.
 * A slice is a scheduling quantum, not a halt: LE resumes execution.
 * Genuine Kickstart runs from the ROM; MMIO shadow is experimental and
 * unsupported devices must not be presented as functioning hardware.
 */
extern void M68K_InitializeCache(void);
extern struct M68KTranslationUnit *M68K_GetTranslationUnit(uint16_t*);
typedef struct {
    uint32_t d[8],a[8],pc,sr;
    uint64_t insns;
} live_cpu_t;
static live_cpu_t live_cpu;
static uint32_t live_started,live_slices,live_errors;
static pi5_aga119_t live_aga;
static uint8_t mmio_snapshot[512] __attribute__((aligned(64)));
static uint8_t cia_b_last;
static pi5_cia_v61_t pi5_cia_early;
/* Physical PAL CIA timer source, advanced against ARM CNTVCT. The
 * 68k MMIO page remains the shadowed interface for native JIT reads. */
static pi5_cia_timers_v98_t pi5_cia_timer;
static uint8_t cia_timer_prior[16];
static const uint8_t cia_timer_regs[]={4u,5u,6u,7u,8u,9u,10u,13u,14u,15u};
static uint8_t cia_a_pra_last,cia_a_ddra_last;
static uint32_t live_last_pc;
#define LIVE_QUANTUM 256u /* retained for rollback harness */
#define PI5_USE_NATIVE_MAINLOOP 1
extern volatile uint32_t pi5_native_dispatch_calls;
extern volatile uint32_t pi5_native_dispatch_pc;
extern volatile uint32_t pi5_native_last_unit_pc;
extern volatile uint32_t pi5_native_last_unit_len;
extern volatile uint32_t pi5_native_in_block;
extern volatile uint64_t pi5_native_recent12_v61[12];
extern volatile uint32_t pi5_native_last_exec_pc_v61;
extern volatile uint32_t pi5_v110_rom_hit[4],pi5_v110_rom_nextpc[4];
extern volatile uint32_t pi5_v110_rom_d2[4],pi5_v110_rom_sr[4];
extern volatile uint32_t pi5_v110_rom_shadow[4];
extern volatile uint32_t pi5_v111_hits[4],pi5_v111_next[4];
extern volatile uint32_t pi5_v111_val[4],pi5_v111_after_sp[4];


extern volatile uint32_t pi5_native_zero_pc_count_v61;
extern volatile uint32_t pi5_native_zero_pc_sp_v61;
extern volatile uint32_t pi5_native_zero_pc_stack_at_v61;
extern volatile uint32_t pi5_native_zero_pc_stack_below_v61;
extern volatile uint32_t pi5_native_stack_site_v61[5][6];
extern volatile uint32_t pi5_a7_watch_started_v61;
extern volatile uint32_t pi5_a7_last_good_pc_v61;
extern volatile uint32_t pi5_a7_first_bad_pc_v61;
extern volatile uint32_t pi5_a7_first_bad_a7_v61;
extern volatile uint32_t pi5_a7_first_bad_saved_isp_v61;
extern volatile uint32_t pi5_a7_first_bad_saved_a7_v61;
extern volatile uint32_t pi5_a7_first_bad_sr_v61;
extern volatile uint32_t pi5_a7_first_bad_dispatch_v61;
extern volatile uint32_t pi5_a7_at_bsr_target_v61;
extern volatile uint32_t pi5_a7_isp_at_bsr_target_v61;
extern volatile uint32_t pi5_native_fast_ram_size_v84;
extern volatile uint32_t pi5_v85_direct_frame_hits;
extern volatile uint32_t pi5_v85_indirect_frame_hits;
extern volatile uint32_t pi5_v85_other_frame_hits;
extern volatile uint32_t pi5_v75_frame_stage,pi5_v75_frame_expected_sp;
extern volatile uint32_t pi5_v75_frame_actual_sp,pi5_v75_frame_return_word;
extern volatile uint32_t pi5_v75_frame_call_sp,pi5_v75_frame_call_count;
extern volatile uint32_t pi5_v73_site_hits[5],pi5_v73_site_sp[5];
extern volatile uint32_t pi5_v73_site_at_sp[5],pi5_v73_site_400[5],pi5_v73_site_404[5];
extern volatile uint32_t pi5_v72_rts_hits,pi5_v72_rts_sp,pi5_v72_rts_word,pi5_v72_rts_below,pi5_v72_rts_prev_pc;
extern volatile uint32_t pi5_v71_visit_count[3];
extern volatile uint32_t pi5_v71_a7_second[3],pi5_v71_a7_latest[3];
extern volatile uint32_t pi5_v71_ret_latest[3];
extern volatile uint32_t pi5_v71_last_jit_after_pc,pi5_v71_last_jit_after_a7;
extern volatile uint32_t pi5_v69_hit_mask;
extern volatile uint32_t pi5_v69_a7_at_ea,pi5_v69_a7_at_ee,pi5_v69_a7_at_rts;
extern volatile uint32_t pi5_v69_ret_at_ea,pi5_v69_ret_at_ee,pi5_v69_ret_at_rts;
extern volatile uint32_t pi5_v68_repair_count,pi5_v68_repair_pc;
extern volatile uint32_t pi5_v68_observed_a7,pi5_v68_observed_return;
extern volatile uint32_t pi5_v67_clr_seen, pi5_v67_clr_pre_a7, pi5_v67_clr_post_a7;
extern volatile uint32_t pi5_v67_clr_pre_pc, pi5_v67_clr_post_pc;
extern volatile uint32_t pi5_v67_clr_pre_a0, pi5_v67_clr_post_a0;



volatile uint32_t pi5_native_budget;
volatile uint32_t pi5_native_exit_reason;
extern volatile uint32_t pi5_native_stopped,pi5_native_stop_count;
static uint32_t pi5_native_cache_recycles;
/* CNTVCT-based AGA pacing: 50 Hz PAL, 312.5 scanlines/frame. */
static uint64_t pi5_aga_line_deadline,pi5_aga_ticks_per_line;
static uint64_t pi5_start_ticks,pi5_clock_hz;
static uint64_t pi5_prof_cpu_ticks,pi5_prof_aga_ticks,pi5_prof_video_ticks;
static uint32_t pi5_ticks_us(uint64_t ticks) {
    return pi5_clock_hz?(uint32_t)((ticks*UINT64_C(1000000))/pi5_clock_hz):0u;
}
static uint64_t pi5_now_ticks(void) {
    uint64_t n=0u;
    __asm__ volatile("mrs %0,cntvct_el0":"=r"(n));
    return n;
}
extern volatile uint32_t pi5_v124_rom_probe_accepts;
extern volatile uint32_t pi5_v125_last_guest_pc;
extern volatile uint32_t pi5_v126_rom_bus_writes;
extern volatile uint32_t pi5_v126_rom_bus_rom_changed;
/* v122: report the real donor beam snapshot with CNTVCT-interpolated
 * horizontal position. Preserve AGA core state and guest registers. */
volatile uint32_t pi5_v122_vhpos_reads,pi5_v122_last_vhpos,pi5_v122_last_cck;
uint32_t pi5_live_beam_read_v122(uint32_t addr,unsigned size) {
    if(!live_aga.core || (size!=1u && size!=2u && size!=4u) ||
       !aga_is_beam_reg(addr))return UINT32_C(0xffffffff);
    uint32_t clocks=(uint32_t)aga_cycles_per_line(live_aga.core);
    uint32_t cck=pi5_beam_cck_from_deadline_v122(
        pi5_now_ticks(),pi5_aga_line_deadline,
        pi5_aga_ticks_per_line,clocks);
    uint32_t v=aga_peek_beam_at(live_aga.core,addr,(int)size,cck,1);
    pi5_v122_last_cck=cck;
    if((addr&0x1feu)==0x006u) {
        pi5_v122_vhpos_reads++;
        pi5_v122_last_vhpos=v;
    }
    return v;
}
/* v116: service real CIA/AGA hardware at a tighter boundary. */
#define PI5_MEASURED_BUDGET 1024u
/* v104: Pi5-only glue for AGA 1.119's *deferred* blit completion.
 * pi5_aga119_init sets blit_immediate=0; only the host may later
 * call aga_blit_complete(). Before v104 NO host ever called it, so
 * DMACONR.BBUSY remained asserted forever after the first BLTSIZE.
 * Use real CNTVCT and the core's actual current CCK/line ratio.
 * Never complete inside the guest's BLTSIZE instruction. */
static pi5_blit_clock_v104_t pi5_blit_clock;
/* v106: real CIA timer underflows deliver the original 8520 PORTS
 * line to Paula rather than remaining invisible to the 68K CPU.
 * The CPU still sees only donor-aga_update_ipl-driven IRQ levels. */
static pi5_cia_irq_v106_t pi5_cia_irq;
static pi5_ciab_irq_v112_t pi5_ciab_irq;
static pi5_cia_disk_status_v107_t pi5_disk_status;
static pi5_ciab_control_v108_t pi5_ciab_control;
static uint32_t pi5_ciag_pcs_v109[8],pi5_ciag_states_v109[8];
static uint32_t pi5_dsklen_pc_v109;

static uint32_t pi5_dsklen_writes_v108,pi5_last_dsklen_v108;
static uint32_t pi5_dmacon_writes_v108,pi5_last_dmacon_v108;

extern volatile uint32_t emu68_last_irq_check;
static uint32_t pi5_blit_last_dmaconr_v104;

#define LIVE_CACHE_SLOTS 2048u
static struct {
    uint32_t pc;
    struct M68KTranslationUnit *unit;
} live_units[LIVE_CACHE_SLOTS];
extern void pi5_run_kick_live(void *,uint32_t,live_cpu_t *);
extern void pi5_run_native_mainloop(void);
extern volatile uintptr_t pi5_v115_bad_target;
extern volatile uint32_t pi5_v115_bad_guest_pc,pi5_v115_bad_site;
static void live_u32(uint8_t *p,uint32_t v) { report_u32(p,v); }
static void pi5_blit_service_v104(void) {
    if(!live_started || !live_aga.core || !pi5_clock_hz)return;
    const uint64_t now=pi5_now_ticks();
    const int pending=aga_blit_pending(live_aga.core);
    const uint32_t cckline=(uint32_t)aga_cycles_per_line(live_aga.core);
    if(pi5_blit_ready_v104(&pi5_blit_clock,pending,
                           now,pi5_clock_hz,cckline)) {
        /* Uses original AGA 1.119 function: drops BBUSY, raises the
         * real INTF_BLIT and releases Copper BLTDONE; no fake status. */
        aga_blit_complete(live_aga.core);
    }
}
static void pi5_cia_service_irq_v106(void) {
    if(!live_started || !live_aga.core)return;
    if(pi5_cia_irq_v106_poll(&pi5_cia_irq,&pi5_cia_timer))
        pi5_aga_irq_raise_ports_v106(live_aga.core);
}
/* v112: The missing CIA-B Timer A/B clock and EXTER (IPL6).
 * CIA-A PORTS remains independently serviced by v106. */
static void pi5_ciab_service_irq_v112(void) {
    if(!live_started || !live_aga.core)return;
    if(pi5_ciab_irq_v112_poll(&pi5_ciab_irq))
       pi5_aga_irq_raise_exter_v112(live_aga.core);
}
static void shadow16(unsigned off,uint16_t value) {
    mmio_custom[off]=(uint8_t)(value>>8);
    mmio_custom[off+1u]=(uint8_t)value;
}
static void pi5_cia_refresh_pin_v107(void) {
    /* This function is invoked directly after CIA-B drive control
     * register writes, before the native guest resumes execution.
     * Read the live donor disk state, then update the BE MMIO shadow. */
    const uint8_t pin=pi5_cia_disk_refresh_v107(
         &pi5_disk_status,&live_aga,&pi5_cia_early,mmio_ciaa);
    pi5_v120_ciaa_debug_pra=pin;
    cia_a_pra_last=pin;
    cia_a_ddra_last=mmio_ciaa[0x201u];
}
/* Exposed only to synchronous EL1 read decoder. The chipset is
 * initialized before real Kickstart starts touching custom MMIO. */
void *pi5_v118_live_aga_bridge(void) {return (void*)&live_aga;}

static void live_before_io(void) {
    pi5_blit_service_v104();
    /* Only known non-destructive register reads. Every source remains
     * the actual PiStormAGA donor core, not a hardcoded ROM response. */
    static const uint16_t regs[]={
        0x002u,0x004u,0x006u,0x00au,0x016u,
        0x018u,0x01cu,0x01eu
    };
    for(unsigned i=0;i<sizeof(regs)/sizeof(regs[0]);i++)
        shadow16(regs[i],(uint16_t)pi5_aga119_custom_read(
            &live_aga,0xdff000u+regs[i],2));
    pi5_blit_last_dmaconr_v104=(uint32_t)pi5_aga119_custom_read(
         &live_aga,UINT32_C(0x00dff002),2);

    for(unsigned i=0;i<512u;i++)mmio_snapshot[i]=mmio_custom[i];
    /* v107: same sensor reading at scheduling boundaries, but
     * ALSO immediately on every synchronous CIAB disk-control write. */
    pi5_cia_refresh_pin_v107();
    mmio_ciab[0x100u]=live_aga.ciab_prb;
    cia_b_last=mmio_ciab[0x100u];
    /* Running hardware counters: never invent constant reads to bypass
     * Kickstart. CIA-A Timer A/B run at PAL 709379Hz (phi2/E).
     * TOD tenths tick from actual completed AGA vertical frames. */
    pi5_cia_timers_v98_sync(&pi5_cia_timer,pi5_now_ticks(),pi5_clock_hz);
    pi5_cia_timers_v98_frames(&pi5_cia_timer,live_aga.frames);
    pi5_cia_service_irq_v106();
    pi5_ciab_irq_v112_sync(&pi5_ciab_irq,pi5_now_ticks(),pi5_clock_hz);
    pi5_ciab_service_irq_v112();
    for(unsigned i=0;i<sizeof(cia_timer_regs);i++) {
        const unsigned reg=cia_timer_regs[i],off=(reg<<8u)|1u;
        const uint8_t v=pi5_cia_timers_v98_peek(&pi5_cia_timer,reg);
        mmio_ciaa[off]=v;
        cia_timer_prior[reg]=v;
        /* CIA-B uses the even byte lane BFDx00. Its timers and ICR
         * are distinct from the odd CIA-A BFE x01 register bank. */
        mmio_ciab[(reg<<8u)]=
            pi5_ciab_irq_v112_peek(&pi5_ciab_irq,reg);
    }
}
/* The BE exception handler calls this on EVERY native JIT store
 * targeting a custom-register alias. Never infer events by comparing
 * shadow values: Paula DSKLEN needs two identical real writes.
 */
int pi5_live_custom_write_v89(uint32_t addr,unsigned size,uint32_t value){
    if(!live_started || !live_aga.core || addr<UINT32_C(0x00dff000) ||
       addr+size>UINT32_C(0x00dff200) ||
       (size!=1u && size!=2u && size!=4u))
        return 0;
    /* The ORIGINAL aga_write(size=4) already performs the proper
     * ordered high-word then low-word custom bus write. Preserve it.
     * The actual v105 bug fix is in the native permission-fault decoder:
     * admit 4-byte A64 stores at 680x0 word-aligned custom addresses. */
    if(pi5_aga119_custom_write(&live_aga,addr,(int)size,value)!=0)
        return 0;
    /* v108: proof of real (not synthetic) disk DMA setup writes.
     * Record every such synchronous native JIT MMIO transaction.
     * The original chipset still handles and validates the write. */
    const unsigned reg108=(unsigned)(addr-UINT32_C(0x00dff000));
    if(reg108<=0x024u && reg108+size>0x024u) {
        pi5_dsklen_pc_v109=pi5_native_last_exec_pc_v61;
        pi5_dsklen_writes_v108++;
        const unsigned bytes_before=0x024u-reg108;
        pi5_last_dsklen_v108=(size==2u && bytes_before==0u)?
             value&65535u:(size==4u && bytes_before==2u)?
             value&65535u:value&65535u;
    }
    if(reg108<=0x096u && reg108+size>0x096u) {
        pi5_dmacon_writes_v108++;
        pi5_last_dmacon_v108=value&65535u;
    }
    /* If BLTSIZE/BLTSIZH was written, a real blit has started.
     * Note the wall-clock NOW, but do NOT acknowledge it in the fault
     * handler: Kickstart may arm its blitter interrupt flag immediately
     * after this write. Preserve all repeated identical register writes. */
    const uint32_t off104=addr-UINT32_C(0x00dff000);
    if(((off104<=UINT32_C(0x058) &&
         off104+size>UINT32_C(0x058)) ||
        (off104<=UINT32_C(0x05e) &&
         off104+size>UINT32_C(0x05e))) &&
        aga_blit_pending(live_aga.core))
        pi5_blit_note_start_v104(&pi5_blit_clock,pi5_now_ticks());
    /* Host BE variable address is writable; guest DFFxxx alias is RO.
     * Preserve read-after-write results at the MMIO shadow as needed.
     * Status/read-only registers are resampled from donor core at
     * the following native scheduling quantum. */
    const unsigned off=(unsigned)(addr-UINT32_C(0x00dff000));
    for(unsigned i=0;i<size;i++)
        mmio_custom[off+i]=(uint8_t)(value>>(8u*(size-1u-i)));
    return 1;
}
/* Synchronous A64 store emulation from the existing permission fault
 * handler. Real 8520 high-byte writes must not be detected by comparison
 * against shadows: MOVE.B #$FF,$BFE501 may match the old value! */
int pi5_live_cia_write_v98(uint32_t a,unsigned size,uint32_t value) {
    if(!live_started || size!=1u)return 0;
    const uint32_t base=a&UINT32_C(0xfffff000);
    int chip=0;
    if(base==UINT32_C(0x00bfe000) ||
       base==UINT32_C(0x00bfa000))chip=0;
    else if(base==UINT32_C(0x00bfd000))chip=1;
    else return 0;
    if((a&1u)!=(chip?0u:1u))return 0;
    unsigned reg=(a>>8)&15u,off=a&4095u;
    const uint8_t v=(uint8_t)value;
    if(chip==0) {
        if(reg<=3u) {
            if(!pi5_cia_v61_write(&pi5_cia_early,0,reg,v))return 0;
            if(reg==0u)cia_a_pra_last=v;
            if(reg==2u)cia_a_ddra_last=v;
            if(reg==0u || reg==2u)pi5_cia_refresh_pin_v107();
        } else if(reg>=4u && reg<=15u) {
            pi5_cia_timers_v98_sync(&pi5_cia_timer,
                                     pi5_now_ticks(),pi5_clock_hz);
            pi5_cia_timers_v98_write(&pi5_cia_timer,reg,v);
            pi5_cia_service_irq_v106();
            cia_timer_prior[reg]=v;
        }
        /* CIA control writes alter latch/mask, but a subsequent READ
         * must see the current 8520 register, never the write command.
         * In particular ICR $BFED01 is pending status, not $81. */
        if(reg>=4u && reg<=15u)mmio_ciaa[off]=
           pi5_cia_timers_v98_peek(&pi5_cia_timer,reg);
        else if(reg!=0u)mmio_ciaa[off]=v;
    } else {
        if(reg<=3u) {
            /* v108: original 8520 port-B latch is NOT the physical
             * output until DDRB enables the pin. Both PRB and DDRB
             * changes can drive /SEL and /MTR transitions. */
            if(!pi5_ciab_control_v108_write(&pi5_ciab_control,
                    &pi5_cia_early,&live_aga,reg,v))return 0;
            if(reg==1u || reg==3u) {
                mmio_ciab[0x100u]=pi5_ciab_control.effective;
                mmio_ciab[0x300u]=pi5_ciab_control.ddrb;
                cia_b_last=pi5_ciab_control.effective;
                pi5_cia_refresh_pin_v107();
                /* V109: capture both the actual ROM instruction site
                 * from native one-opcode dispatch and the full donor
                 * state AFTER this CIA-B transaction. It does not
                 * claim an actual 68K read occurred at this point. */
                const unsigned slot=(pi5_ciab_control.writes-1u)&7u;
                pi5_ciag_pcs_v109[slot]=pi5_native_last_exec_pc_v61;
                pi5_ciag_states_v109[slot]=pi5_aga_drive_trace_v109(
                       live_aga.core,pi5_disk_status.last_pin);
            } else mmio_ciab[off]=v;
        } else if(reg>=4u && reg<=15u) {
            pi5_ciab_irq_v112_sync(&pi5_ciab_irq,
                                    pi5_now_ticks(),pi5_clock_hz);
            pi5_ciab_irq_v112_write(&pi5_ciab_irq,reg,v);
            pi5_ciab_service_irq_v112();
            mmio_ciab[off]=pi5_ciab_irq_v112_peek(&pi5_ciab_irq,reg);
        } else mmio_ciab[off]=v;
    }
    return 1;
}
extern uint8_t pi5_cia_timers_v118_read(pi5_cia_timers_v98_t *,unsigned);
/* Guest CIA reads are fully synchronous and acknowledge ICR on READ.
 * The donor virtual drive determines CIA-A disk sensors and IRQ
 * pending state is cleared by the *actual* source register read. */
int pi5_live_cia_read_v118(uint32_t a,unsigned size,uint64_t *value) {
 if(!live_started || size!=1u || !value)return 0;
 int chip=0;unsigned reg=0;
 if(!pi5_cia_v61_decode(a,1,&chip,&reg))return 0;
 uint8_t v=0xffu;
 if(reg<=3u) {
  if(!chip && reg==0u)pi5_cia_refresh_pin_v107();
  if(!pi5_cia_v61_read(&pi5_cia_early,chip,reg,&v))return 0;
 } else if(reg>=4u && reg<=15u) {
  const uint64_t now=pi5_now_ticks();
  if(chip) {
   pi5_ciab_irq_v112_sync(&pi5_ciab_irq,now,pi5_clock_hz);
   v=pi5_cia_timers_v118_read(&pi5_ciab_irq.timers,reg);
   pi5_ciab_service_irq_v112();
  } else {
   pi5_cia_timers_v98_sync(&pi5_cia_timer,now,pi5_clock_hz);
   v=pi5_cia_timers_v118_read(&pi5_cia_timer,reg);
   pi5_cia_service_irq_v106();
  }
 } else return 0;
 *value=v;
 if(!chip)mmio_ciaa[(reg<<8u)|1u]=v;
 if(!chip && reg==0u)pi5_v120_ciaa_debug_pra=v;
 else mmio_ciab[reg<<8u]=v;
 return 1;
}

static void live_after_io(void) {
    pi5_blit_service_v104();
    /* v89: native MMIO writes already delivered in order by the
     * synchronous write-protect trap; do NOT replay shadow diffs. */
    /* Each start-up instruction is individually committed. This avoids
     * losing the CLR/DDR write ordering inside a 4096-insn quantum.
     * A true synchronous MMIO trap remains the long-term solution.
     */
    if(mmio_ciaa[1]!=cia_a_pra_last)
        (void)pi5_cia_v61_write(&pi5_cia_early,0,0,mmio_ciaa[1]);
    if(mmio_ciaa[0x201]!=cia_a_ddra_last)
        (void)pi5_cia_v61_write(&pi5_cia_early,0,2,mmio_ciaa[0x201]);
    if(mmio_ciab[0x100]!=cia_b_last)
        pi5_aga119_ciab_prb(&live_aga,mmio_ciab[0x100]);
    /* CIA MMIO writes are now all committed synchronously by the
     * read-only page's EL1 fault handler; never replay shadows. */
}
static void live_start(void) {
    /* The Step-9 self-test uses the same core; reset its state before
     * real ROM activity so DMA test state is not inherited by Kickstart. */
    aga_reset(live_aga.core);
    clear(&pi5_blit_clock,sizeof(pi5_blit_clock));
    pi5_blit_last_dmaconr_v104=0u;
    for(unsigned i=0;i<CHIP_RAM_BYTES;i++)
        ((volatile uint8_t*)(uintptr_t)CHIP_RAM_PA)[i]=0;
    pi5_aga119_insert_adf(&live_aga,0,
        (const uint8_t*)(uintptr_t)SYSINFO_ADF_PA,SYSINFO_ADF_BYTES,1);
    clear(&live_cpu,sizeof(live_cpu));
    clear(live_units,sizeof(live_units));
    clear(mmio_custom,sizeof(mmio_custom));
    clear(mmio_ciaa,sizeof(mmio_ciaa));
    clear(mmio_ciab,sizeof(mmio_ciab));
    pi5_cia_v61_reset(&pi5_cia_early);
    pi5_cia_timers_v98_reset(&pi5_cia_timer);
    pi5_ciab_irq_v112_reset(&pi5_ciab_irq);
    clear(&pi5_cia_irq,sizeof(pi5_cia_irq));
    clear(&pi5_disk_status,sizeof(pi5_disk_status));
    clear(&pi5_ciab_control,sizeof(pi5_ciab_control));
    clear(pi5_ciag_pcs_v109,sizeof(pi5_ciag_pcs_v109));
    clear(pi5_ciag_states_v109,sizeof(pi5_ciag_states_v109));
    pi5_dsklen_pc_v109=0u;
    pi5_ciab_control.effective=0xffu;
    pi5_dsklen_writes_v108=pi5_last_dsklen_v108=0u;
    pi5_dmacon_writes_v108=pi5_last_dmacon_v108=0u;
    clear(cia_timer_prior,sizeof(cia_timer_prior));
    /* v88 Kickstart-first: start from the mapped REAL ROM reset vector.
     * It was CRC/header checked by the LE firmware boot side. Recheck
     * the BE mapped guest reset vector, no guest ROM fabrication. */
    const uint32_t reset_pc=*(volatile const uint32_t *)(uintptr_t)(KICK_ROM_F8+4u);
    if(reset_pc!=KICK_ENTRY) {
        live_errors=0x88u;
        live_started=0u;
        return;
    }
    live_cpu.pc=reset_pc;
    live_cpu.sr=SR_S|SR_IPL;
    live_cpu.a[7]=0x400u;
#if PI5_USE_NATIVE_MAINLOOP
    /* Transition from the diagnostic live_cpu structure to the REAL
     * Emu68 CPU context. Guest registers and caches persist between
     * translation-unit quanta. */
    clear(&state,sizeof(state));
    state.PC=reset_pc;
    state.SR=SR_S|SR_IPL;
    state.A[7].u32=0x400u;
    state.ISP.u32=0x400u;
    /* Until the Pi5 has an independent AGA core, every guest STOP must
     * be visible at a native dispatch boundary. This is still the REAL
     * Emu68 JIT loop, but temporarily uses one-opcode translation units.
     */
    state.JIT_CONTROL=(1u<<JCCB_INSN_DEPTH);
    state.JIT_CONTROL2=0u;
    state.CACR=CACR_IE;
    state.INSN_COUNT=0u;
    pi5_allocator_reset_v121();
    M68K_InitializeCache();
    uint64_t fr=0u,now=0u;
    __asm__ volatile("mrs %0,cntfrq_el0":"=r"(fr));
    __asm__ volatile("mrs %0,cntvct_el0":"=r"(now));
    pi5_start_ticks=now;
    pi5_clock_hz=fr;
    pi5_native_dispatch_calls=0u;
    pi5_native_dispatch_pc=0u;
    pi5_native_last_unit_pc=0u;
    pi5_native_last_unit_len=0u;
    pi5_native_in_block=0u;
    pi5_native_last_exec_pc_v61=0u;
    for(unsigned n=0;n<4u;n++) {
        pi5_v111_hits[n]=pi5_v111_next[n]=0u;
        pi5_v111_val[n]=pi5_v111_after_sp[n]=0u;
        pi5_v110_rom_hit[n]=0u;
        pi5_v110_rom_nextpc[n]=0u;
        pi5_v110_rom_d2[n]=0u;
        pi5_v110_rom_sr[n]=0u;
        pi5_v110_rom_shadow[n]=0u;
    }
    pi5_native_zero_pc_count_v61=0u;
    pi5_native_zero_pc_sp_v61=0u;
    pi5_native_zero_pc_stack_at_v61=0u;
    pi5_native_zero_pc_stack_below_v61=0u;
    for(unsigned i=0;i<12u;i++)pi5_native_recent12_v61[i]=0u;
    for(unsigned i=0;i<5u;i++)
        for(unsigned j=0;j<6u;j++)
            pi5_native_stack_site_v61[i][j]=0u;
    pi5_a7_watch_started_v61=0u;
    pi5_a7_last_good_pc_v61=0u;
    pi5_a7_first_bad_pc_v61=0u;
    pi5_a7_first_bad_a7_v61=0u;
    pi5_a7_first_bad_saved_isp_v61=0u;
    pi5_a7_first_bad_saved_a7_v61=0u;
    pi5_a7_first_bad_sr_v61=0u;
    pi5_a7_first_bad_dispatch_v61=0u;
    pi5_a7_at_bsr_target_v61=0u;
    pi5_a7_isp_at_bsr_target_v61=0u;
    pi5_v85_direct_frame_hits=0u;
    pi5_v85_indirect_frame_hits=0u;
    pi5_v85_other_frame_hits=0u;
    pi5_v75_frame_stage=0u;
    pi5_v75_frame_expected_sp=0u;
    pi5_v75_frame_actual_sp=0u;
    pi5_v75_frame_return_word=0u;
    pi5_v75_frame_call_sp=0u;
    pi5_v75_frame_call_count=0u;
    for(unsigned i=0;i<5u;i++) {
        pi5_v73_site_hits[i]=0u;pi5_v73_site_sp[i]=0u;
        pi5_v73_site_at_sp[i]=0u;pi5_v73_site_400[i]=0u;
        pi5_v73_site_404[i]=0u;
    }
    pi5_v72_rts_hits=0u;
    pi5_v72_rts_sp=0u;
    pi5_v72_rts_word=0u;
    pi5_v72_rts_below=0u;
    pi5_v72_rts_prev_pc=0u;
    for(unsigned i=0;i<3u;i++) {
        pi5_v71_visit_count[i]=0u;
        pi5_v71_a7_second[i]=0u;
        pi5_v71_a7_latest[i]=0u;
        pi5_v71_ret_latest[i]=0u;
    }
    pi5_v71_last_jit_after_pc=0u;
    pi5_v71_last_jit_after_a7=0u;
    pi5_v69_hit_mask=0u;
    pi5_v69_a7_at_ea=0u;pi5_v69_a7_at_ee=0u;pi5_v69_a7_at_rts=0u;
    pi5_v69_ret_at_ea=0u;pi5_v69_ret_at_ee=0u;pi5_v69_ret_at_rts=0u;
    pi5_v68_repair_count=0u;pi5_v68_repair_pc=0u;
    pi5_v68_observed_a7=0u;pi5_v68_observed_return=0u;
    pi5_v67_clr_seen=0u;
    pi5_v67_clr_pre_a7=0u;pi5_v67_clr_post_a7=0u;
    pi5_v67_clr_pre_pc=0u;pi5_v67_clr_post_pc=0u;
    pi5_v67_clr_pre_a0=0u;pi5_v67_clr_post_a0=0u;



    pi5_prof_cpu_ticks=0u;
    pi5_prof_aga_ticks=0u;
    pi5_prof_video_ticks=0u;
    pi5_aga_ticks_per_line=fr/15625u; /* PAL horizontal scans/sec */
    if(!pi5_aga_ticks_per_line)pi5_aga_ticks_per_line=1u;
    pi5_aga_line_deadline=now+pi5_aga_ticks_per_line;
    pi5_native_cache_recycles=0;
    pi5_native_exit_reason=0;
    pi5_v115_bad_target=0u;
    pi5_v115_bad_guest_pc=0u;
    pi5_v115_bad_site=0u;
    pi5_native_stopped=0;
    pi5_native_stop_count=0;
#endif
    live_started=1u;
    live_slices=0u;
    live_errors=0u;
    live_last_pc=KICK_ENTRY;
    /* v116 FIX: M68K_InitializeCache() was already called after
     * clearing both allocator pointers at the beginning of live_start.
     * Calling it AGAIN and resetting heap_used afterwards made the
     * translator's local_state allocation overlap its next ExitBlock:
     * a genuine memory-corruption bug in the Pi5 bump allocator.
     * Do not reset either allocator after initializing the cache. */
}
static int live_slice(uint8_t *result) {
    if(!live_started)return 92;
    result[88]='R';
#if PI5_USE_NATIVE_MAINLOOP
    /* Run the REAL Emu68 JIT dispatch loop for 4096 translated
     * single-instruction units per quantum (v38 used 1024).
     * Core3 chipset scheduling and RP1 USB are still outstanding.
     */
    const uint32_t old_pc=state.PC;
    live_last_pc=old_pc;
    /* Native Kickstart must be able to JMP/JSR into executable code
     * allocated in real Fast or Slow RAM. Previous v87 code rejected
     * every such PC and would prevent DOS/Workbench/ADF execution. */
    if(!pi5_guest_pc_mapped_v88(old_pc,pi5_fast_ram_size_v81))
        live_errors=93u;
    else {
        /* Snapshot BE GPIO/MMIO only around bounded native CPU work. */
        live_before_io();
        /* CIA timer interrupt can arrive while sampling the live
         * 8520 before a CPU quantum. Publish its actual AGA IPL
         * immediately rather than waiting for the *next* quantum. */
        state.INTF.AGA=(uint8_t)(live_aga.ipl&7u);
        pi5_native_exit_reason=0;
        /* During Kickstart CIA init, commit PRA then DDRA in order.
         * Resume the normal high-throughput 4096-insn path afterwards.
         */
        pi5_native_budget =
            (state.PC>=UINT32_C(0x00f8015c) &&
             state.PC<UINT32_C(0x00f80200)) ? 1u : PI5_MEASURED_BUDGET;
        uint64_t cpu_before=pi5_now_ticks();
        pi5_run_native_mainloop();
        pi5_prof_cpu_ticks=pi5_now_ticks()-cpu_before;
        live_after_io();
        if(unsupported_test_calls || publish_error)live_errors=94u;
        /* The original Emu68 uses a reclaimable TLSF JIT heap. The Pi5
         * bring-up allocator is monotonic; when near exhaustion, MainLoop
         * must yield BEFORE M68K_GetTranslationUnit's retry-forever path.
         * Recreate its cache at a safe guest-block boundary.
         */
        /* Original Emu68 TLSF now reclaims LRU units; do not erase the
         * allocator or translator tables on ordinary CPU slice exits. */
        pi5_allocator_metrics_v121();
        if(pi5_native_exit_reason==4u)live_errors=97u;
        if(pi5_native_exit_reason==5u)live_errors=98u; /* PC reached zero */
        if(pi5_native_exit_reason==6u)live_errors=99u; /* First invalid BSR frame */
        if(pi5_native_exit_reason==7u)live_errors=100u; /* Invalid JIT RX target */
        if(pi5_native_exit_reason!=1u &&
           pi5_native_exit_reason!=2u &&
           pi5_native_exit_reason!=3u &&
           !live_errors)live_errors=96u;
        /* AGA must advance against a hardware timer, not a fictitious
         * per-16-insn cadence. Process at most 312 scanlines per return
         * to bound latency; resync after very large clock overruns.
         */
        uint64_t now=0u;
        __asm__ volatile("mrs %0,cntvct_el0":"=r"(now));
        unsigned advanced=0u;
        uint64_t aga_before=pi5_now_ticks();
        while((int64_t)(now-pi5_aga_line_deadline)>=0 && advanced<312u) {
            pi5_aga119_run_line(&live_aga);
            pi5_ciab_irq_v112_hsync(&pi5_ciab_irq);
            pi5_aga_line_deadline+=pi5_aga_ticks_per_line;
            advanced++;
        }
        if((int64_t)(now-pi5_aga_line_deadline)>=0)
            pi5_aga_line_deadline=now+pi5_aga_ticks_per_line;
        pi5_blit_service_v104();
        pi5_prof_aga_ticks=pi5_now_ticks()-aga_before;
        state.INTF.AGA=(uint8_t)(live_aga.ipl & 7u);
    }
    live_slices++;
    result[89]=(uint8_t)live_errors;
    live_u32(result+92u,state.PC);
    live_u32(result+96u,(uint32_t)state.INSN_COUNT);
    live_u32(result+100u,live_slices);
    live_u32(result+104u,old_pc);
    live_u32(result+108u,live_last_pc);
    live_u32(result+112u,live_aga.frames);
    /* Publish only an actual completed original PiStormAGA framebuffer.
     * BE returns to LE with AGA_HEAP physically cache-cleaned to PoC.
     * No synthetic Kickstart output or fabricated pixels.
     */
    const uint32_t *aga_fb=pi5_aga119_framebuffer(&live_aga);
    const uintptr_t aga_addr=(uintptr_t)aga_fb;
    const uintptr_t aga_end=(uintptr_t)(AGA_HEAP_PA+AGA_HEAP_BYTES);
    if(aga_fb &&
       aga_addr>=(uintptr_t)AGA_HEAP_PA &&
       aga_addr+800u*286u*4u<=aga_end) {
        live_u32(result+36u,(uint32_t)aga_addr);
        result[81]=(uint8_t)(aga_last_frame_had_data(live_aga.core)!=0);
    } else {
        live_u32(result+36u,0u);
        result[81]=0u;
    }
    live_u32(result+116u,(uint32_t)(allocated-WRITER_VA));
    live_u32(result+120u,pi5_native_cache_recycles);
    result[86]=(uint8_t)pi5_native_exit_reason;
    result[87]=(uint8_t)(pi5_native_stop_count & 255u);
    /* Persistent BE->LE non-exception failure evidence.
     * All fields are within the SAME one-page, 4096-aligned report.
     * No snapshots of xN from inside helper calls masquerading as
     * guest Dn/An registers: native MainLoop has SAVED state.
     */
    if(live_errors) {
        uint64_t cause=unsupported_test_calls?1u:(publish_error?2u:
                       (pi5_native_exit_reason==4u?3u:4u));
        report_u64_v61(result+920,cause);
        report_u64_v61(result+928,unsupported_test_calls);
        report_u64_v61(result+936,pi5_stub_last_id_v61);
        report_u64_v61(result+944,pi5_stub_last_lr_v61);
        report_u64_v61(result+952,publish_error);
        report_u64_v61(result+960,publish_fail_writer_v61);
        report_u64_v61(result+968,publish_fail_n_v61);
        report_u64_v61(result+976,publish_fail_rc_v61);
        report_u64_v61(result+984,publish_fail_rx_v61);
        report_u64_v61(result+992,pi5_native_exit_reason);
        const uint64_t total=pi5_bus_accepted_v61;
        report_u64_v61(result+1000,total);
        /* 1760..1783 previously unassigned (v114 report). */
        report_u64_v61(result+1760u,pi5_v115_bad_target);
        report_u64_v61(result+1768u,pi5_v115_bad_guest_pc);
        report_u64_v61(result+1776u,pi5_v115_bad_site);
        /* v128: mouse pointer uses sprite-0 hardware COLOR17..19.
         * Report original AGA palette values, not a forced-red hack.
         * Also record BPLCON3/4 bank/LOCT and sprite-base selection.
         * 1784..1815 were unused in the diagnostic BE wire packet. */
        report_u64_v61(result+1784u,live_aga.core?
                   aga_peek_color(live_aga.core,17):0xffffffffu);
        report_u64_v61(result+1792u,live_aga.core?
                   aga_peek_color(live_aga.core,18):0xffffffffu);
        report_u64_v61(result+1800u,live_aga.core?
                   aga_peek_color(live_aga.core,19):0xffffffffu);
        report_u64_v61(result+1808u,live_aga.core?
                   ((uint32_t)aga_peek_reg(live_aga.core,BPLCON3)<<16u |
                    (uint32_t)aga_peek_reg(live_aga.core,BPLCON4)):0xffffffffu);
        report_u64_v61(result+1816,pi5_cache_clean_calls_v61);
        report_u64_v61(result+1824,pi5_icache_invalidate_calls_v61);
        report_u64_v61(result+1832,pi5_guest_cache_invalidate_calls_v61);
        report_u64_v61(result+1840,pi5_native_zero_pc_count_v61);
        report_u64_v61(result+1848,pi5_native_zero_pc_sp_v61);
        report_u64_v61(result+1856,pi5_native_zero_pc_stack_at_v61);
        report_u64_v61(result+1864,pi5_native_zero_pc_stack_below_v61);
        report_u64_v61(result+1872,pi5_native_last_exec_pc_v61);
        report_u64_v61(result+1880,pi5_native_dispatch_pc);
        report_u64_v61(result+1888,pi5_native_dispatch_calls);
        report_u64_v61(result+1896,pi5_native_last_unit_pc);
        /* ring is chronological, wrapping every 12 native dispatches.
         * High 32 bits PC; low 32 bits *live* 68K A7.
         */
        for(unsigned i=0;i<12u;i++) {
            const unsigned index=
              ((pi5_native_dispatch_calls>=12u?
                 pi5_native_dispatch_calls%12u:0u)+i)%12u;
            report_u64_v61(result+1904u+8u*i,pi5_native_recent12_v61[index]);
        }
        report_u64_v61(result+2000,pi5_native_last_unit_len);
        report_u64_v61(result+2008,pi5_native_in_block);
        for(unsigned i=0;i<5u;i++)
            for(unsigned j=0;j<6u;j++)
                report_u64_v61(result+2048u+8u*(i*6u+j),
                               pi5_native_stack_site_v61[i][j]);
        report_u64_v61(result+2304u,pi5_a7_watch_started_v61);
        report_u64_v61(result+2312u,pi5_a7_at_bsr_target_v61);
        report_u64_v61(result+2320u,pi5_a7_isp_at_bsr_target_v61);
        report_u64_v61(result+2328u,pi5_a7_last_good_pc_v61);
        report_u64_v61(result+2336u,pi5_a7_first_bad_pc_v61);
        report_u64_v61(result+2344u,pi5_a7_first_bad_a7_v61);
        report_u64_v61(result+2352u,pi5_a7_first_bad_saved_isp_v61);
        report_u64_v61(result+2360u,pi5_a7_first_bad_saved_a7_v61);
        report_u64_v61(result+2368u,pi5_a7_first_bad_sr_v61);
        report_u64_v61(result+2376u,pi5_a7_first_bad_dispatch_v61);
        /* The v73 report uses the previously vacant 2400..2599 region,
         * safely below the v67 fault words at 2656. 5x5x8 = 200 bytes. */
        for(unsigned i=0;i<5u;i++) {
            unsigned at=2400u+i*40u;
            report_u64_v61(result+at+0u,pi5_v73_site_hits[i]);
            report_u64_v61(result+at+8u,pi5_v73_site_sp[i]);
            report_u64_v61(result+at+16u,pi5_v73_site_at_sp[i]);
            report_u64_v61(result+at+24u,pi5_v73_site_400[i]);
            report_u64_v61(result+at+32u,pi5_v73_site_404[i]);
        }
        /* 2384..2399 unoccupied between v61's 2376 and v73's
         * 2400: two observed legit ROM call categories. */
        report_u64_v61(result+2384u,pi5_v85_direct_frame_hits);
        report_u64_v61(result+2392u,pi5_v85_indirect_frame_hits);
        report_u64_v61(result+2016u,pi5_v75_frame_stage);
        report_u64_v61(result+2024u,pi5_v75_frame_expected_sp);
        report_u64_v61(result+2032u,pi5_v75_frame_actual_sp);
        report_u64_v61(result+2040u,pi5_v75_frame_return_word);
        report_u64_v61(result+3056u,pi5_v75_frame_call_sp);
        report_u64_v61(result+3064u,pi5_v75_frame_call_count);
        report_u64_v61(result+3016u,pi5_v72_rts_hits);
        report_u64_v61(result+3024u,pi5_v72_rts_sp);
        report_u64_v61(result+3032u,pi5_v72_rts_word);
        report_u64_v61(result+3040u,pi5_v72_rts_below);
        report_u64_v61(result+3048u,pi5_v72_rts_prev_pc);
        for(unsigned i=0;i<3u;i++) {
            report_u64_v61(result+2896u+8u*i,pi5_v71_visit_count[i]);
            report_u64_v61(result+2920u+8u*i,pi5_v71_a7_second[i]);
            report_u64_v61(result+2944u+8u*i,pi5_v71_a7_latest[i]);
            report_u64_v61(result+2968u+8u*i,pi5_v71_ret_latest[i]);
        }
        report_u64_v61(result+2992u,pi5_v71_last_jit_after_pc);
        report_u64_v61(result+3000u,pi5_v71_last_jit_after_a7);
        report_u64_v61(result+2832u,pi5_v69_hit_mask);
        report_u64_v61(result+2840u,pi5_v69_a7_at_ea);
        report_u64_v61(result+2848u,pi5_v69_a7_at_ee);
        report_u64_v61(result+2856u,pi5_v69_a7_at_rts);
        report_u64_v61(result+2864u,pi5_v69_ret_at_ea);
        report_u64_v61(result+2872u,pi5_v69_ret_at_ee);
        report_u64_v61(result+2880u,pi5_v69_ret_at_rts);
        report_u64_v61(result+2800u,pi5_v68_repair_count);
        report_u64_v61(result+2808u,pi5_v68_repair_pc);
        report_u64_v61(result+2816u,pi5_v68_observed_a7);
        report_u64_v61(result+2824u,pi5_v68_observed_return);
        report_u64_v61(result+2744u,pi5_v67_clr_seen);
        report_u64_v61(result+2752u,pi5_v67_clr_pre_a7);
        report_u64_v61(result+2760u,pi5_v67_clr_post_a7);
        report_u64_v61(result+2768u,pi5_v67_clr_pre_pc);
        report_u64_v61(result+2776u,pi5_v67_clr_post_pc);
        report_u64_v61(result+2784u,pi5_v67_clr_pre_a0);
        report_u64_v61(result+2792u,pi5_v67_clr_post_a0);



        for(unsigned i=0;i<8u;i++) {
            report_u32(result+1024u+4u*i,state.D[i].u32);
            report_u32(result+1056u+4u*i,state.A[i].u32);
        }
        report_u32(result+1088u,state.PC);
        report_u32(result+1092u,state.SR);
        report_u64_v61(result+1096u,state.INSN_COUNT);
        const uint64_t start=total>16u?total-16u:0u;
        for(unsigned i=0;i<16u;i++) {
            const unsigned at=1152u+40u*i;
            if(start+i>=total) {
                for(unsigned j=0;j<40u;j++)result[at+j]=0;
                continue;
            }
            const volatile pi5_bus_record_v61_t *event=
                &pi5_bus_last16_v61[(start+i)&15u];
            report_u64_v61(result+at+0,event->pc);
            report_u64_v61(result+at+8,event->far);
            report_u64_v61(result+at+16,event->insn);
            report_u64_v61(result+at+24,event->value);
            report_u64_v61(result+at+32,event->flags);
        }
    }
    return live_errors?(int)live_errors:0;
#else
    const uint32_t old_pc=live_cpu.pc;
    for(unsigned step=0;step<LIVE_QUANTUM;step++) {
        const uint32_t pc=live_cpu.pc;
        live_last_pc=pc;
        if((pc&1u)!=0u || (pc>=CHIP_RAM_BYTES &&
            !((pc>=KICK_ROM_E0 && pc<KICK_ROM_E0+0x80000u) ||
              (pc>=KICK_ROM_F8 && pc<KICK_ROM_F8+0x80000u)))) {
            live_errors=93u;break;
        }
        /* Reclaim JIT memory between translated blocks: no stale
         * pointers are retained when the source generation is reset. */
        if(allocated>=WRITER_VA+JIT_BYTES-8192u ||
           heap_used>=sizeof(heap)-16384u) {
            clear(live_units,sizeof(live_units));
            pi5_allocator_reset_v121();
            M68K_InitializeCache();
        }
        const unsigned slot=(pc>>1u)&(LIVE_CACHE_SLOTS-1u);
        struct M68KTranslationUnit *unit=NULL;
        if(live_units[slot].pc==pc)
            unit=live_units[slot].unit;
        if(!unit) {
            unit=M68K_GetTranslationUnit((uint16_t*)(uintptr_t)pc);
            if(!unit || !unit->mt_ARMInsnCnt ||
               unit->mt_M68kInsnCnt!=1u || publish_error ||
               unsupported_test_calls) {
                live_errors=94u;break;
            }
            live_units[slot].pc=pc;
            live_units[slot].unit=unit;
        }
        live_before_io();
        pi5_run_kick_live(unit->mt_ARMEntryPoint,pc,&live_cpu);
        live_after_io();
        if(live_cpu.pc==pc && live_cpu.insns==0u) {
            live_errors=95u;break;
        }
        if((step&15u)==15u)pi5_aga119_run_line(&live_aga);
    }
    live_slices++;
    result[88]='R';
    result[89]=(uint8_t)live_errors;
    live_u32(result+92u,live_cpu.pc);
    live_u32(result+96u,(uint32_t)live_cpu.insns);
    live_u32(result+100u,live_slices);
    live_u32(result+104u,old_pc);
    live_u32(result+108u,live_last_pc);
    live_u32(result+112u,live_aga.frames);
    return live_errors?(int)live_errors:0;
#endif
}

void M68K_PrintContext(void *ctx){(void)ctx;}
void kprintf(const char *fmt,...){(void)fmt;}
uint8_t cache_read_8(enum CacheType t,uint32_t a){
 (void)t;return *(volatile uint8_t *)(uintptr_t)a;
}
uint16_t cache_read_16(enum CacheType t,uint32_t a){
 (void)t;return *(volatile uint16_t *)(uintptr_t)a;
}
uint32_t cache_read_32(enum CacheType t,uint32_t a){
 (void)t;return *(volatile uint32_t *)(uintptr_t)a;
}
uint64_t cache_read_64(enum CacheType t,uint32_t a){
 (void)t;return *(volatile uint64_t *)(uintptr_t)a;
}
void arm_flush_dcache_for_jit(uintptr_t a,uint32_t n){
 (void)a;(void)n;
}
void arm_flush_icache_for_jit(uintptr_t a,uint32_t n){
 void *rx=NULL;
 int rc=pi5_jit_publish_code(&region,(void*)(a&~EXEC_OR),n,1,&rx);
 if(rc!=0 || (uintptr_t)rx!=a) {
    if(!publish_error) {
        publish_fail_writer_v61=a;
        publish_fail_rx_v61=(uintptr_t)rx;
        publish_fail_n_v61=n;
        publish_fail_rc_v61=(uint32_t)rc;
    }
    publish_error=1;
 }
}
typedef struct {uint32_t d0,d1,pc,sr;uint64_t insns;} capture_t;
extern void pi5_run_emulated_block(void*,uint32_t,capture_t*);
extern void M68K_InitializeCache(void);
extern struct M68KTranslationUnit *M68K_GetTranslationUnit(uint16_t*);
extern struct M68KTranslationUnit *M68K_VerifyUnitCRC32(struct M68KTranslationUnit*);

/* Keep the status buffer accessible before BE MMU, through BE MMU and
 * after the return to LE. Fields are byte-written to avoid endian ambiguity.
 * Bytes 0..8: original completion signature
 * 10: last completed phase; 11: MMU reason; 12: guest opcode count;
 * 13: generated ARM instruction count; 14: unsupported call count;
 * 15: exact final error code.
 * 16-35: D0, D1, PC, SR, committed instructions as BE wire u32 values.
 */
/* BE-mode 68K/AGA output directly to firmware HDMI.
 * No LE/BE switch, no 10MiB per-slice cache clean. The framebuffer is
 * GPU-shared, so publish only rows we actually drew to Point of Coherency.
 */
static void pi5_fb_flush(uint32_t y0,uint32_t y1) {
    if(!pi5_fb_mapped || y1<=y0 || y1>pi5_fb_height)return;
    uint64_t ctr=0;
    __asm__ volatile("mrs %0,ctr_el0":"=r"(ctr));
    uintptr_t line=(uintptr_t)4u<<((ctr>>16)&15u);
    if(line<32u || line>2048u)return;
    uintptr_t a=(pi5_fb_va+(uintptr_t)y0*pi5_fb_pitch)&~(line-1u);
    uintptr_t end=pi5_fb_va+(uintptr_t)y1*pi5_fb_pitch;
    for(;a<end;a+=line)__asm__ volatile("dc cvac,%0"::"r"(a):"memory");
    __asm__ volatile("dsb sy":::"memory");
}
static void pi5_fb_pixel(uint32_t x,uint32_t y,uint32_t argb) {
    if(!pi5_fb_mapped || x>=pi5_fb_width || y>=pi5_fb_height)return;
    uintptr_t at=pi5_fb_va+(uintptr_t)y*pi5_fb_pitch+
                  (uintptr_t)x*(pi5_fb_depth/8u);
    /* One tested, shared AGA RGB -> firmware LE byte-packing path.
     * Never write big-endian uint32_t directly into the framebuffer. */
    uint8_t bytes[4]={0,0,0,0};
    int n=pi5_fb_pack_v131(argb,pi5_fb_depth,pi5_fb_order,bytes);
    if(n<0)return;
    volatile uint8_t *out=(volatile uint8_t*)(uintptr_t)at;
    for(int i=0;i<n;i++)out[i]=bytes[i];
}
/* v88: remove diagnostic Step-9 screen only after native CPU/AGA
 * initialization succeeds and the real ROM is selected. No fake Amiga
 * picture. The real AGA core subsequently owns the display. */
static void pi5_fb_clear_for_kickstart_v88(void) {
    if(!pi5_fb_mapped || pi5_fb_width<640u ||
       pi5_fb_height<480u || pi5_fb_height>1080u ||
       pi5_fb_width>1920u ||
       (pi5_fb_depth!=16u && pi5_fb_depth!=32u) ||
       (uint64_t)pi5_fb_pitch*pi5_fb_height>pi5_fb_size ||
       pi5_fb_pitch<pi5_fb_width*(pi5_fb_depth/8u))
        return;
    const unsigned pixel_bytes=pi5_fb_depth/8u;
    for(uint32_t y=0u;y<pi5_fb_height;y++) {
        volatile uint8_t *line=(volatile uint8_t *)(uintptr_t)
                                (pi5_fb_va+(uintptr_t)y*pi5_fb_pitch);
        for(uint32_t x=0u;x<pi5_fb_width*pixel_bytes;x++)
            line[x]=0u;
    }
    pi5_fb_flush(0u,pi5_fb_height);
}
static void pi5_fb_draw_aga(void) {
    const uint32_t *src=pi5_aga119_framebuffer(&live_aga);
    if(!src || !pi5_fb_mapped ||
       pi5_fb_width<800u || pi5_fb_height<700u ||
       !aga_last_frame_had_data(live_aga.core))return;
    uint32_t left=(pi5_fb_width-800u)/2u;
    /* Real Kickstart/AGA output is centred on HDMI; no boot console
     * reserves 112 pixels of the usable PAL display. */
    const uint32_t output_rows=572u;
    const uint32_t top=(pi5_fb_height-output_rows)/2u;
    if(top+output_rows>pi5_fb_height)return;
    /* v82: two independent 1MiB ARM video staging surfaces. The
     * completed AGA output is copied into the selected back surface,
     * then the scanout blitter consumes THAT stable completed frame.
     * Normal 68K Fast RAM never contains display staging pixels. */
    if(!pi5_video_phys_v82 || pi5_video_bytes_v82<
                              2u*VIDEO_SURFACE_BYTES)return;
    const uintptr_t stage_va=VIDEO_VA+
        (live_aga.frames&1u)*VIDEO_SURFACE_BYTES;
    volatile uint32_t *stage=(volatile uint32_t *)(uintptr_t)stage_va;
    for(uint32_t i=0;i<AGA_STAGING_PIXELS;i++)stage[i]=src[i];
    __asm__ volatile("dsb ish":::"memory");
    for(uint32_t y=0u;y<286u;y++) {
        for(uint32_t x=0u;x<800u;x++) {
            uint32_t v=stage[(uintptr_t)y*800u+x];
            pi5_fb_pixel(left+x,top+y*2u,v);
            pi5_fb_pixel(left+x,top+y*2u+1u,v);
        }
    }
    pi5_fb_flush(top,top+output_rows);
    /* v129 HDMI diagnostic swatches at far right, OUTSIDE the AGA
     * 800px source rectangle: R/G/B/grey/AGA-C17. If these show the
     * expected colours but SysInfo does not, investigate 68K palette
     * writes or sprite bank selection, NOT LE/BE pixel byte order.
     */
    if(pi5_fb_width>=1280u) {
       const uint32_t colors[5] = {
           0x00ff0000u,0x0000ff00u,0x000000ffu,
           0x00bbbbbbU,live_aga.core?
                 aga_peek_color(live_aga.core,17):0u
       };
       for(uint32_t i=0;i<5;i++)
           for(uint32_t yy=14u;yy<34u;yy++)
               for(uint32_t xx=1090u+i*31u;xx<1116u+i*31u;xx++)
                   pi5_fb_pixel(xx,yy,colors[i]);
       pi5_fb_flush(14u,34u);
    }
    pi5_video_staged_frames_v82++;
    pi5_fb_presented_frames=live_aga.frames;
}
/* Compact BE-side hexadecimal 68K CPU readout. No serial cable needed.
 * Uses the existing firmware HDMI buffer, above the chipset picture.
 */
static const uint8_t pi5_hexfont[16][7]={
  {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14},
  {14,17,1,2,4,8,31}, {30,1,1,6,1,1,30},
  {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
  {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8},
  {14,17,17,14,17,17,14}, {14,17,17,15,1,1,14},
  {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30},
  {14,17,16,16,16,17,14}, {30,17,17,17,17,17,30},
  {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16}
};
static void pi5_fb_hex8(uint32_t x,uint32_t y,uint32_t v) {
    const uint32_t ink=0x00f2f8ffu;
    const uint32_t paper=0x0012223fu;
    for(unsigned i=0;i<8u;i++) {
        unsigned d=(v>>(28u-4u*i))&15u;
        uint32_t dx=x+i*14u;
        for(unsigned yy=0;yy<8u;yy++)
            for(unsigned xx=0;xx<12u;xx++)
                {
                    uint32_t inkbit=(yy<7u&&xx<10u&&
                        (pi5_hexfont[d][yy]&(1u<<(4u-xx/2u))))?ink:paper;
                    pi5_fb_pixel(dx+xx,y+yy*2u,inkbit);
                    pi5_fb_pixel(dx+xx,y+yy*2u+1u,inkbit);
                }
    }
}
/* 5x7 letters, only for HDMI diagnostics. Every field has its own
 * name, and every 32-bit value is hexadecimal. Boot screen area y<110
 * is independent of the original AGA framebuffer beginning at y=112.
 * Single-core output cannot update if MainLoop never returns.
 */
static void pi5_diag_glyph(char c,uint8_t rows[7]) {
    for(unsigned i=0;i<7u;i++)rows[i]=0u;
#define GG(a,b,d,e,f,g,h) do {rows[0]=(a);rows[1]=(b);rows[2]=(d);rows[3]=(e);rows[4]=(f);rows[5]=(g);rows[6]=(h);} while(0)
    switch(c) {
    case 'A':GG(14,17,17,31,17,17,17);break;
    case 'B':GG(30,17,17,30,17,17,30);break;
    case 'C':GG(14,17,16,16,16,17,14);break;
    case 'D':GG(30,17,17,17,17,17,30);break;
    case 'E':GG(31,16,16,30,16,16,31);break;
    case 'F':GG(31,16,16,30,16,16,16);break;
    case 'G':GG(14,17,16,23,17,17,14);break;
    case 'H':GG(17,17,17,31,17,17,17);break;
    case 'W':GG(17,17,17,21,21,21,10);break;
    case 'I':GG(14,4,4,4,4,4,14);break;
    case 'J':GG(7,2,2,2,18,18,12);break;
    case 'K':GG(17,18,20,24,20,18,17);break;
    case 'L':GG(16,16,16,16,16,16,31);break;
    case 'M':GG(17,27,21,21,17,17,17);break;
    case 'N':GG(17,25,21,19,17,17,17);break;
    case 'O':GG(14,17,17,17,17,17,14);break;
    case 'P':GG(30,17,17,30,16,16,16);break;
    case 'R':GG(30,17,17,30,20,18,17);break;
    case 'S':GG(15,16,16,14,1,1,30);break;
    case 'T':GG(31,4,4,4,4,4,4);break;
    case 'U':GG(17,17,17,17,17,17,14);break;
    case 'V':GG(17,17,17,17,17,10,4);break;
    case 'X':GG(17,17,10,4,10,17,17);break;
    case '0':GG(14,17,19,21,25,17,14);break;
    case '1':GG(4,12,4,4,4,4,14);break;
    case '2':GG(14,17,1,2,4,8,31);break;
    case '5':GG(31,16,16,30,1,1,30);break;
    case ' ':break;
    default: GG(31,17,2,4,4,0,4);break;
    }
#undef GG
}
static void pi5_fb_diag_field(uint32_t x,uint32_t y,const char *tag,uint32_t value) {
    const uint32_t fg=0x00e0eafd, bg=0x0012223f;
    for(unsigned n=0;n<3u;n++) {
        char c=tag[n];
        if(!c)break;
        uint8_t bits[7];
        pi5_diag_glyph(c,bits);
        for(unsigned yy=0u;yy<16u;yy++)
            for(unsigned xx=0u;xx<12u;xx++) {
                uint32_t bit=yy<14u&&xx<10u&&
                    (bits[yy/2u]&(1u<<(4u-xx/2u)));
                pi5_fb_pixel(x+n*12u+xx,y+yy,bit?fg:bg);
            }
    }
    pi5_fb_hex8(x+38u,y,value);
}
static void pi5_fb_live_monitor(void) {
    if(!pi5_fb_mapped || pi5_fb_width<640u || pi5_fb_height<620u)return;
    uint64_t tick=0u,sctlr=0u;
    __asm__ volatile("mrs %0,cntvct_el0":"=r"(tick));
    __asm__ volatile("mrs %0,sctlr_el1":"=r"(sctlr));
    uint32_t sec=(pi5_clock_hz && tick>=pi5_start_ticks)?
        (uint32_t)((tick-pi5_start_ticks)/pi5_clock_hz):0u;
    const uint32_t x0=8u,x1=214u,x2=420u;
    pi5_fb_diag_field(x0,2u,"PC ",state.PC);
    pi5_fb_diag_field(x1,2u,"INS",(uint32_t)state.INSN_COUNT);
    pi5_fb_diag_field(x2,2u,"FRM",live_aga.frames);
    pi5_fb_diag_field(x0,19u,"SEC",sec);
    pi5_fb_diag_field(x1,19u,"DSP",pi5_native_dispatch_calls);
    pi5_fb_diag_field(x2,19u,"SLI",live_slices);
    pi5_fb_diag_field(x0,36u,"D1 ",state.D[1].u32);
    pi5_fb_diag_field(x1,36u,"D2 ",state.D[2].u32);
    pi5_fb_diag_field(x2,36u,"D0 ",state.D[0].u32);
    pi5_fb_diag_field(x0,53u,"A0 ",state.A[0].u32);
    pi5_fb_diag_field(x1,53u,"SR ",state.SR);
    pi5_fb_diag_field(x2,53u,"JIT",(uint32_t)(allocated-WRITER_VA));
    pi5_fb_diag_field(x0,70u,"BLK",pi5_native_last_unit_pc);
    pi5_fb_diag_field(x1,70u,"LEN",pi5_native_last_unit_len);
    pi5_fb_diag_field(x2,70u,"BUD",PI5_MEASURED_BUDGET);
    pi5_fb_diag_field(x0,87u,"CPU",pi5_ticks_us(pi5_prof_cpu_ticks));
    pi5_fb_diag_field(x1,87u,"CIA",((uint32_t)pi5_cia_timer.icr_mask<<16) | ((uint32_t)pi5_cia_timer.icr_pending<<8) | pi5_cia_timer.control[0]);
    pi5_fb_diag_field(x2,87u,"WPC",pi5_v125_last_guest_pc);
    /* v128: inspect live hardware cursor sprite palette. COLOR17-19
     * must follow software writes, not a hard-coded substitute. */
    if(live_aga.core) {
        pi5_fb_diag_field(x0,104u,"C17",aga_peek_color(live_aga.core,17));
        pi5_fb_diag_field(x1,104u,"C18",aga_peek_color(live_aga.core,18));
        pi5_fb_diag_field(x2,104u,"C19",aga_peek_color(live_aga.core,19));
        /* Actual live SysInfo playfield palette, not guesses based
         * on monitor photographs or browser screenshots. */
        pi5_fb_diag_field(x0,121u,"C00",aga_peek_color(live_aga.core,0));
        pi5_fb_diag_field(x1,121u,"C01",aga_peek_color(live_aga.core,1));
        pi5_fb_diag_field(x2,121u,"C02",aga_peek_color(live_aga.core,2));
        pi5_fb_diag_field(x0,138u,"C03",aga_peek_color(live_aga.core,3));
        pi5_fb_diag_field(x1,138u,"C04",aga_peek_color(live_aga.core,4));
        pi5_fb_diag_field(x2,138u,"C05",aga_peek_color(live_aga.core,5));
        pi5_fb_diag_field(x0,155u,"B3 ",aga_peek_reg(live_aga.core,BPLCON3));
        pi5_fb_diag_field(x1,155u,"B4 ",aga_peek_reg(live_aga.core,BPLCON4));
        pi5_fb_diag_field(x2,155u,"C06",aga_peek_color(live_aga.core,6));
    }
    pi5_fb_diag_field(x0,172u,"HST",pi5_usb_ring_v130->b[9]);
    pi5_fb_diag_field(x1,172u,"ERR",pi5_usb_rx_bad_v130);
    pi5_fb_diag_field(x2,172u,"USB",pi5_usb_rx_packets_v130);
    pi5_fb_flush(4u,190u);
}
/* V96 forensic display: preserve current 68K dispatch history on HDMI.
 * All values are observed from native EMU68, never synthetic progress.
 * The ROM at F81950 has the displacement word 003A belonging to
 * the instruction at F8194E. We do NOT patch PC until the history
 * demonstrates the source of the instruction-boundary error. */
extern volatile uint32_t pi5_v118_custom_reads;
extern volatile uint32_t pi5_v118_cia_reads;
extern volatile uint32_t pi5_v118_dskbytr_reads;
static void pi5_fb_forensic_v96(void) {
    if (!pi5_fb_mapped || pi5_fb_width<800u || pi5_fb_height<720u)return;
    const uint32_t ybase=450u;
    for(uint32_t y=ybase;y<ybase+270u;y++)
        for(uint32_t x=0u;x<800u;x++)
            pi5_fb_pixel(x,y,0xff0c1c38u);
    pi5_fb_diag_field(8u,ybase+3u,"PC ",state.PC);
    pi5_fb_diag_field(214u,ybase+3u,"BLK",pi5_native_last_unit_pc);
    pi5_fb_diag_field(420u,ybase+3u,"EXC",pi5_native_last_exec_pc_v61);
    pi5_fb_diag_field(8u,ybase+22u,"DSP",pi5_native_dispatch_pc);
    pi5_fb_diag_field(214u,ybase+22u,"A7 ",state.A[7].u32);
    uint32_t opcode=0u;
    if(state.PC>=UINT32_C(0x00f80000) &&
       state.PC<UINT32_C(0x00fffffe))
        opcode=*(volatile const uint16_t*)(uintptr_t)state.PC;
    pi5_fb_diag_field(420u,ybase+22u,"OP ",opcode);
    /* v98 expose real CIA high byte, control and TOD values next to
     * the ROM polling loop, without forging a successful guest boot. */
    /* Replace the now-proven v122 VHP read counter with the one-shot
     * exact ROM-probe accept count, visible on the next hardware boot. */
    pi5_fb_diag_field(8u,ybase+168u,"RWP",pi5_v126_rom_bus_writes);
    pi5_fb_diag_field(214u,ybase+168u,"BCK",pi5_v122_last_cck);
    pi5_fb_diag_field(420u,ybase+168u,"DPC",pi5_dsklen_pc_v109);
    /* v113: restore v111's last PROVEN Pi5 JIT trace; do not
     * introduce a new observer inside every translated instruction.
     * Genuine CIA-B timers and EXTER IRQ are still modeled.
     * H34 BNE, H36 BSR, HC4 RTS, H38 DBF; VAL & NXT unchanged. */
    for(unsigned i=0;i<4u;i++) {
        const uint32_t yy=ybase+52u+i*28u;
        /* v118: real native hardware reads, not decorative heartbeat.
         * CRD=custom reads, CIR=CIA reads, DBY=DSKBYTR acknowledgements;
         * H38 remains the original ROM DBF trace. */
        if(i==0u)pi5_fb_diag_field(8u,yy,"CRD",pi5_v118_custom_reads);
        else if(i==1u)pi5_fb_diag_field(8u,yy,"CIR",pi5_v118_cia_reads);
        else if(i==2u)pi5_fb_diag_field(8u,yy,"DBY",pi5_v118_dskbytr_reads);
        else pi5_fb_diag_field(8u,yy,"H38",pi5_v111_hits[i]);
        pi5_fb_diag_field(214u,yy,"VAL",pi5_v111_val[i]);
        pi5_fb_diag_field(420u,yy,"NXT",pi5_v111_next[i]);
    }
    pi5_fb_diag_field(8u,ybase+189u,"DMA",pi5_blit_last_dmaconr_v104);
    pi5_fb_diag_field(214u,ybase+189u,"DLW",pi5_dsklen_writes_v108);
    pi5_fb_diag_field(420u,ybase+189u,"DVL",pi5_last_dsklen_v108);
    /* Pi5 v106: distinguish REAL frames (FRM at top) from AGA time
     * (AUS, microseconds). Report actual original Paula/CIA IRQs. */
    const uint32_t intena=(uint32_t)aga_read(live_aga.core,UINT32_C(0x00dff01c),2);
    const uint32_t intreq=(uint32_t)aga_read(live_aga.core,UINT32_C(0x00dff01e),2);
    const uint32_t ipl=((uint32_t)(live_aga.ipl&7u)<<16) |
        ((uint32_t)(state.INTF.AGA&7u)<<8) |
        (((uint32_t)state.SR>>8)&7u);
    pi5_fb_diag_field(8u,ybase+215u,"ENA",intena);
    pi5_fb_diag_field(214u,ybase+215u,"REQ",intreq);
    pi5_fb_diag_field(420u,ybase+215u,"IPL",ipl);
    pi5_fb_diag_field(8u,ybase+233u,"STP",pi5_native_stop_count);
    pi5_fb_diag_field(214u,ybase+233u,"CHK",emu68_last_irq_check);
    pi5_fb_diag_field(420u,ybase+233u,"CIB",
       ((uint32_t)pi5_ciab_irq.timers.icr_mask<<16) |
       ((uint32_t)pi5_ciab_irq.timers.icr_pending<<8) |
       (uint32_t)pi5_ciab_irq.timers.control[0]);
    uint32_t diskstate=0u,diskleft=0u;
    pi5_aga_disk_probe_v106(live_aga.core,&diskstate,&diskleft);
    pi5_fb_diag_field(8u,ybase+251u,"FLP",diskstate);
    pi5_fb_diag_field(214u,ybase+251u,"DLE",diskleft);
    pi5_fb_diag_field(420u,ybase+251u,"PIO",
        ((uint32_t)pi5_disk_status.last_pin<<24) |
        ((uint32_t)pi5_ciab_control.ddrb<<16) |
        ((uint32_t)pi5_ciab_control.effective<<8) |
        (pi5_dmacon_writes_v108&255u));
    pi5_fb_flush(ybase,ybase+270u);
}
static void pi5_fb_heart(void) {
    /* Two independently updating coloured bars below the debug banner.
     * They indicate that native CPU slices and chipset frames continue,
     * even if Kickstart has not yet configured any bitplanes. */
    if(!pi5_fb_mapped || pi5_fb_width<640u)return;
    uint32_t x=10u+(pi5_fb_heartbeat&255u)*2u;
    uint32_t y=96u;
    for(uint32_t i=0;i<8u;i++)
        for(uint32_t j=0;j<8u;j++)
            pi5_fb_pixel(x+i,y+j,0xff30ddffu);
    pi5_fb_flush(y,y+8u);
    pi5_fb_heartbeat++;
}
/* v130: physical USB HID events from separate LE Circle RP1/xHCI
 * core, delivered to the ORIGINAL Pi5 AGA Amiga mouse quadrature
 * bridge. No test packet, no synthetic cursor movement. Consume
 * bounded events to avoid starving the native JIT. Mouse buttons
 * map through CIA/POTGOR exactly as the existing Pi3/Pi4 path.
 */
/* v138: USB owns ARM core1. The ARM0 BE JIT must not issue 6+
 * Normal Non-Cacheable FIFO reads for every ~4096-instruction quantum
 * when no physical mouse report has arrived. Check the two byte SPSC
 * indices only once every four idle quanta; once nonempty, drain
 * bounded reports every quantum until empty again. This preserves
 * native HID response and isolates core0 performance from idle USB.
 * At 30 M 68K insns/s, worst idle-to-event detection is ~0.55 ms.
 */
static volatile uint32_t pi5_usb_idle_quantum_v138;
static volatile uint32_t pi5_usb_active_drain_v138;
static void pi5_be_service_usb_mouse_v130(void) {
    if(!pi5_usb_active_drain_v138 &&
       ((++pi5_usb_idle_quantum_v138 & 3u)!=0u))return;
    /* Both are single-byte SPSC cursors with lock-free cross-endian
     * ownership. Avoid touching magic and payload when queue is empty.
     */
    const uint8_t head=pi5_usb_ring_v130->b[0];
    const uint8_t tail=pi5_usb_ring_v130->b[1];
    if(head==tail){pi5_usb_active_drain_v138=0u;return;}
    pi5_usb_active_drain_v138=1u;
    if(!pi5_usb_ring_ready_v130(pi5_usb_ring_v130)) {
        pi5_usb_active_drain_v138=0u;return;
    }
    for(unsigned i=0;i<PI5_USB_RING_MAX_CONSUME;i++){
        pi5_usb_mouse_v130_t e={0};
        int rc=pi5_usb_ring_take_v130(pi5_usb_ring_v130,&e);
        if(rc==0)break;
        if(rc<0){pi5_usb_rx_bad_v130++;continue;}
        const uint8_t raw[3]={e.buttons,(uint8_t)e.dx,
                               (uint8_t)e.dy};
        if(pi5_aga119_hid_mouse(&live_aga,raw,sizeof(raw))!=0){
             pi5_usb_rx_bad_v130++;
        } else {
             pi5_usb_rx_packets_v130++;
             pi5_usb_rx_last_buttons_v130=e.buttons;
        }
    }
}
/* Runs forever inside ONE native Emu68 BE MMU environment. The BE CPU
 * and original PiStormAGA 1.119 core are serviced on each quantum.
 * This is a cooperative single-core runtime, NOT the final multicore port.
 */
static int pi5_be_native_runtime(uint8_t *report) {
    uint32_t prev_frame=live_aga.frames;
    uint32_t prev_pc=0u;
    uint32_t unchanged=0u;
    uint32_t monitor_ticks=0u;
    /* Kickstart is already executing in the genuine BE native JIT.
     * Give HDMI to its REAL AGA bitplane output, not the debug HUD. */
    /* V95: retain LE boot evidence; do not erase the firmware HDMI
     * display before there is a genuine AGA frame to replace it.
     * The BE live monitor is intentionally diagnostic, not a claim
     * that Kickstart has reached Workbench. */
    pi5_fb_live_monitor();
    pi5_fb_heart();
    pi5_fb_forensic_v96();
    for(;;) {
        int ret=live_slice(report);
        /* On main 68K JIT core, read only committed REAL USB HID
         * packets from the RP1 USB producer's 4KB shared ring. */
        pi5_be_service_usb_mouse_v130();
        monitor_ticks++;
        /* CPU PC/INS/AGA counters and small moving heartbeat keep the
         * progress visible if bitplanes are not configured yet.
         * Slow cadence avoids excessive framebuffer cache flushes. */
        if((monitor_ticks&63u)==0u) {
            pi5_fb_live_monitor();
            pi5_fb_heart();
            if((monitor_ticks&4095u)==0u)pi5_fb_forensic_v96();
        }
        if(ret!=0) {
            /* Leave exception to existing on-screen red FAIL path by
             * performing normal BE->LE return only for genuine failure. */
            report[89]=(uint8_t)ret;
            return ret;
        }
        if(live_aga.frames!=prev_frame) {
            prev_frame=live_aga.frames;
            uint64_t video_before=pi5_now_ticks();
            pi5_fb_draw_aga();
            pi5_prof_video_ticks=pi5_now_ticks()-video_before;
        }
        if(state.PC==prev_pc)unchanged++;
        else unchanged=0;
        prev_pc=state.PC;
        /* Cooperative 68K STOP is expected; IRQ is serviced when AGA
         * has advanced. Do not treat a STOP as guest CPU activity. */
        if(unchanged>200000u) {
            report[89]=0x98u;
            return 0x98;
        }
    }
}

__attribute__((section(".text.be_entry"),used))
int emu68_be_entry(uint8_t *result, uintptr_t rom_pa, uint32_t rom_bytes) {
#define aga live_aga
    if(!result) return 1;
    /* LE validated this allocation against FDT reservations, the DTB,
     * and the firmware framebuffer. Read BE-wire metadata only ONCE;
     * it must survive later report writes and the continuous JIT loop. */
    if(!pi5_fast_ram_phys_v78) {
        if(result[2648u]!='F' || result[2649u]!='R' ||
           result[2650u]!='7' || result[2651u]!='8')return 79;
        const uint64_t p=((uint64_t)pi5_wire32(result+2640u)<<32) |
                           (uint64_t)pi5_wire32(result+2644u);
        if((p&UINT64_C(0x01ffffff)) ||
           p<UINT64_C(0x10000000) ||
           p>UINT64_C(0xfe000000))return 79;
        const uint32_t bytes=pi5_wire32(result+2652u);
        if(bytes!=UINT32_C(320u<<20) &&
           bytes!=UINT32_C(256u<<20) &&
           bytes!=UINT32_C(192u<<20) &&
           bytes!=UINT32_C(128u<<20))return 81;
        if(result[2932u]!='V' || result[2933u]!='I' ||
           result[2934u]!='8' || result[2935u]!='2')return 83;
        const uint64_t vp=((uint64_t)pi5_wire32(result+2920u)<<32) |
                            (uint64_t)pi5_wire32(result+2924u);
        const uint32_t vb=pi5_wire32(result+2928u);
        if((vp&UINT64_C(0x00ffffff)) ||
           vp<UINT64_C(0x10000000) ||
           vp+vb>UINT64_C(0x100000000) ||
           (vb!=UINT32_C(16u<<20) && vb!=UINT32_C(32u<<20)) ||
           (vp<p+bytes && p<vp+vb))return 83;
        pi5_video_phys_v82=vp;
        pi5_video_bytes_v82=vb;
        pi5_fast_ram_size_v81=bytes;
        pi5_native_fast_ram_size_v84=bytes;
        pi5_fast_ram_phys_v78=p;
    }
    result[10]=1u;result[0]='B';
    volatile uint32_t mark=UINT32_C(0x11223344);
    if(*(volatile const uint8_t *)&mark != 0x11u) {
        result[15]=2u;return 2;
    }
    result[1]='E';result[10]=2u;
    /* v0.10: turn on the real BE MMU, validate identity mapping and
     * return through the normal cache-clean and MMU-off sequence.
     * No invented Kickstart output; hardware test only. */
    if(result[127]!=0u) goto normal_be_execution;
    result[10]=0x61u;
    int probe=be_mmu_setup((uintptr_t)result,rom_pa,rom_bytes);
    if(probe) {
        be_restore_le_vectors();
        result[11]=(uint8_t)probe;
        result[15]=(uint8_t)(20+probe);
        return 20+probe;
    }
    result[10]=0x62u;
    volatile uint32_t *mmu_probe_chip=(volatile uint32_t *)(uintptr_t)CHIP_RAM_PA;
    mmu_probe_chip[1]=UINT32_C(0x638bc0de);
    if(mmu_probe_chip[1]!=UINT32_C(0x638bc0de)) {
        result[15]=0x63u;
        be_mmu_off(result);
        return 0x63;
    }
    result[0]='B';result[1]='E';result[2]='M';result[3]='O';
    result[10]=0x63u;
    be_clean_report_to_poc((const uint8_t *)(uintptr_t)CHIP_RAM_PA,64u);
    be_mmu_off(result);
    return 0;
normal_be_execution:
    /* v61 initialize the dedicated 512KiB backing exactly once, before
     * enabling the BE MMU and before starting the first guest instruction.
     * The physical address is reachable MMU-OFF. Preserve writes forever
     * afterwards, including after guest cache operations.
     */
    /* Clear the selected, actual 32MiB RAM once while the BE MMU is
     * OFF; never touch firmware-reserved guest-address identity RAM. */
    if(!pi5_fast_ram_zeroed_v78) {
        volatile uint64_t *phys=(volatile uint64_t *)(uintptr_t)
                                 pi5_fast_ram_phys_v78;
        for(unsigned i=0;i<pi5_fast_ram_size_v81/8u;i++)
            phys[i]=0u;
        __asm__ volatile("dsb sy":::"memory");
        pi5_fast_ram_zeroed_v78=1u;
    }
    /* Video staging memory is independent from both actual scanout
     * and guest Fast RAM. Clear once with stage-1 MMU off, before AGA
     * renderer starts using its high-VA alias. */
    if(!pi5_video_zeroed_v82) {
        volatile uint64_t *v=(volatile uint64_t *)(uintptr_t)
                              pi5_video_phys_v82;
        for(unsigned i=0;i<pi5_video_bytes_v82/8u;i++)v[i]=0u;
        __asm__ volatile("dsb sy":::"memory");
        pi5_video_zeroed_v82=1u;
    }
    if(!live_started) {
        volatile uint64_t *slow=(volatile uint64_t *)(uintptr_t)SLOW_RAM_PA;
        for(unsigned i=0;i<SLOW_RAM_BYTES/8u;i++)slow[i]=0u;
        __asm__ volatile("dsb sy":::"memory");
    }
    /* Second bridge entry is permanent. Report fields arrive in BE wire
     * format independently of the C compiler's endianness.
     * fb: PA[24],SIZE[28],PITCH[32],WIDTH[36],HEIGHT[40],DEPTH[44],
     * ORDER[45], entry magic[126]. */
    if(result[126]==FB_ENTRY_MAGIC) {
        pi5_fb_pa=pi5_wire32(result+24u);
        pi5_fb_size=pi5_wire32(result+28u);
        pi5_fb_pitch=pi5_wire32(result+32u);
        pi5_fb_width=pi5_wire32(result+36u);
        pi5_fb_height=pi5_wire32(result+40u);
        pi5_fb_depth=result[44];
        pi5_fb_order=result[45];
    }
    int err=be_mmu_setup((uintptr_t)result,rom_pa,rom_bytes);
    if(err) {
        result[11]=(uint8_t)err;
        result[15]=(uint8_t)(20+err);
        return 20+err;
    }
    if(live_started && result[126]==FB_ENTRY_MAGIC) {
        /* No more per-quantum BE/LE transitions and giant DRAM flushes. */
        int fault=pi5_be_native_runtime(result);
        result[15]=(uint8_t)fault;
        be_clean_report_to_poc(result,3072u);
        be_mmu_off(result);
        return fault;
    }
    if(live_started) {
        int live_status=live_slice(result);
        be_clean_report_to_poc((const uint8_t*)(uintptr_t)__be_start,
                              (uint32_t)((uintptr_t)__be_end-(uintptr_t)__be_start));
        be_clean_report_to_poc((const uint8_t*)(uintptr_t)CHIP_RAM_PA,CHIP_RAM_BYTES);
        be_clean_report_to_poc((const uint8_t*)(uintptr_t)AGA_HEAP_PA,AGA_HEAP_BYTES);
        result[15]=(uint8_t)live_status;
        be_clean_report_to_poc(result,3072u);
        be_mmu_off(result);
        return live_status;
    }
    result[2]='M';result[10]=3u;
    pi5_allocator_reset_v121();
    clear(&state,sizeof(state));
    state.JIT_CONTROL=(4u<<JCCB_INSN_DEPTH);
    state.JIT_CONTROL2=0;
    result[10]=4u;
    if(pi5_jit_region_init(&region,WRITER_VA,EXEC_VA,
                          JIT_BYTES,PAGE_BYTES,1u)!=0) {
        err=31;goto end;
    }
    result[10]=5u;
    uint16_t *ops=(uint16_t*)(uintptr_t)GUEST_VA;
    ops[0]=0x7005;
    ops[1]=0x7207;
    ops[2]=0x5280;
    ops[3]=0x7209;
    result[10]=6u;
    M68K_InitializeCache();
    struct M68KTranslationUnit *unit=M68K_GetTranslationUnit(ops);
    result[10]=7u;
    if(!unit) { err=32;goto end; }
    result[12]=(uint8_t)unit->mt_M68kInsnCnt;
    result[13]=(uint8_t)unit->mt_ARMInsnCnt;
    if(unit->mt_M68kInsnCnt!=4u) {err=36;goto end;}
    if(unit->mt_ARMInsnCnt==0u) {err=37;goto end;}
    if((uintptr_t)unit->mt_ARMEntryPoint!=
       ((uintptr_t)&unit->mt_ARMCode[0]|EXEC_OR)) {err=38;goto end;}
    if(publish_error) {err=39;goto end;}
    result[3]='T';result[10]=8u;
    capture_t c={0};
    c.sr=SR_X;
    pi5_run_emulated_block(unit->mt_ARMEntryPoint,(uint32_t)GUEST_VA,&c);
    report_u32(result+16u,c.d0);
    report_u32(result+20u,c.d1);
    report_u32(result+24u,c.pc);
    report_u32(result+28u,c.sr);
    report_u32(result+32u,(uint32_t)c.insns);
    result[10]=9u;
    if(c.d0!=6u||c.d1!=9u) {err=33;goto end;}
    if(c.pc!=GUEST_VA+8u||c.insns!=4u) {err=40;goto end;}
    if((c.sr&SR_CCR)!=0u) {err=41;goto end;}
    /* Pi3 architecture integration: call the REAL Emu68 MainLoop in its
     * supported exit condition (PC=0), proving its original register
     * load/save routines and native JIT dispatch link correctly.
     * This smoke-test is NOT a full Kickstart execution yet.
     */
    {
        extern void pi5_run_native_mainloop(void);
        uint32_t saved_pc=state.PC;
        uint16_t saved_sr=state.SR;
        uint32_t saved_cacr=state.CACR;
        state.PC=0u;
        state.SR=SR_S|SR_IPL;
        state.CACR=0u;
        pi5_run_native_mainloop();
        if(state.PC!=0u) {err=74;goto end;}
        state.PC=saved_pc;
        state.SR=saved_sr;
        state.CACR=saved_cacr;
        result[84]=0x29u; /* REAL MainLoop has executed and exited */
    }

    result[4]='J';
    if(M68K_VerifyUnitCRC32(unit)!=unit) {err=34;goto end;}
    result[5]='C';result[10]=10u;
    result[14]=(uint8_t)unsupported_test_calls;
    if(unsupported_test_calls!=0u) {err=35;goto end;}
    result[6]='6';result[7]='9';result[8]='P';result[10]=11u;
    /* Native Kickstart ROM stage: actual 1MiB E0/F8 guest address map.
     * The first real ROM instruction at $F800D2 is LEA.W $0400,A7.
     * Execute ONE genuine translated instruction only. It is currently
     * unsafe to run arbitrary subsequent ROM code without 68K exception
     * vectors and a Paula/CIA/AGA chipset; never invent a boot success.
     */
    result[40]=1u;
    if(*(volatile const uint32_t *)(uintptr_t)KICK_ROM_F8!=0x11144ef9u ||
       *(volatile const uint32_t *)(uintptr_t)KICK_ROM_E0!=0x11144ef9u ||
       *(volatile const uint32_t *)(uintptr_t)(KICK_ROM_F8+4u)!=KICK_ENTRY ||
       *(volatile const uint16_t *)(uintptr_t)KICK_ENTRY!=0x4ff8u ||
       *(volatile const uint16_t *)(uintptr_t)(KICK_ENTRY+2u)!=0x0400u) {
        err=50;goto end;
    }
    result[40]=2u;
    report_u32(result+44u,KICK_ENTRY);
    state.JIT_CONTROL=(1u<<JCCB_INSN_DEPTH);
    M68K_InitializeCache();
    struct M68KTranslationUnit *kick =
         M68K_GetTranslationUnit((uint16_t *)(uintptr_t)KICK_ENTRY);
    result[40]=3u;
    if(!kick){err=51;goto end;}
    result[41]=(uint8_t)kick->mt_M68kInsnCnt;
    result[42]=(uint8_t)kick->mt_ARMInsnCnt;
    if(kick->mt_M68kInsnCnt!=1u || kick->mt_ARMInsnCnt==0u ||
       kick->mt_M68kAddress!=KICK_ENTRY ||
       (uintptr_t)kick->mt_ARMEntryPoint!=
         ((uintptr_t)&kick->mt_ARMCode[0]|EXEC_OR) || publish_error) {
        err=52;goto end;
    }
    if(unsupported_test_calls!=0u){err=53;goto end;}
    result[40]=4u;
    typedef struct {uint32_t d0,d1,pc,sr;uint64_t insns;uint32_t a7;} kick_capture_t;
    extern void pi5_run_kick_single_block(void*,uint32_t,kick_capture_t*);
    kick_capture_t kc={0};
    kc.sr=SR_S|SR_IPL;
    pi5_run_kick_single_block(kick->mt_ARMEntryPoint,KICK_ENTRY,&kc);
    report_u32(result+48u,kc.pc);
    report_u32(result+52u,kc.a7);
    report_u32(result+56u,(uint32_t)kc.insns);
    result[40]=5u;
    if(kc.a7!=0x400u || kc.pc!=KICK_ENTRY+4u || kc.insns!=1u) {
        err=54;goto end;
    }
    if(M68K_VerifyUnitCRC32(kick)!=kick ||
       unsupported_test_calls!=0u){err=55;goto end;}
    result[40]=6u;result[60]='K';
    /* Stage 12: connect actual PiStormAGA 1.119 original AGA core
     * with physical Chip RAM 2MiB, DF0: SysInfo ADF and HID adapters.
     * Emu68 JIT is retained; 68K exception dispatch is NOT yet wired,
     * so this is a deterministic chipset/boot-media integration gate.
     */
    result[64]=1u;
    /* live_aga survives execution quanta */
    const uint8_t *adf=(const uint8_t*)(uintptr_t)SYSINFO_ADF_PA;
    if(adf[0]!='D' || adf[1]!='O' || adf[2]!='S' || adf[3]!=0 ||
       adf[880u*512u]!=0 || adf[880u*512u+3u]!=2u) {
        err=60;goto end;
    }
    result[64]=2u;
    /* Remove uninitialized physical RAM state before exposing guest
     * 68K Chip RAM to the original PiStormAGA bus-master core.
     */
    for(uint32_t n=0;n<CHIP_RAM_BYTES;n++)
        ((volatile uint8_t*)(uintptr_t)CHIP_RAM_PA)[n]=0u;
    if(pi5_aga119_init(&aga,(uint8_t*)(uintptr_t)CHIP_RAM_PA,
                       CHIP_RAM_BYTES,0,1)!=0 || !aga.core) {
        err=61;goto end;
    }
    result[64]=3u;
    if(pi5_aga119_insert_adf(&aga,0,adf,SYSINFO_ADF_BYTES,1)!=0 ||
       !aga_disk_inserted(aga.core,0)) {
        err=62;goto end;
    }
    result[65]=1u;
    result[64]=4u;
    pi5_aga119_ciab_prb(&aga,0xf7u);
    uint8_t disk_status=0;
    if(!pi5_aga119_ciaa_pra_disk(&aga,&disk_status) ||
       (disk_status&0x18u)!=0u) {
        err=63;goto end;
    }
    /* Test no synthetic cursor movements or button presses: HID report
     * counters remain zero until a real RP1 USB host sends reports.
     */
    if(pi5_aga119_mouse_joy0dat(&aga)!=0u || aga.mouse.packets!=0u) {
        err=64;goto end;
    }
    result[68]=0u;
    report_u32(result+72u,pi5_aga119_mouse_joy0dat(&aga));
    report_u32(result+76u,aga.chip_bytes);
    result[64]=5u;
    /* Actual original PiStormAGA 1.119 Paula disk DMA self-test:
     * motor latched on SEL0 falling edge; DMA needs both DMACON master
     * and disk enable; DSKLEN must be written twice to start.
     * Destination offset 0x1000 is the guest's 68K Chip RAM at PA32MiB.
     */
    pi5_aga119_ciab_prb(&aga,0xffu);
    pi5_aga119_ciab_prb(&aga,0x77u);
    if(pi5_aga119_trap_write(&aga,0xdff096u,2,0x8210u)!=1 ||
       pi5_aga119_trap_write(&aga,0xdff020u,2,0u)!=1 ||
       pi5_aga119_trap_write(&aga,0xdff022u,2,0x1000u)!=1 ||
       pi5_aga119_trap_write(&aga,0xdff024u,2,0x8008u)!=1 ||
       pi5_aga119_trap_write(&aga,0xdff024u,2,0x8008u)!=1){
        err=70;goto end;
    }
    for(unsigned n=0;n<30u;n++)pi5_aga119_run_line(&aga);
    const volatile uint8_t *chip=(const volatile uint8_t*)(uintptr_t)CHIP_RAM_PA;
    if(!(chip[0x1000u] || chip[0x1001u]) ||
       !(pi5_aga119_custom_read(&aga,0xdff01eu,2)&0x0002u)){
        err=71;goto end;
    }
    result[80]=1u; /* TRUE SysInfo ADF donor Paula disk DMA completed */
    /* Hardware-report decoder is wired, but there is no RP1 USB host
     * source on this version. Confirm invalid reports are rejected:
     * do not synthesize mouse movement or report physical mouse success.
     */
    if(pi5_aga119_hid_mouse(&aga,0,0)!=-2 ||
       aga.mouse.packets!=0u){err=67;goto end;}
    uint64_t aga_intena=0;
    if(!pi5_aga119_trap_read(&aga,0xdff01cu,2,&aga_intena)){
        err=68;goto end;
    }
    int16_t paula_audio[32];
    if(pi5_aga119_paula_pull(&aga,paula_audio,16,44100)!=16){
        err=69;goto end;
    }
    /* Exercise the actual donor's AGA beam/Copper/Paula/ADF timing. */
    pi5_aga119_run_frame(&aga);
    if(aga.frames==0u || aga.elapsed_cck==0u) {
        err=65;goto end;
    }
    result[66]=(uint8_t)(aga.frames>255u?255u:aga.frames);
    result[67]=(uint8_t)(aga.ipl&0xffu);
    if(!pi5_aga119_framebuffer(&aga)) {
        err=66;goto end;
    }
    result[64]=6u;
    /* Pi3 Emu68 main loop execution validation, not merely symbol linking:
     * Run 68K MOVEQ #5,D0 ; ADDQ.L #1,D0 ; JMP $00000000
     * against a separate 4K guest program page (GUEST_VA+0x100).
     * Emu68 MainLoop normally exits if PC becomes zero on standalone
     * builds, allowing us to check 68K registers without an interpreter.
     * Never claim Kickstart has booted from this bounded native smoke.
     */
    {
        volatile uint16_t *native=(volatile uint16_t *)(uintptr_t)(GUEST_VA+0x100u);
        native[0]=0x7005u; /* MOVEQ #5,D0 */
        native[1]=0x5280u; /* ADDQ.L #1,D0 */
        native[2]=0x4ef9u; /* JMP absolute long */
        native[3]=0u; native[4]=0u;
        state.JIT_CONTROL=(3u<<JCCB_INSN_DEPTH);
        state.JIT_CONTROL2=0u;
        state.PC=(uint32_t)(GUEST_VA+0x100u);
        state.SR=SR_S;
        state.CACR=0u;
        state.D[0].u32=0u;
        state.A[7].u32=0x400u;
        state.ISP.u32=0x400u;
        state.INSN_COUNT=0u;
        pi5_allocator_reset_v121();
        M68K_InitializeCache();
        __asm__ volatile("dsb sy" ::: "memory");
        pi5_native_budget=8192u; /* bounded 68K synthetic instruction test */
        pi5_run_native_mainloop();
        report_u32(result+116u,state.D[0].u32);
        report_u32(result+120u,state.PC);
        /* report[127] controls live-slice entry: do not overwrite it. */
        if(state.D[0].u32!=6u || state.PC!=0u ||
           state.INSN_COUNT<3u || unsupported_test_calls!=0u) {
            err=75;goto end;
        }
        result[85]=0x30u; /* genuine Emu68 MainLoop executed 68K code */
    }
    live_start();
    result[88]='B'; /* genuine native CPU ready, not a fake Kickstart screen */
    err=0;
end:
    result[14]=(uint8_t)unsupported_test_calls;
    result[15]=(uint8_t)err;
    if(live_started) {
        be_clean_report_to_poc((const uint8_t*)(uintptr_t)__be_start,
                              (uint32_t)((uintptr_t)__be_end-(uintptr_t)__be_start));
        be_clean_report_to_poc((const uint8_t*)(uintptr_t)CHIP_RAM_PA,CHIP_RAM_BYTES);
        be_clean_report_to_poc((const uint8_t*)(uintptr_t)AGA_HEAP_PA,AGA_HEAP_BYTES);
    }
    be_mmu_off(result);
    return err;
}
