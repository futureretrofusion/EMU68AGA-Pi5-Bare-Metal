/* SPDX-License-Identifier: MIT
 * Raspberry Pi 5, native Emu68 BE JIT gate, HDMI-only preflight.
 * This does NOT run an E-UAE interpreter or claim Kickstart/ADF boot.
 */
#include <stdint.h>
#include <stddef.h>
#include "../hwtest/display.h"
#include "../hwtest/mmu.h"
#include "../boot/uart.h"
#include "kick_fdt.h"
#include "pi5_rp1_fdt_v129.h"
#include "usb_pi4_native_v137/pi5_usb_native_core1_v137.h"
#include "be_fingerprint_v61.h"

extern char __be_payload_start[],__be_payload_end[],__image_end[];
extern int pi5_be_gate_call(uintptr_t entry,uint8_t *result,uintptr_t rom_pa,uint32_t rom_len);
/* Extended non-exception diagnostics, all within ONE 4KiB BE-mapped page. */
/* v61: original ROM pre/post BSR+RTS stack observations, within one BE PTE. */
static uint8_t be_result[3072] __attribute__((aligned(4096)));
/* V100: LE-owned snapshot written by the handoff bridge from x1-x3.
 * No shared BE->LE report cache path. */
extern volatile uint64_t pi5_be_fault_regs_v100[32];
/* Always produce full text diagnostics over the Pi 5 debug UART,
 * regardless of whether the HDMI framebuffer is operational.
 * On-screen display remains a summarized console.
 * UART: BCM2712 debug header PL011, firmware-configured baud.
 */
static int serial=1;
extern int pi5_sdlog_init(void);
extern uint32_t pi5_sdlog_error(void);
extern uint32_t pi5_sdlog_host_version(void);
extern uint32_t pi5_sdlog_clock(void);
extern uint32_t pi5_sdlog_phase(void);
extern uint32_t pi5_sdlog_present(void);
extern uint32_t pi5_sdlog_irq(void);
extern int pi5_sdlog_record(uint32_t,uint32_t,uint32_t,uint32_t,uint32_t);
extern void pi5_sdlog_prepare_detail(uint32_t,uint32_t,uint32_t,uint32_t,
                                      uint32_t,uint32_t,uint32_t,uint32_t);
extern int pi5_sdlog_record_pending(void);
/* Guard every SD controller call. Synchronous aborts recover to Stage 9. */
volatile uint32_t pi5_sd_guard_active,pi5_sd_guard_fault;
volatile uintptr_t pi5_sd_guard_sp;
volatile uint64_t pi5_sd_guard_esr,pi5_sd_guard_far,pi5_sd_guard_elr;
extern int pi5_sd_guard_invoke(uintptr_t fn,const uint64_t args[5]);
static int safe_sd_init(void) {
    const uint64_t args[5]={0,0,0,0,0};
    return pi5_sd_guard_invoke((uintptr_t)&pi5_sdlog_init,args);
}
static int safe_sd_record(uint32_t slice,uint32_t pc,uint32_t insns,
                          uint32_t frames,uint32_t error) {
    const uint64_t args[5]={slice,pc,insns,frames,error};
    return pi5_sd_guard_invoke((uintptr_t)&pi5_sdlog_record,args);
}
static int safe_sd_detail(uint32_t build,uint32_t kind,
                          uint32_t pc,uint32_t insns,uint32_t a7,
                          uint32_t isp,uint32_t slice,uint32_t flags) {
    pi5_sdlog_prepare_detail(build,kind,pc,insns,a7,isp,slice,flags);
    const uint64_t args[5]={0,0,0,0,0};
    return pi5_sd_guard_invoke((uintptr_t)&pi5_sdlog_record_pending,args);
}
extern uint32_t pi5_sdlog_count(void);
extern int pi5_sdlog_record(uint32_t,uint32_t,uint32_t,uint32_t,uint32_t);

static uint32_t be32wire(const uint8_t *data);
static uint64_t log_seq;
static void log_raw(const char *s) {if(serial)pi5_uart_write(s);}
static void log_header(const char *kind) {
    log_raw("FRFLOG19 ");
    pi5_uart_hex64(++log_seq);
    log_raw(" ");
    log_raw(kind);
    log_raw(" ");
}
static void log_pair(const char *name,uint64_t value) {
    log_header("VALUE");
    log_raw(name);
    log_raw("=");
    pi5_uart_hex64(value);
    log_raw("\n");
}
extern void pi5_hdmi_live_hud(uint32_t slice,uint32_t pc,
    uint32_t insns,uint32_t frames,uint32_t code);
extern int pi5_hdmi_present_aga(const void *pixels,uint32_t phys);
extern void pi5_hdmi_diagnostic_mode_v61(void);
extern void pi5_hdmi_fault_mode_v118(void);
extern void pi5_hdmi_checkpoint_v118(unsigned);

static void log_status(const uint8_t *r,int rc,uint32_t slice) {
    log_header("SLICE");
    log_raw("index=");pi5_uart_hex64(slice);
    log_raw(" return=");pi5_uart_hex64((uint64_t)(uint32_t)rc);
    log_raw(" phase=");pi5_uart_hex64(r[10]);
    log_raw(" exact_error=");pi5_uart_hex64(r[15]);
    log_raw(" live_error=");pi5_uart_hex64(r[89]);
    log_raw(" live_marker=");pi5_uart_hex64(r[88]);
    log_raw(" guest_pc=");pi5_uart_hex64(be32wire(r+92u));
    log_raw(" guest_insns=");pi5_uart_hex64(be32wire(r+96u));
    log_raw(" live_slices=");pi5_uart_hex64(be32wire(r+100u));
    log_raw(" old_pc=");pi5_uart_hex64(be32wire(r+104u));
    log_raw(" last_pc=");pi5_uart_hex64(be32wire(r+108u));
    log_raw(" aga_frames=");pi5_uart_hex64(be32wire(r+112u));
    log_raw(" jit_bytes=");pi5_uart_hex64(be32wire(r+116u));
    log_raw(" cache_recycles=");pi5_uart_hex64(be32wire(r+120u));
    log_raw(" native_exit_reason=");pi5_uart_hex64(r[86]);
    log_raw(" guest_stop_count=");pi5_uart_hex64(r[87]);
    log_raw("\n");
}
static void log_be_diagnostics(const uint8_t *r,int rc) {
    log_header("BE_REPORT");
    log_raw("return=");pi5_uart_hex64((uint64_t)(uint32_t)rc);
    log_raw(" phase=");pi5_uart_hex64(r[10]);
    log_raw(" subcode=");pi5_uart_hex64(r[11]);
    log_raw(" exact_error=");pi5_uart_hex64(r[15]);
    log_raw(" 68k_opcodes=");pi5_uart_hex64(r[12]);
    log_raw(" arm_opcodes=");pi5_uart_hex64(r[13]);
    log_raw(" unsupported=");pi5_uart_hex64(r[14]);
    log_raw(" kick_phase=");pi5_uart_hex64(r[40]);
    log_raw(" kick_pc=");pi5_uart_hex64(be32wire(r+44u));
    log_raw(" kick_next_pc=");pi5_uart_hex64(be32wire(r+48u));
    log_raw(" kick_a7=");pi5_uart_hex64(be32wire(r+52u));
    log_raw(" kick_insns=");pi5_uart_hex64(be32wire(r+56u));
    log_raw(" aga_phase=");pi5_uart_hex64(r[64]);
    log_raw(" df0=");pi5_uart_hex64(r[65]);
    log_raw(" aga_frames=");pi5_uart_hex64(r[66]);
    log_raw(" mouse=");pi5_uart_hex64(r[68]);
    log_raw(" dma=");pi5_uart_hex64(r[80]);
    log_raw("\n");
    if(rc==0xee || r[10]==0xee) {
        log_pair("BE_ESR",be32wire(r+100u));
        log_pair("BE_FAR",be32wire(r+104u));
        log_pair("BE_ELR",be32wire(r+108u));
    }
}

/* This is a PRIVATE user-provided combined E0+F8 Kickstart 1MiB ROM.
 * The CRC gates the physical firmware bytes to the known owned local file
 * without publishing or embedding its copyrighted contents in the ELF.
 */
#define BUNDLE_PHYSICAL UINT64_C(0x01000000)
#define BUNDLE_BYTES UINT64_C(1953792)
#define ROM_PHYSICAL UINT64_C(0x01001000)
#define ADF_PHYSICAL UINT64_C(0x01101000)
#define ADF_BYTES UINT32_C(901120)
#define ADF_CRC UINT32_C(0x0df619e4)
#define ROM_BYTES UINT32_C(0x00100000)
#define ROM_CRC UINT32_C(0x9c3ccd2e)
/* v77: firmware-declared actual RAM, not assumed or fabricated. */
extern int pi5_fdt_select_fast_video_v82(
    const void*,uint64_t,uint64_t,uint64_t,uint64_t,
    uint64_t*,uint32_t*,uint64_t*,uint32_t*);
static uint32_t pi5_fast_ram_bytes_v81;
static uint64_t pi5_fast_ram_phys_v78;
static uint64_t pi5_video_phys_v82;
static uint32_t pi5_video_bytes_v82;
static uint32_t crc32_rom(const volatile uint8_t *src,uint32_t bytes){
    uint32_t crc=UINT32_C(0xffffffff);
    for(uint32_t i=0;i<bytes;i++){
        crc^=src[i];
        for(unsigned b=0;b<8u;b++)
            crc=(crc>>1) ^ ((crc&1u)?UINT32_C(0xedb88320):0u);
    }
    return crc^UINT32_C(0xffffffff);
}
static uint32_t read_be32(const volatile uint8_t *p){
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|
           ((uint32_t)p[2]<<8)|p[3];
}
static uint32_t be32wire(const uint8_t *data) {
    return ((uint32_t)data[0]<<24)|((uint32_t)data[1]<<16)|
           ((uint32_t)data[2]<<8)|data[3];
}
static uint64_t be64wire(const uint8_t *p) {
    return ((uint64_t)be32wire(p)<<32)|be32wire(p+4);
}
static void hex(const char *name,uint64_t value);
static void pi5_print_native_exit_v61(const uint8_t *b);
static uint16_t be16wire(const uint8_t *b) {
    return (uint16_t)(((uint16_t)b[0]<<8)|b[1]);
}
/* A single 720p page of photo-critical evidence; full snapshot over UART. */
static void pi5_print_extended_fault(const uint8_t *b) {
    hex("FRF BUILD",0x137u);
    hex("68K LIVE PC",be64wire(b+320u));
    const uint32_t jit_valid=be32wire(b+676u);
    const uint32_t rom_valid=be32wire(b+712u);
    if(rom_valid) {
        hex("68K OPCODE 0",be16wire(b+680u));
        hex("68K OPCODE 1",be16wire(b+682u));
    } else hex("ROM SNAPSHOT INVALID",0u);
    if(jit_valid) {
        /* BE physical uint32 load != A64 little-endian instruction
         * encoding. Decode the actual fetched instruction by swapping
         * byte order; v48's displayed 0x14008012 is actually the
         * A64 opcode 0x12800014 (MOV W20,#-1), NOT a B +0x20048.
         */
        const uint32_t raw=be32wire(b+672u);
        const uint32_t ins=__builtin_bswap32(raw);
        const unsigned rn=(ins>>5)&31u;
        const unsigned rt=ins&31u;
        hex("ARM MEMORY BE",raw);
        hex("ARM BACKING LE",ins);
        /* An all-zero backing snapshot doesn't identify the fetched
         * instruction. Do not label its RN/RT as real registers.
         */
        if(ins!=0u) {
            hex("ARM RN INDEX",rn);
            hex("ARM RN VALUE",rn==31u?be64wire(b+632u):
                be64wire(b+384u+8u*rn));
            hex("ARM RT INDEX",rt);
        }
        for(unsigned i=0;i<9u;i++) {
            log_header("JIT_WORD");
            pi5_uart_hex64(i);
            log_raw("=");
            pi5_uart_hex64(be32wire(b+640u+4u*i));
            log_raw("\n");
        }
    } else hex("JIT SNAPSHOT INVALID",0u);
    hex("SCTLR FULL 64",be64wire(b+160u));
    hex("L2 CHIP PHYS",be64wire(b+752u));
    hex("CHIP AT PAR",be64wire(b+784u));
    hex("JIT RX PAR",be64wire(b+792u));
    hex("FAR WRITE PAR",be64wire(b+816u));
    hex("FAR READ PAR",be64wire(b+824u));
    hex("GUEST A3 X16",be64wire(b+832u));
    hex("GUEST D0 X19",be64wire(b+840u));
    hex("FAR L2 ENTRY",be64wire(b+848u));
    hex("BUS SKIPPED",be64wire(b+856u));
    hex("BUS LAST ELR",be64wire(b+864u));
    hex("OPEN BUS COUNT",be64wire(b+872u));
    hex("OPEN BUS FAR",be64wire(b+880u));
    hex("OPEN BUS A64",be64wire(b+888u));
    hex("OPEN BUS PC",be64wire(b+896u));
    hex("OPEN BUS REPEAT",be64wire(b+904u));
    hex("FAULT A64 DECODE",be64wire(b+912u));
    hex("JIT RETRIES",be64wire(b+800u));
    hex("RETRY ELR",be64wire(b+808u));
    hex("ESR EC CLASS",((be64wire(b+144u)>>26)&63u));
    hex("TCR LIVE",be64wire(b+768u));
    hex("L1 ROOT ENTRY",be64wire(b+744u));
    hex("TTBR0 LIVE",be64wire(b+728u));
    hex("ESR FULL 64",be64wire(b+144u));
    hex("FAR FULL 64",be64wire(b+136u));
    hex("ELR FULL 64",be64wire(b+128u));
    for(unsigned i=0;i<16u;i++) {
        if(!rom_valid)break;
        log_header("68K_ROM_WORD");
        pi5_uart_hex64(i);
        log_raw("=");
        pi5_uart_hex64(be16wire(b+680u+2u*i));
        log_raw("\n");
    }
    for(unsigned i=0;i<31u;i++) {
        log_header("ARM_GPR");
        pi5_uart_hex64(i);
        log_raw("=");
        pi5_uart_hex64(be64wire(b+384u+8u*i));
        log_raw("\n");
    }
    log_pair("ARM_SP",be64wire(b+632u));
    log_pair("68K_LIVE_A0",be64wire(b+328u));
    log_pair("68K_LIVE_D1",be64wire(b+240u));
    log_pair("68K_LIVE_D5",be64wire(b+272u));
    log_pair("SPSR_FULL_64",be64wire(b+152u));
    /* v64: highest-value exception data goes LAST, so the HDMI
     * fatal screen cannot scroll it off-screen. All numbers were
     * already captured by the proven BE exception handler; zero
     * additional BE MMU mappings or register accesses are needed.
     * Resident scanner: A4=x17, D4=x23, D1=x20, D0=x19.
     */
    const uint32_t has_jit=be32wire(b+676u);
    const uint32_t fault_word=has_jit?
       __builtin_bswap32(be32wire(b+672u)):0u;
    const unsigned base=(fault_word>>5)&31u;
    hex("NATIVE X17 (NOT A4)",be64wire(b+384u+17u*8u));
    hex("ROM RANGE END D4",be64wire(b+384u+23u*8u));
    hex("ROM RANGE D1",be64wire(b+384u+20u*8u));
    hex("ROM COUNT D0",be64wire(b+384u+19u*8u));
    hex("A0 RANGE BASE",be64wire(b+2592u));
    if(be64wire(b+2632u)) {
        hex("RANGE LIST 0",be64wire(b+2600u));
        hex("RANGE LIST 1",be64wire(b+2608u));
        hex("RANGE LIST 2",be64wire(b+2616u));
        hex("RANGE LIST 3",be64wire(b+2624u));
    } else hex("RANGE SNAPSHOT INVALID",0u);
    hex("ARM LOAD WORD",fault_word);
    hex("ARM LOAD BASE RN",has_jit?base:0xffffffffu);
    hex("ARM LOAD BASE VALUE",!has_jit?0u:
        base==31u?be64wire(b+632u):
        be64wire(b+384u+8u*base));
    hex("GUEST FAULT PC",be64wire(b+320u));
    hex("FAULT ESR",be64wire(b+144u));
    hex("FAULT FAR",be64wire(b+136u));
    hex("FAULT ARM ELR",be64wire(b+128u));
    hex("LIVE RX A64",__builtin_bswap32(be32wire(b+2656u)));
    hex("LIVE RW A64",__builtin_bswap32(be32wire(b+2660u)));
    hex("LIVE RX RN",(__builtin_bswap32(be32wire(b+2656u))>>5)&31u);
    hex("LIVE RX RN VALUE",be64wire(b+384u+8u*((__builtin_bswap32(be32wire(b+2656u))>>5)&31u)));
    hex("L1 IDX2 (8000)",be64wire(b+2640u));
    hex("ARM LOAD A64",fault_word);
    hex("ARM LOAD RN VALUE",!has_jit?0u:
        base==31u?be64wire(b+632u):
        be64wire(b+384u+8u*base));
    hex("RESIDENT LIST0",be64wire(b+2600u));
    hex("RESIDENT LIST1",be64wire(b+2608u));
    hex("RESIDENT NATIVE X17",be64wire(b+384u+17u*8u));
    hex("RESIDENT D4",be64wire(b+384u+23u*8u));
    hex("RESIDENT FAULT FAR",be64wire(b+136u));
    hex("RESIDENT FAULT ELR",be64wire(b+128u));
}

/* v76: Photo-friendly full guest register state at the live JIT abort.
 * The existing full UART trace remains untouched, and no new BE MMU
 * mapping or exception skip is introduced. */
static void pi5_print_resident_fault_v76(const uint8_t *b) {
    const uint64_t esr=be64wire(b+144u);
    const uint32_t rx=__builtin_bswap32(be32wire(b+2656u));
    const unsigned rn=(rx>>5)&31u;
    hex("V129 FAST BUS HITS",be64wire(b+2880u));
    hex("V129 FAST BUS READS",be64wire(b+2888u));
    hex("V129 FAST BUS WRITES",be64wire(b+2896u));
    hex("V129 FAST LAST FAR",be64wire(b+2904u));
    hex("V129 FAST LAST ARM",be64wire(b+2912u));
    hex("V129 BUS ATTEMPT A64",be64wire(b+912u));
    hex("V129 EXEC ALIAS A64",__builtin_bswap32(be32wire(b+2656u)));
    hex("V129 WRITER ALIAS A64",__builtin_bswap32(be32wire(b+2660u)));
    hex("V129 ESR",esr);
    hex("V129 DFSC",(esr&63u));
    hex("V129 WNR",(esr>>6)&1u);
    hex("V129 FAR",be64wire(b+136u));
    hex("V129 ELR",be64wire(b+128u));
    hex("V129 LIVE 68K PC",be64wire(b+320u));
    hex("V129 A4 X17",be64wire(b+384u+17u*8u));
    hex("V129 D4 X23",be64wire(b+384u+23u*8u));
    hex("V129 D0 X19",be64wire(b+384u+19u*8u));
    hex("V129 D1 X20",be64wire(b+384u+20u*8u));
    hex("V129 A7 X29",be64wire(b+384u+29u*8u));
    hex("V129 ARM RX A64",rx);
    hex("V129 RN INDEX",rn);
    hex("V129 RN AT FAULT",rn==31u?be64wire(b+632u):be64wire(b+384u+rn*8u));
    hex("V129 RANGE LIST 0",be64wire(b+2600u));
    hex("V129 RANGE LIST 1",be64wire(b+2608u));
}
/* v61 real non-exception return: cause + live native CPU state.
 * A bus record stores: PC, FAR, A64 opcode, value, flags (size/direction).
 * All 16 records over UART and 2-per-line over HDMI at 1080p.
 */
static void pi5_diag_cat_v61(char out[96],unsigned *at,const char *s) {
    while(*s && *at<94u)out[(*at)++]=*s++;
    out[*at]=0;
}
static void pi5_diag_hex_v61(char out[96],unsigned *at,uint64_t x,
                              unsigned digits) {
    static const char hexdigits[]="0123456789ABCDEF";
    if(digits>16u)digits=16u;
    for(unsigned i=0;i<digits && *at<94u;i++) {
        const unsigned sh=(digits-1u-i)*4u;
        out[(*at)++]=hexdigits[(x>>sh)&15u];
    }
    out[*at]=0;
}
static void pi5_print_native_exit_v61(const uint8_t *b) {
    hex("FRF BUILD",0x137u);
    hex("BE PAYLOAD HASH64",FRF_BE_FINGERPRINT_SHA256_HIGH64);
    hex("RETURN REASON",be64wire(b+920u));
    hex("STUB CALLS",be64wire(b+928u));
    hex("STUB ID",be64wire(b+936u));
    hex("STUB CALLER LR",be64wire(b+944u));
    hex("JIT PUBLISH ERROR",be64wire(b+952u));
    hex("JIT PUBLISH A",be64wire(b+960u));
    hex("JIT PUBLISH N",be64wire(b+968u));
    hex("JIT PUBLISH RC",be64wire(b+976u));
    hex("JIT PUBLISH RX",be64wire(b+984u));
    hex("NATIVE LOOP EXIT",be64wire(b+992u));
    hex("BUS EVENTS TOTAL",be64wire(b+1000u));
    hex("HOST DC CLEAN CALLS",be64wire(b+1816u));
    hex("HOST IC INVAL CALLS",be64wire(b+1824u));
    hex("GUEST CACHE INVAL",be64wire(b+1832u));
    log_pair("PC ZERO HITS",be64wire(b+1840u));
    hex("PC ZERO A7",be64wire(b+1848u));
    hex("PC ZERO STACK TOP",be64wire(b+1856u));
    hex("PC ZERO STACK PREV",be64wire(b+1864u));
    hex("LAST JIT PC",be64wire(b+1872u));
    log_pair("PREV DISPATCH PC",be64wire(b+1880u));
    log_pair("TOTAL DISPATCHES",be64wire(b+1888u));
    log_pair("NATIVE_UNIT_PC",be64wire(b+1896u));
    for(unsigned i=0;i<12u;i++) {
        const uint64_t rec=be64wire(b+1904u+i*8u);
        if(!rec)continue;
        log_header("JIT_HISTORY");
        pi5_uart_hex64(i);
        log_raw(" PC=");pi5_uart_hex64(rec>>32);
        log_raw(" A7=");pi5_uart_hex64((uint32_t)rec);
        log_raw("\n");
    }
    log_pair("NATIVE_UNIT_LEN",be64wire(b+2000u));
    log_pair("NATIVE_IN_BLOCK",be64wire(b+2008u));
    hex("BSR LIVE A7",be64wire(b+2312u));
    hex("BSR SAVED ISP",be64wire(b+2320u));
    hex("A7 LAST GOOD PC",be64wire(b+2328u));
    hex("A7 FIRST BAD PC",be64wire(b+2336u));
    hex("A7 FIRST BAD VALUE",be64wire(b+2344u));
    hex("A7 BAD SAVED ISP",be64wire(b+2352u));
    hex("A7 BAD SAVED A7",be64wire(b+2360u));
    log_pair("A7 BAD SR",be64wire(b+2368u));
    log_pair("A7 BAD DISPATCH",be64wire(b+2376u));
    const char *sites[5]={"MOVEA 80334","BSR 80346","BSR TARGET","RTS 8041C","RET 8034A"};
    for(unsigned i=0;i<5u;i++) {
        const uint32_t off=2048u+i*48u;
        if(!be64wire(b+off))continue;
        const uint64_t a7=be64wire(b+off+8u);
        const uint64_t m3fc=be64wire(b+off+24u);
        const uint64_t m400=be64wire(b+off+32u);
        log_header("STACK_PROBE");
        log_raw(sites[i]);log_raw(" A7=");
        pi5_uart_hex64(a7);
        log_raw(" @03F8=");pi5_uart_hex64(be64wire(b+off+16u));
        log_raw(" @03FC=");pi5_uart_hex64(m3fc);
        log_raw(" @0400=");pi5_uart_hex64(m400);
        log_raw(" @0404=");pi5_uart_hex64(be64wire(b+off+40u));
        log_raw("\n");
        char row[96]={0};unsigned j=0u;
        pi5_diag_cat_v61(row,&j,sites[i]);
        pi5_diag_cat_v61(row,&j," A7=");
        pi5_diag_hex_v61(row,&j,a7,8u);
        pi5_diag_cat_v61(row,&j," 3FC=");
        pi5_diag_hex_v61(row,&j,m3fc,8u);
        pi5_diag_cat_v61(row,&j," 400=");
        pi5_diag_hex_v61(row,&j,m400,8u);
        pi5_hdmi_line(row);
    }
    /* The live guest snapshot was saved by M68K_SaveContext, not inferred
     * from scratch registers x16/x19 in an abort handler.
     */
    for(unsigned i=0;i<8u;i++) {
        char label[8]={'D',(char)('0'+i),0};
        log_pair(label,be32wire(b+1024u+i*4u));
        label[0]='A';
        log_pair(label,be32wire(b+1056u+i*4u));
        char row[96]={0};
        unsigned at=0u;
        pi5_diag_cat_v61(row,&at,"D");
        pi5_diag_hex_v61(row,&at,i,1u);
        pi5_diag_cat_v61(row,&at,"=");
        pi5_diag_hex_v61(row,&at,be32wire(b+1024u+i*4u),8u);
        pi5_diag_cat_v61(row,&at," A");
        pi5_diag_hex_v61(row,&at,i,1u);
        pi5_diag_cat_v61(row,&at,"=");
        pi5_diag_hex_v61(row,&at,be32wire(b+1056u+i*4u),8u);
        pi5_hdmi_line(row);
    }
    log_pair("LIVE_DA_PC",be32wire(b+1088u));
    log_pair("LIVE_DA_SR",be32wire(b+1092u));
    log_pair("LIVE_DA_INSNS",be64wire(b+1096u));
    for(unsigned i=0;i<16u;i++) {
        const unsigned at=1152u+40u*i;
        const uint64_t guestpc=be64wire(b+at);
        const uint64_t address=be64wire(b+at+8u);
        const uint64_t opcode=be64wire(b+at+16u);
        const uint64_t value=be64wire(b+at+24u);
        const uint64_t flags=be64wire(b+at+32u);
        if(!flags)continue;
        log_header("BUS_HISTORY");
        pi5_uart_hex64(i);
        log_raw(" PC=");pi5_uart_hex64(guestpc);
        log_raw(" FAR=");pi5_uart_hex64(address);
        log_raw(" A64=");pi5_uart_hex64(opcode);
        log_raw(" VALUE=");pi5_uart_hex64(value);
        log_raw(" TYPE=");pi5_uart_hex64(flags);
        log_raw("\n");
    }
    /* Two bus events per HDMI line: 16-event chronological tail.
     * R/W and size are derived from recorded syndrome flags.
     * Each event is: index PC:address direction/size return_low16.
     * Full 64-bit values and ARM opcodes are on UART.
     */
    for(unsigned i=0;i<16u;i+=2u) {
        char row[96]={0};
        unsigned at=0u;
        for(unsigned j=0;j<2u;j++) {
            const unsigned n=i+j;
            const unsigned off=1152u+40u*n;
            const uint64_t flags=be64wire(b+off+32u);
            if(!flags)continue;
            if(at)pi5_diag_cat_v61(row,&at," | ");
            pi5_diag_cat_v61(row,&at,"B");
            pi5_diag_hex_v61(row,&at,n,2u);
            pi5_diag_cat_v61(row,&at," ");
            pi5_diag_hex_v61(row,&at,be64wire(b+off),6u);
            pi5_diag_cat_v61(row,&at,":");
            pi5_diag_hex_v61(row,&at,be64wire(b+off+8u),6u);
            pi5_diag_cat_v61(row,&at,flags&256u?" W":" R");
            pi5_diag_hex_v61(row,&at,flags&255u,1u);
            pi5_diag_cat_v61(row,&at,"/");
            pi5_diag_hex_v61(row,&at,be64wire(b+off+24u),4u);
        }
        if(at)pi5_hdmi_line(row);
    }
}
static void say(const char *s){
    pi5_hdmi_line(s);
    log_header("TEXT");log_raw(s);log_raw("\n");
}
static void hex(const char *name,uint64_t value) {
    pi5_hdmi_hex(name,value);
    log_pair(name,value);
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
    /* Serial + HDMI identity before any BE entry. */
    if(screen) {
        pi5_hdmi_hex("BOOT BUILD",0x137u);
        pi5_hdmi_hex("BOOT BE SHA8",
                     (uint32_t)(FRF_BE_FINGERPRINT_SHA256_HIGH64>>32));
    }
    /* v0.19 logger: never silence UART simply because HDMI works. */
    serial=1;
    log_raw("FRFLOG19 BEGIN native-emu68 pi5 aga119\n");
    log_pair("BOOT_BUILD",0x137u);
    log_pair("BOOT_BE_SHA8",(uint32_t)(FRF_BE_FINGERPRINT_SHA256_HIGH64>>32));
    log_pair("HDMI_AVAILABLE",(uint64_t)screen);
    pi5_hdmi_stage(1u);
    pi5_hdmi_checkpoint_v118(1u);
    say("FRF SD LOG DEVELOPMENT BUILD - NOT RELEASED OR HARDWARE VERIFIED");
    say("NOT E-UAE / NOT A SOFTWARE INTERPRETER");
    say("REAL KICKSTART 3.1 BOOT + SYSINFO DF0 NATIVE EMU68");
    hex("FIRMWARE DEVICE TREE",dtb);
    hex("CURRENTEL",pi5_hw_read_currentel());
    if(pi5_hw_enter_el1()!=0)
        fail("FAIL: EL1 HANDOFF");
    pi5_hdmi_stage(2u);
    pi5_hdmi_checkpoint_v118(2u);
    if(pi5_hw_read_sctlr()&1u)
        fail("FAIL: LE MMU MUST BE OFF BEFORE BE");
    uint64_t mmfr0;
    __asm__ volatile("mrs %0,id_aa64mmfr0_el1":"=r"(mmfr0));
    hex("ID_AA64MMFR0_EL1",mmfr0);
    /* ARMv8 ID_AA64MMFR0_EL1.BigEnd bitfield [11:8] advertises EL1 BE. */
    if(((mmfr0>>8)&15u)==0u)
        fail("FAIL: CPU DID NOT ADVERTISE BIG ENDIAN");
    pi5_hdmi_stage(4u);
    pi5_hdmi_checkpoint_v118(3u);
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
    /* Firmware must preload the private ROM at PA 16MiB and advertise
     * precisely that region via FDT /chosen; no guess, no Pi3/Pi4 SD IO.
     * Never read arbitrary physical pointers without FDT/range checks.
     */
    if(dtb<UINT64_C(0x00010000) || dtb>=UINT64_C(0x40000000) ||
       (dtb&3u)) fail("FAIL: INVALID FDT POINTER");
    uint64_t rom_start=0u,rom_end=0u;
    const int fdt_error=pi5_fdt_initrd((const void*)(uintptr_t)dtb,
                                      &rom_start,&rom_end);
    if(fdt_error!=0) {
        hex("FDT ERROR",(uint64_t)(int64_t)fdt_error);
        fail("FAIL: FIRMWARE KICKSTART INITRD MISSING");
    }
    /* v129 read-only RP1 firmware DT discovery. This is *NOT*
     * a native USB host and must never blindly dereference the
     * candidate RP1 PCIe BAR when firmware may have reset it.
     * The actual xHCI host needs PCIe handoff, BAR validation,
     * DMA rings, interrupt-IN and real boot-HID reports.
     */
    pi5_rp1_fdt_usb_v129_t usb_nodes={0};
    const int rp1_fdt_rc=pi5_rp1_fdt_usb_v129(
                           (const void*)(uintptr_t)dtb,&usb_nodes);
    hex("V129 RP1 DT SCAN RC",(uint32_t)rp1_fdt_rc);
    hex("V129 RP1 NODES",usb_nodes.rp1_nodes);
    hex("V129 DWC3 USB NODES",usb_nodes.dwc3_usb_nodes);
    hex("V129 USB0 NODE",usb_nodes.usb0_named);
    hex("V129 USB1 NODE",usb_nodes.usb1_named);
    say("RP1 USB: DISCOVERY ONLY - NATIVE HOST NOT INITIALIZED");
    /* The successful SysInfo native-JIT boot is not gated on USB. */
    hex("KICKSTART ROM PA",rom_start);
    hex("KICKSTART ROM END",rom_end);
    if(rom_start!=BUNDLE_PHYSICAL || rom_end!=BUNDLE_PHYSICAL+BUNDLE_BYTES)
        fail("FAIL: KICKSTART ROM PHYSICAL RANGE");
    /* The 68K guest accesses VA $08000000 but firmware has reserved
     * that PHYSICAL address. Choose a separate contiguous 32MiB DRAM
     * window based on the actual Pi5 FDT memory and reservations. */
    const volatile uint8_t *fdt_bytes=
        (const volatile uint8_t*)(uintptr_t)dtb;
    const uint64_t dtb_bytes=(uint64_t)read_be32(fdt_bytes+4u);
    uint64_t fb_pa=0u,fb_bytes=0u;
    if(screen) {
        const volatile struct pi5_hdmi_fb *fb=pi5_hdmi_state();
        fb_pa=(uint64_t)fb->phys;
        fb_bytes=(uint64_t)fb->size;
    }
    /* Separate ARM-side AGA staging pool, not Amiga Fast RAM or GPU
     * firmware scanout. The FDT allocator selects BOTH in one pass. */
    pi5_hdmi_checkpoint_v118(4u);
    const int select_rc=pi5_fdt_select_fast_video_v82(
        (const void*)(uintptr_t)dtb,dtb,dtb_bytes,fb_pa,fb_bytes,
        &pi5_fast_ram_phys_v78,&pi5_fast_ram_bytes_v81,
        &pi5_video_phys_v82,&pi5_video_bytes_v82);
    hex("V129 FAST RAM SELECT RC",(uint64_t)(int64_t)select_rc);
    hex("V129 GUEST RAM ADDRESS",UINT64_C(0x08000000));
    hex("V129 PHYSICAL RAM BACKING",pi5_fast_ram_phys_v78);
    hex("V129 PHYSICAL RAM BYTES",pi5_fast_ram_bytes_v81);
    hex("V129 FAST RAM MiB",(uint64_t)(pi5_fast_ram_bytes_v81>>20));
    hex("V129 FAST RAM GUEST END",UINT64_C(0x08000000)+
        (uint64_t)pi5_fast_ram_bytes_v81-1u);
    hex("V129 ARM VIDEO RAM MiB",(uint64_t)(pi5_video_bytes_v82>>20));
    hex("V129 ARM VIDEO BACKING",pi5_video_phys_v82);
    if(select_rc || !pi5_fast_ram_phys_v78 || !pi5_video_phys_v82)
        fail("FAIL: V129 NO DISJOINT FAST+VIDEO RAM");
    const volatile uint8_t *bundle=(const volatile uint8_t*)(uintptr_t)BUNDLE_PHYSICAL;
    static const uint8_t magic[8]={'F','R','F','5','A','G','A','1'};
    for(unsigned i=0;i<8u;i++)
        if(bundle[i]!=magic[i])fail("FAIL: BUNDLE MAGIC");
    /* Firmware bundle header fields are LITTLE endian and read as bytes;
     * this LE frontend must never parse a C struct with ABI padding.
     */
    if(bundle[8]!=1u || bundle[9]!=0u ||
       bundle[12]!=0u || bundle[13]!=0x10u ||
       bundle[20]!=0x2eu || bundle[21]!=0xcdu ||
       bundle[22]!=0x3cu || bundle[23]!=0x9cu)
        fail("FAIL: BUNDLE VERSION/OFFSET/CRC HEADER");
    const volatile uint8_t *rom=(const volatile uint8_t*)(uintptr_t)ROM_PHYSICAL;
    const volatile uint8_t *adf=(const volatile uint8_t*)(uintptr_t)ADF_PHYSICAL;
    const uint32_t crc=crc32_rom(rom,ROM_BYTES);
    hex("KICKSTART 1MB CRC32",crc);
    if(crc!=ROM_CRC) fail("FAIL: KICKSTART CONTENTS DO NOT MATCH");
    if(bundle[24]!=0u || bundle[25]!=0x10u || bundle[26]!=0x10u ||
       bundle[28]!=0u || bundle[29]!=0xc0u || bundle[30]!=0x0du ||
       bundle[32]!=0xe4u || bundle[33]!=0x19u ||
       bundle[34]!=0xf6u || bundle[35]!=0x0du)
        fail("FAIL: SYSINFO ADF OFFSET/LENGTH HEADER");
    const uint32_t adf_crc=crc32_rom(adf,ADF_BYTES);
    hex("SYSINFO ADF CRC32",adf_crc);
    if(adf_crc!=ADF_CRC ||
       adf[0]!='D'||adf[1]!='O'||adf[2]!='S'||adf[3]!=0u ||
       read_be32(adf+(880u*512u))!=2u)
        fail("FAIL: SYSINFO ADF VALIDATION");
    if(read_be32(rom)!=UINT32_C(0x11144ef9) ||
       read_be32(rom+0x80000u)!=UINT32_C(0x11144ef9) ||
       read_be32(rom+0x80004u)!=UINT32_C(0x00f800d2))
        fail("FAIL: E0/F8 KICKSTART HEADER/RESET");
    hex("KICKSTART 68K RESET PC",read_be32(rom+0x80004u));
    say("PASS: PRIVATE KICKSTART ROM 1MB E0/F8");
    say("PASS: REAL SYSINFO ADF 880KB PRELOADED");
    for(unsigned i=0;i<sizeof(be_result);i++)be_result[i]=0;
    /* Reserved 3072-byte LE<->BE report slots 2640..2655 are unused
     * by previous diagnostics. Pass physical backing in BE wire format
     * before BOTH the native smoke and continuous BE entry. */
    for(unsigned i=0;i<8u;i++)
        be_result[2640u+i]=(uint8_t)(pi5_fast_ram_phys_v78>>(56u-i*8u));
    be_result[2648u]='F';be_result[2649u]='R';
    be_result[2650u]='7';be_result[2651u]='8';
    be_result[2652u]=(uint8_t)(pi5_fast_ram_bytes_v81>>24);
    be_result[2653u]=(uint8_t)(pi5_fast_ram_bytes_v81>>16);
    be_result[2654u]=(uint8_t)(pi5_fast_ram_bytes_v81>>8);
    be_result[2655u]=(uint8_t)(pi5_fast_ram_bytes_v81);
    /* v82 first-entry-only BE-wire metadata. 2920..2935 is written by
     * v71 stack diagnostics LATER; the BE runtime caches the video PA
     * and size before those diagnostics may overwrite this buffer. */
    for(unsigned i=0;i<8u;i++)
        be_result[2920u+i]=(uint8_t)(pi5_video_phys_v82>>(56u-i*8u));
    be_result[2928u]=(uint8_t)(pi5_video_bytes_v82>>24);
    be_result[2929u]=(uint8_t)(pi5_video_bytes_v82>>16);
    be_result[2930u]=(uint8_t)(pi5_video_bytes_v82>>8);
    be_result[2931u]=(uint8_t)pi5_video_bytes_v82;
    be_result[2932u]='V';be_result[2933u]='I';
    be_result[2934u]='8';be_result[2935u]='2';

    /* v0.17: real Emu68 JIT + Kickstart first LEA + original AGA core.
     * v0.16 established that BE MMU/Chip RAM accesses work on Pi5.
     * Nonzero switch selects the previously implemented real JIT path.
     */
    be_result[127]=1u;
    /* Emu68's generated ARM64 JIT uses SIMD v19/v20 for 68K flags,
     * so FP/SIMD register access must be enabled at EL1.
     */
    uint64_t cpacr;
    __asm__ volatile("mrs %0,cpacr_el1":"=r"(cpacr));
    cpacr|=UINT64_C(3)<<20;
    __asm__ volatile("msr cpacr_el1,%0\nisb"::"r"(cpacr):"memory");
    /* Pi5 v1.37: working original LE Emu68AGA v1.29 0x80000 boot.
     * Launch USB on ARM core1 and immediately continue into original
     * BE JIT/WorkBench regardless of PCIe, mouse or PSCI state.
     * Do not initialize RP1 hardware on main BE guest core.
     */
    const int usb_core_rc_v137 =
      pi5_usb_native_launch_v137((const void*)(uintptr_t)dtb);
    hex("V138 NATIVE RP1 USB CORE1 PSCI", (uint32_t)usb_core_rc_v137);
    say("BE GATE: SWITCH MMU OFF -> BE, BUILD BE MMU");
    say("EMU68: NATIVE JIT THEN REAL KICKSTART LEA");
    pi5_hdmi_stage(6u);
    pi5_hdmi_checkpoint_v118(5u);
    /* BE entry at exactly 0x400000; payload initializes its own stack.
     * Assembly flips EE without ever interpreting an LE table as BE.
     */
    int status=pi5_be_gate_call(start,be_result,ROM_PHYSICAL,ROM_BYTES);
    pi5_hdmi_checkpoint_v118(6u);
    log_be_diagnostics(be_result,status);
    if(status==0 && be_result[0]=='B' && be_result[1]=='E' &&
       be_result[2]=='M' && be_result[3]=='O' && be_result[10]==0x63u) {
        pi5_hdmi_stage(7u);
        say("PASS: BE MMU + CHIP RAM + SHARED CIA MAP");
        say("PASS: MMU-ONLY DISABLED + LE RETURN");
        park();
    }
    hex("EMU68 BE RETURN", (uint64_t)(unsigned)status);
    hex("EMU68 PHASE",be_result[10]);
    if(status==0xee || be_result[10]==0xee) {
            pi5_print_extended_fault(be_result);
        fail("FAIL: BE MMU EXCEPTION - ESR/FAR/ELR ABOVE");
    }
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
    hex("KICKSTART ROM PHASE",be_result[40]);
    hex("KICKSTART 68K OPCODES",be_result[41]);
    hex("KICKSTART ARM OPCODES",be_result[42]);
    hex("KICKSTART FIRST PC",be32wire(be_result+44u));
    hex("KICKSTART NEXT PC",be32wire(be_result+48u));
    hex("KICKSTART A7",be32wire(be_result+52u));
    hex("KICKSTART INSNS",be32wire(be_result+56u));
    hex("KICKSTART COMPLETE MARKER",be_result[60]);
    hex("AGA119 CORE PHASE",be_result[64]);
    hex("AGA119 SYSINFO DF0",be_result[65]);
    hex("AGA119 FRAMES",be_result[66]);
    hex("AGA119 IRQ IPL",be_result[67]);
    hex("MOUSE HID REPORTS",be_result[68]);
    hex("MOUSE JOY0DAT",be32wire(be_result+72u));
    hex("AGA119 CHIP RAM BYTES",be32wire(be_result+76u));
    hex("IKPLUS PAULA DF0 DMA",be_result[80]);
    if(status!=0 || be_result[0]!='B' || be_result[1]!='E' ||
       be_result[2]!='M' || be_result[3]!='T' ||
       be_result[4]!='J' || be_result[5]!='C' ||
       be_result[6]!='6' || be_result[7]!='9' ||
       be_result[8]!='P' || be_result[40]!=6u ||
       be_result[41]!=1u || be_result[42]==0u ||
       be32wire(be_result+44u)!=UINT32_C(0x00f800d2) ||
       be32wire(be_result+48u)!=UINT32_C(0x00f800d6) ||
       be32wire(be_result+52u)!=UINT32_C(0x00000400) ||
       be32wire(be_result+56u)!=1u || be_result[60]!='K' || be_result[64]!=6u ||
       be_result[65]!=1u || be_result[66]==0u ||
       be32wire(be_result+76u)!=0x200000u || be_result[80]!=1u)
        {
            hex("FAILED JIT EXACT CODE",(uint64_t)(unsigned)status);
            fail("FAIL: NATIVE EMU68 AGA119 IKPLUS V0.41 JIT GLOBAL ICACHE INVALIDATION AB TEST");
        }
    pi5_hdmi_stage(9u);
    pi5_hdmi_checkpoint_v118(7u);
    hex("REAL EMU68 MAINLOOP LINK",be_result[84]);
    hex("REAL EMU68 MAINLOOP EXEC",be_result[85]);
    say("PASS: EMU68 1.119 AARCH64 BE TRANSLATOR");
    say("PASS: REAL JIT 68K D0=6 D1=9 PC+8");
    say("PASS: MMU-OFF BE/LE TRANSITION + JIT CRC");
    say("PASS: KICKSTART ROM F800D2 JIT -> F800D6");
    say("PASS: REAL KICKSTART FIRST LEA A7=0400");
    say("PASS: ORIGINAL AGA119 CORE + SYSINFO DF0");
    say("PASS: MOUSE HID -> AMIGA INPUT ROUTE");
    say("GATED: RP1 USB HOST, FULL CIA AND RESET LOOP");
    say("THIS IS ROM EXECUTION, NOT WORKBENCH YET");
    say("NO E-UAE CPU USED IN THIS BOOT IMAGE");
    say("PI5 68K STOP YIELDS TO AGA; NO WFI DEADLOCK");
    say("AGA PACED BY CNTVCT (PAL HORIZONTAL RATE)");
    say("NO SERIAL CABLE REQUIRED");
    /* SDHCI PIO disk logger has no proven Pi5 read path (phase 8).
     * Do not reset the live SD controller or waste boot time on that
     * hardware experiment. The priority is native Emu68/AGA operation.
     * No serial cable is needed: real 68K PC, instruction and AGA counters
     * are rendered to the HDMI framebuffer by the BE CPU.
     */
    int sdlog_ok=0;
    say("FRF EMU68AGA PI5 V1.37 - NATIVE Pi4-PORT USB / original JIT");
    say("SD WRITE LOCKED FOR RDB SAFETY; HDMI+UART DIAGNOSTICS");
    pi5_hdmi_stage(9u);
    pi5_hdmi_checkpoint_v118(7u);
    /* Enter Emu68's BE execution domain once; AGA runs cooperatively
     * there and renders into a framebuffer alias. The old call/flush/
     * return diagnostic loop is retained below only as a fault fallback.
     * An empty framebuffer skips mapping and leaves original diagnostics
     * intact. Do not alter the Pi 3 working code.
     */
    if(screen) {
        /* BCM2712 MMU-off memory may reject unaligned device accesses.
         * 'volatile' prevents the compiler combining distinct 32-bit
         * structure members into a single unaligned 64-bit load.
         * This was the v0.35 ELR 0x818B0 abort (LDUR X1,[X0,#12]).
         */
        const volatile struct pi5_hdmi_fb *f=pi5_hdmi_state();
        const uint32_t params[5]={
            (uint32_t)f->phys,f->size,f->pitch,f->width,f->height};
        for(unsigned j=0;j<5u;j++) {
            unsigned at=24u+j*4u;
            be_result[at+0]=(uint8_t)(params[j]>>24);
            be_result[at+1]=(uint8_t)(params[j]>>16);
            be_result[at+2]=(uint8_t)(params[j]>>8);
            be_result[at+3]=(uint8_t)params[j];
        }
        be_result[44]=(uint8_t)f->depth;
        be_result[45]=(uint8_t)f->order;
        be_result[126]=0x35u;
        say("EMU68 PI5: DIRECT REAL KICKSTART 3.1 + SYSINFO DF0");
        say("HDMI TOP HEX VALUES: 68K PC / 68K INSNS / AGA FRAMES");
        pi5_be_fault_regs_v100[3]=0u; /* invalidate before call */
        const int continuous=pi5_be_gate_call(start,be_result,ROM_PHYSICAL,ROM_BYTES);
        pi5_hdmi_checkpoint_v118(8u);
        /* SD LOG DEV: this remains an UNRELEASED build. Record the BE
         * failure through the guarded LE SDHCI after BE/MMU return.
         * No raw sector write is possible unless FAT32 validated
         * FRFTRACE.BIN and both mirrored FATs agree.
         */
        int frf_sd_status=safe_sd_init();
        if(frf_sd_status==0) {
            const uint32_t pc=be32wire(be_result+92u);
            const uint32_t insns=be32wire(be_result+96u);
            const uint32_t a7=be32wire(be_result+1056u+7u*4u);
            const uint32_t saved_isp=(uint32_t)be64wire(be_result+2352u);
            const uint32_t code=(uint32_t)continuous;
            if(safe_sd_detail(0x129u,0xF0u,pc,insns,
                              a7,saved_isp,be32wire(be_result+100u),code)!=0)
                frf_sd_status=-2;
            /* Capture the first A7 drift and all five BSR/RTS stack
             * checkpoints. A failure disarms the logger safely.
             */
            if(frf_sd_status==0 && be64wire(be_result+2336u)) {
                if(safe_sd_detail(0x129u,0xA7u,
                     (uint32_t)be64wire(be_result+2336u),
                     (uint32_t)be64wire(be_result+2376u),
                     (uint32_t)be64wire(be_result+2344u),
                     (uint32_t)be64wire(be_result+2352u),
                     (uint32_t)be64wire(be_result+2328u),
                     (uint32_t)be64wire(be_result+2360u))!=0)
                    frf_sd_status=-3;
            }
            for(unsigned i=0;i<5u && frf_sd_status==0;i++) {
                const unsigned off=2048u+48u*i;
                if(!be64wire(be_result+off))continue;
                static const uint32_t site_pc[5]={
                    0x00f80334u,0x00f80346u,0x00f803b0u,
                    0x00f8041cu,0x00f8034au
                };
                if(safe_sd_detail(0x129u,0xA0u+i,site_pc[i],
                    insns,(uint32_t)be64wire(be_result+off+8u),
                    (uint32_t)be64wire(be_result+off+24u),
                    (uint32_t)be64wire(be_result+off+32u),code)!=0)
                    frf_sd_status=-4;
            }
            for(unsigned i=0;i<16u && frf_sd_status==0;i++) {
                const unsigned off=1152u+40u*i;
                const uint32_t flags=(uint32_t)be64wire(be_result+off+32u);
                if(!flags)continue;
                if(safe_sd_detail(0x129u,0xB0u,
                    (uint32_t)be64wire(be_result+off),
                    (uint32_t)be64wire(be_result+off+16u),
                    (uint32_t)be64wire(be_result+off+8u),
                    (uint32_t)be64wire(be_result+off+24u),
                    i,flags)!=0)
                    frf_sd_status=-5;
            }
        }
        hex("FRF SD LOG STATUS",(uint32_t)frf_sd_status);
        hex("FRF SD LOG ERROR",pi5_sdlog_error());
        hex("FRF SD LOG RECORDS",pi5_sdlog_count());
        if(continuous!=0xee && be_result[10]!=0xee)
            pi5_hdmi_diagnostic_mode_v61();
        /* Do not rely solely on the top banner in cropped boot photos. */
        pi5_hdmi_checkpoint_v118(9u);
        hex("FRF BUILD",0x137u);
        hex("BOOT BE SHA8",
            (uint32_t)(FRF_BE_FINGERPRINT_SHA256_HIGH64>>32));
        hex("EMU68 CONTINUOUS EXIT",continuous);
        if(continuous==0xee || be_result[10]==0xee) {
            /* v101: show verified register transport FIRST, on a fresh
             * fault page. Never scroll it away with old report values. */
            pi5_hdmi_fault_mode_v118();
            say("PI5 V1.29 REAL JIT EXCEPTION - DIRECT GPR DIAGNOSTIC");
            hex("V129 BE RETURN STATUS",(uint64_t)(unsigned)continuous);
            const uint64_t valid_gpr=pi5_be_fault_regs_v100[3];
            const uint64_t gpr_esr=pi5_be_fault_regs_v100[0];
            const uint64_t gpr_far=pi5_be_fault_regs_v100[1];
            const uint64_t gpr_elr=pi5_be_fault_regs_v100[2];
            hex("V129 GPR CARRIER VALID",valid_gpr);
            if(valid_gpr!=1u) {
                say("NO REGISTER CARRIER: BE EXCEPTION PATH DID NOT RETURN");
                say("OLD ESR/FAR/ELR SUPPRESSED AS UNTRUSTWORTHY");
                fail("FAIL PI5 V129 - DIRECT EXCEPTION TRANSFER FAILED");
            }
            if(valid_gpr==1u) {
                hex("V129 GPR ESR",gpr_esr);
                hex("V129 GPR FAR",gpr_far);
                hex("V129 GPR ELR",gpr_elr);
                /* First screenshot: exact native->68K opcode attribution.
                 * Show before old verbose register dump and fatal(). */
                if(be64wire(be_result+2744u)==UINT64_C(0xF125ABCD)) {
                    hex("V129 68K SOURCE PC",be64wire(be_result+2752u));
                    hex("V129 68K OPCODE",be64wire(be_result+2760u));
                    hex("V129 UNIT 68K START",be64wire(be_result+2768u));
                    hex("V129 A64 WORD INDEX",be64wire(be_result+2784u));
                    hex("V129 68K MAP COUNT IDX",be64wire(be_result+2792u));
                    hex("V129 A64 RX PREV -32",be64wire(be_result+2800u)>>32u);
                } else {
                    hex("V129 NO GUEST MAP",be64wire(be_result+2744u));
                }

                hex("V129 A64 OPCODE VALID",pi5_be_fault_regs_v100[5]);
                hex("V129 A64 OPCODE",pi5_be_fault_regs_v100[4]);
                hex("V129 GPR EC",(gpr_esr>>26u)&63u);
                hex("V129 GPR WNR",(gpr_esr>>6u)&1u);
                hex("V129 GPR DFSC",gpr_esr&63u);
                /* v114: these direct carrier values are read before
                 * any untrusted shared fault report or early fail().
                 * X30=ELR may indicate bad RET; if X30 is legitimate
                 * while ELR is bad, investigate an indirect BR/BLR. */
                hex("V129 NATIVE LR X30",pi5_be_fault_regs_v100[6]);
                hex("V129 NATIVE GUEST X18",pi5_be_fault_regs_v100[7]);
                hex("V129 NATIVE A7 X29",pi5_be_fault_regs_v100[8]);
                hex("V129 NATIVE A3 X16",pi5_be_fault_regs_v100[9]);
                hex("V129 NATIVE X6 BASE",be64wire(be_result+384u+6u*8u));
                hex("V129 NATIVE W4 SOURCE",be64wire(be_result+384u+4u*8u)&0xffffu);
                hex("V129 NATIVE X0",pi5_be_fault_regs_v100[10]);
                hex("V129 NATIVE D0 X19",pi5_be_fault_regs_v100[11]);
                hex("V129 NATIVE JIT X12",pi5_be_fault_regs_v100[12]);
                hex("V129 NATIVE A0 X13",pi5_be_fault_regs_v100[13]);
                hex("V129 NATIVE SP",pi5_be_fault_regs_v100[14]);
                hex("V129 NATIVE A4 X17",pi5_be_fault_regs_v100[15]);
                hex("V129 FAULT STAGE",pi5_be_fault_regs_v100[16]);
                hex("V129 STAGE GUEST PC",pi5_be_fault_regs_v100[17]);
                hex("V129 STAGE WRITER VA",pi5_be_fault_regs_v100[18]);
                hex("V129 STAGE BLOCK",pi5_be_fault_regs_v100[19]);
                hex("V129 NATIVE SPSR",pi5_be_fault_regs_v100[20]);
            }
            /* v123: show fault-time alias evidence BEFORE fatal exit.
             * BE captured this window before changing SCTLR/translation;
             * do not infer I-side contents from D-side snapshots. */
            if(be32wire(be_result+3048u)==0x51a5u &&
               be64wire(be_result+3000u)==gpr_elr) {
                hex("V129 RX M4",__builtin_bswap32(be32wire(be_result+3012u)));
                hex("V129 RX AT",__builtin_bswap32(be32wire(be_result+3016u)));
                hex("V129 RW AT",__builtin_bswap32(be32wire(be_result+3036u)));
                hex("V129 RW P4",__builtin_bswap32(be32wire(be_result+3040u)));
                hex("V129 RX PAR",be64wire(be_result+3056u));
                hex("V129 RW PAR",be64wire(be_result+3064u));
                for(unsigned i=0;i<5u;i++) {
                    const uint32_t rx=__builtin_bswap32(
                        be32wire(be_result+3008u+i*4u));
                    const uint32_t rw=__builtin_bswap32(
                        be32wire(be_result+3028u+i*4u));
                    log_pair("FAULT RX WORD",((uint64_t)i<<32)|rx);
                    log_pair("FAULT RW WORD",((uint64_t)i<<32)|rw);
                }
            } else say("V129 PREHELPER SNAPSHOT UNAVAILABLE/MISMATCHED");
            /* Raw original v65 one-word independent samples. */
            hex("V129 V65 RX",__builtin_bswap32(be32wire(be_result+2656u)));
            hex("V129 V65 RW",__builtin_bswap32(be32wire(be_result+2660u)));
            /* In AArch64 ESR_EL1 high 32 bits should be zero. The
             * validation was of the carrier *magic*, not this field. */
            hex("V129 ESR UPPER32",(gpr_esr>>32));
            say("STOP: DIAGNOSTIC CAPTURE COMPLETE (NO GUEST PC PATCH)");
            fail("FAIL PI5 V129 - SEE ESR/FAR/ELR ABOVE");
            const uint64_t sig99=be64wire(be_result+2992u);
            const uint64_t esr99=be64wire(be_result+2944u);
            const uint64_t far99=be64wire(be_result+2952u);
            const uint64_t elr99=be64wire(be_result+2960u);
            const int good99=(sig99==UINT64_C(0xC1A099A5) &&
                 (esr99>>32u)==0u &&
                 (esr99 ^ be64wire(be_result+2968u))==UINT64_MAX &&
                 (far99 ^ be64wire(be_result+2976u))==UINT64_MAX &&
                 (elr99 ^ be64wire(be_result+2984u))==UINT64_MAX);
            hex("V129 FAULT REPORT VALID",good99?1u:0u);
            hex("V129 RAW ESR",good99?esr99:0u);
            hex("V129 RAW FAR",good99?far99:0u);
            hex("V129 RAW ELR",good99?elr99:0u);
            hex("V129 RAW ESR EC",good99?((esr99>>26u)&63u):0u);
            hex("V129 RAW ESR WNR",good99?((esr99>>6u)&1u):0u);
            pi5_print_extended_fault(be_result);
            pi5_print_resident_fault_v76(be_result);
            /* Keep memory split visible even on a cropped fault photo.
             * Do not imply that the memory allocation caused this fault. */
            hex("V129 FAST RAM MiB",(uint64_t)(pi5_fast_ram_bytes_v81>>20));
            hex("V129 VIDEO RAM MiB",(uint64_t)(pi5_video_bytes_v82>>20));
            hex("V129 VIDEO RAM PHYS",pi5_video_phys_v82);
            /* v99: independently captured BE EL1 fault values.
             * The earlier v98 report displayed impossible high ESR bits.
             * Never label corrupted values as a genuine CPU syndrome. */
            const uint64_t se=be64wire(be_result+2944u);
            const uint64_t sf=be64wire(be_result+2952u);
            const uint64_t sl=be64wire(be_result+2960u);
            const uint64_t sig=be64wire(be_result+2992u);
            const int valid=(sig==UINT64_C(0xC1A099A5) &&
                (se>>32u)==0u &&
                (se ^ be64wire(be_result+2968u))==UINT64_MAX &&
                (sf ^ be64wire(be_result+2976u))==UINT64_MAX &&
                (sl ^ be64wire(be_result+2984u))==UINT64_MAX);
            hex("V129 SNAPSHOT VALID",valid?1u:0u);
            hex("V129 SNAPSHOT MAGIC",sig);
            if(valid) {
                hex("V129 TRUE FAULT ESR",se);
                hex("V129 TRUE FAULT FAR",sf);
                hex("V129 TRUE NATIVE ELR",sl);
                hex("V129 ESR WNR",(se>>6u)&1u);
                hex("V129 ESR DFSC",se&63u);
            } else {
                say("V129 INVALID FAULT REPORT - DO NOT TRUST BELOW");
            }
            hex("V129 FAULT ESR",be64wire(be_result+144u));
            hex("V129 FAULT FAR",be64wire(be_result+136u));
            hex("V129 NATIVE ELR",be64wire(be_result+128u));
            hex("V129 GUEST 68K PC",be64wire(be_result+320u));
            /* The v85 photograph reported FAR=$DC003F but
             * "ARM RX A64=0" because translated code backing
             * snapshot was unavailable. In contrast the BE abort
             * handler's pi5_bus_last_attempt_v61 captures the
             * actual native A64 instruction at ELR, even when the
             * missing-bus decoder rejects it. Display that here. */
            hex("V129 OPEN BUS HITS",be64wire(be_result+872u));
            hex("V129 FAULTING A64",be64wire(be_result+912u));
            hex("V129 LAST ACCEPT A64",be64wire(be_result+888u));
            fail("FAIL: PI5 V129 RESIDENT JIT ABORT - A64 ABOVE");
        }
        /* v70: compact evidence FIRST, fits wholly on 720p photo.
         * Hardware trace remains in BE report; older v67 verbose
         * fields are intentionally omitted from HDMI here. */
        /* Pi5 native 68K BSR/JSR call frame forensic screen. */
        /* V103: normal non-exception BE->LE returns were obscured by
         * old v75 BSR prints. Always show native dispatch and stub cause
         * FIRST on a cleaned, non-scrolling failure display. */
        pi5_hdmi_fault_mode_v118();
        say("PI5 V1.29 NATIVE CPU RETURN - EXACT EXIT REASON");
        hex("V129 BE RETURN",(uint64_t)(unsigned)continuous);
        hex("V129 BE LIVE ERR",(uint64_t)be_result[89]);
        hex("V129 JIT EXIT",(uint64_t)be_result[86]);
        /* v128: FIRST SCREEN - exact stopped ROM frame, 68k return,
         * and original AGA pointer sprite palette. The older LE
         * code never displayed 2016..2040 before its noreturn fail(),
         * hiding whether EXIT=6 was a false stack-alignment check. */
        if(be_result[86]==6u) {
            hex("V129 FRAME STAGE",be64wire(be_result+2016u));
            hex("V129 FRAME EXPECT SP",be64wire(be_result+2024u));
            hex("V129 FRAME ACTUAL SP",be64wire(be_result+2032u));
            hex("V129 FRAME RET WORD",be64wire(be_result+2040u));
            hex("V129 BSR CALL SP",be64wire(be_result+3056u));
            hex("V129 BSR CALL CNT",be64wire(be_result+3064u));
        }
        hex("V129 POINTER COLOR17",be64wire(be_result+1784u));
        hex("V129 POINTER COLOR18",be64wire(be_result+1792u));
        hex("V129 POINTER COLOR19",be64wire(be_result+1800u));
        hex("V129 SPRITE CON3/CON4",be64wire(be_result+1808u));
        hex("V129 LAST STUB ID",be64wire(be_result+936u));
        hex("V129 STUB CALLS",be64wire(be_result+928u));
        hex("V129 STUB CALLER",be64wire(be_result+944u));
        hex("V129 JIT PUBLISH ERR",be64wire(be_result+952u));
        hex("V129 GUEST PC",be32wire(be_result+92u));
        hex("V129 INSTRUCTION COUNT",be32wire(be_result+96u));
        hex("V129 AGA FRAMES",be32wire(be_result+112u));
        hex("V129 BAD RX TARGET",be64wire(be_result+1760u));
        hex("V129 BAD RX GUEST PC",be64wire(be_result+1768u));
        hex("V129 BAD RX SITE",be64wire(be_result+1776u));
        hex("V129 JIT LAST PC",be64wire(be_result+1872u));
        hex("V129 DISPATCH COUNT",be64wire(be_result+1888u));
        hex("V129 STOP COUNT",(uint64_t)be_result[87]);
        fail("FAIL PI5 V129 - CPU RETURN, SEE CODES ABOVE");
        hex("V129 VALID BSR FRAMES",be64wire(be_result+2384u));
        hex("V129 VALID JSR FRAMES",be64wire(be_result+2392u));
        hex("V75 BAD FRAME STAGE",be64wire(be_result+2016u));
        hex("V75 EXPECTED RETURN SP",be64wire(be_result+2024u));
        hex("V75 ACTUAL GUEST SP",be64wire(be_result+2032u));
        hex("V129 ACTUAL RET WORD",be64wire(be_result+2040u));
        hex("V75 BSR CALL SP",be64wire(be_result+3056u));
        hex("V75 BSR CALL COUNT",be64wire(be_result+3064u));
        hex("V75 BSR F81A6C HITS",be64wire(be_result+2440u));
        hex("V75 BSR BEFORE SP",be64wire(be_result+2448u));
        hex("V75 BSR BEFORE TOP",be64wire(be_result+2456u));
        hex("V75 BSR RAM400",be64wire(be_result+2464u));
        hex("V75 BSR RAM404",be64wire(be_result+2472u));
        hex("V75 ENTER F81A72 HITS",be64wire(be_result+2480u));
        hex("V75 ENTER SP",be64wire(be_result+2488u));
        hex("V75 ENTER RETURN",be64wire(be_result+2496u));
        hex("V75 ENTER RAM400",be64wire(be_result+2504u));
        hex("V75 ENTER RAM404",be64wire(be_result+2512u));
        hex("V75 POP F81A9C HITS",be64wire(be_result+2520u));
        hex("V75 POP SP",be64wire(be_result+2528u));
        hex("V75 POP TOP",be64wire(be_result+2536u));
        hex("V75 RTS F81A9E HITS",be64wire(be_result+2560u));
        hex("V75 RTS SP",be64wire(be_result+2568u));
        hex("V75 RTS TOP",be64wire(be_result+2576u));
        hex("V75 RTS RAM400",be64wire(be_result+2584u));
        hex("V75 RTS RAM404",be64wire(be_result+2592u));
        hex("V75 PRIOR SP F81A68",be64wire(be_result+2408u));
        hex("V75 GUEST LAST JIT PC",be64wire(be_result+1872u));
        hex("V75 ZERO PC SP",be64wire(be_result+1848u));
        hex("V75 RETURN PATCHES",be64wire(be_result+2800u));
        hex("V75 CPU EXIT",continuous);
        fail("FAIL: NATIVE EMU68 CPU RETURNED UNEXPECTEDLY");
    }
    uint32_t slice=0;
    for(;;) {
        /* Pre-slice breadcrumb. Keep SD writes bounded to once every 8
         * calls; UART logs remain available for full forensic trace. */
        if((slice&7u)==0u) {
            pi5_hdmi_live_hud(slice,be32wire(be_result+92u),
                              be32wire(be_result+96u),
                              be32wire(be_result+112u),0xffffffffu);
            if(sdlog_ok &&
               safe_sd_record(slice,be32wire(be_result+92u),
                              be32wire(be_result+96u),
                              be32wire(be_result+112u),0xffffffffu)!=0)
                sdlog_ok=0;
        }
        int live=pi5_be_gate_call(start,be_result,ROM_PHYSICAL,ROM_BYTES);
        /* POST marker records actual guest progress. */
        if((slice&7u)==0u || live) {
            pi5_hdmi_live_hud(slice,be32wire(be_result+92u),
                              be32wire(be_result+96u),
                              be32wire(be_result+112u),(uint32_t)live);
            log_status(be_result,live,slice);
            if(sdlog_ok &&
               safe_sd_record(slice,be32wire(be_result+92u),
                              be32wire(be_result+96u),
                              be32wire(be_result+112u),(uint32_t)live)!=0)
                sdlog_ok=0;
        }
        /* New completed AGA frames can now be presented directly from the
         * BE chipset's physically shared framebuffer in LE HDMI mode.
         * The framebuffer must contain real bitplane data, not a test
         * pattern. Refresh only when a newly completed frame exists.
         */
        if(!live && be_result[81] && be32wire(be_result+112u)!=0u) {
            static uint32_t presented_frame=UINT32_C(0xffffffff);
            const uint32_t completed=be32wire(be_result+112u);
            if(completed!=presented_frame) {
                const uint32_t fb_phys=be32wire(be_result+36u);
                if(pi5_hdmi_present_aga((const void*)(uintptr_t)fb_phys,fb_phys)==0)
                    presented_frame=completed;
            }
        }
        if(live || be_result[88]!='R') {
            hex("LIVE ERROR", (uint64_t)(unsigned)live);
            hex("LIVE GUEST PC",be32wire(be_result+92u));
            hex("LIVE GUEST INSNS",be32wire(be_result+96u));
            hex("LIVE LAST PC",be32wire(be_result+108u));
            hex("SD LOGGER ERROR",pi5_sdlog_error());
            hex("SD LOG RECORDS",pi5_sdlog_count());
            log_be_diagnostics(be_result,live);
            fail("FAIL: REAL 68K RUNTIME OR CHIPSET MMIO");
        }
        if((slice++&15u)==0u) {
            hex("LIVE GUEST PC",be32wire(be_result+92u));
            hex("LIVE GUEST INSNS",be32wire(be_result+96u));
            hex("AGA FRAMES",be32wire(be_result+112u));
            hex("JIT CACHE RECYCLES",be32wire(be_result+120u));
            hex("NATIVE LOOP EXIT",be_result[86]);
            hex("GUEST STOP COUNT",be_result[87]);
            hex("SD LOG PHASE",pi5_sdlog_phase());
            hex("SD LOG ERROR",pi5_sdlog_error());
        }
    }
}
