/* SPDX-License-Identifier: MIT
 * BCM2712 SDHCI PIO block adapter for the independently host-tested
 * FRFTRACE.BIN FAT32 journal. NOT installed on active Pi5 SD card.
 * No write is issued until the exact partition/file chain is validated.
 * Hardware SDHCI read/write has NOT yet passed a physical Pi5 test.
 */
#include <stdint.h>
#include <stddef.h>
#include "frf_fatlog.h"
#define SDHCI_BASE UINT64_C(0x1000fff000)
#define R16(o) (*(volatile uint16_t*)(uintptr_t)(SDHCI_BASE+(o)))
#define R32(o) (*(volatile uint32_t*)(uintptr_t)(SDHCI_BASE+(o)))
#define R8(o) (*(volatile uint8_t*)(uintptr_t)(SDHCI_BASE+(o)))
#define SET16(o,v) (R16(o)=(uint16_t)(v))
#define SET32(o,v) (R32(o)=(uint32_t)(v))
#define SD_ARG 0x08
#define SD_XFER 0x0c
#define SD_CMD 0x0e
#define SD_RESP0 0x10
#define SD_BUF 0x20
#define SD_PRESENT 0x24
#define SD_HOST 0x28
#define SD_CLOCK 0x2c
#define SD_IRQ 0x30
#define SD_IRQ_ENABLE 0x34
#define SD_IRQ_SIGNAL 0x38
#define SD_CAP 0x40
#define IRQ_CMD 1u
#define IRQ_XFER 2u
#define IRQ_WRITE 16u
#define IRQ_READ 32u
#define IRQ_ERR UINT32_C(0xffff0000)
#define TIMEOUT 180000u

static FrfFatLog journal;
static uint8_t logger_ready;
static uint16_t rca;
static uint8_t high_capacity;
static uint32_t log_error, log_written;
static volatile uint32_t sd_phase;
static void wr32(uint8_t *b,unsigned at,uint32_t v) {
 b[at]=(uint8_t)v;b[at+1]=(uint8_t)(v>>8);
 b[at+2]=(uint8_t)(v>>16);b[at+3]=(uint8_t)(v>>24);
}
static uint16_t rd16(const uint8_t *b,unsigned at){
 return (uint16_t)b[at]|((uint16_t)b[at+1]<<8);
}
static uint32_t rd32(const uint8_t*b,unsigned at){
 return (uint32_t)rd16(b,at)|((uint32_t)rd16(b,at+2)<<16);
}
static int wait_irq(uint32_t want) {
 for(uint32_t t=0;t<TIMEOUT;t++) {
   uint32_t v=R32(SD_IRQ);
   if(v&IRQ_ERR) {log_error=0x100u|(v>>16);SET32(SD_IRQ,v);return -1;}
   if(v&want) {SET32(SD_IRQ,want);return 0;}
 }
 log_error=0x101u;return -1;
}
static int sd_cmd(unsigned cmd,uint32_t arg,unsigned flags,int data,uint32_t *resp) {
 for(uint32_t t=0;t<TIMEOUT;t++) {
   if(!(R32(SD_PRESENT)&(data?3u:1u)))break;
   if(t==TIMEOUT-1u) {log_error=0x102u;return -1;}
 }
 SET32(SD_IRQ,UINT32_C(0xffffffff));
 SET32(SD_ARG,arg);
 SET16(SD_XFER,data?(data==1?0x10u:0x0u):0u);
 SET16(SD_CMD,(uint16_t)(cmd<<8)|flags|(data?0x20u:0));
 if(wait_irq(IRQ_CMD)) return -1;
 if(resp)*resp=R32(SD_RESP0);
 return 0;
}
static int read_sector(uint32_t lba,uint8_t *out) {
 SET16(0x04,512u);SET16(0x06,1u);
 if(sd_cmd(17,high_capacity?lba:lba*512u,0x1a,1,0))return -1;
 if(wait_irq(IRQ_READ))return -1;
 for(unsigned i=0;i<128u;i++){
    uint32_t w=R32(SD_BUF);
    wr32(out,4u*i,w);
 }
 if(wait_irq(IRQ_XFER))return -1;
 return 0;
}
static int write_sector(uint32_t lba,const uint8_t *in) {
 /* Double guard: the pure FAT validator has already proved the
  * preallocated FRFTRACE.BIN data run. Refuse every other LBA. */
 if(!logger_ready || lba<=journal.file_start ||
    lba>=journal.file_start+FRF_LOG_SECTORS ||
    lba<journal.part_start || lba>=journal.part_start+journal.part_size) {
    log_error=0x103u;return -1;
 }
 SET16(0x04,512u);SET16(0x06,1u);
 if(sd_cmd(24,high_capacity?lba:lba*512u,0x1a,2,0))return -1;
 if(wait_irq(IRQ_WRITE))return -1;
 for(unsigned i=0;i<128u;i++)SET32(SD_BUF,rd32(in,4u*i));
 if(wait_irq(IRQ_XFER))return -1;
 return 0;
}
static int init_card(void) {
 /* The Raspberry Pi 5 firmware may leave the SDHCI card clock disabled.
  * Perform a standard SDHCI reset + conservative initialization clock.
  * Do not touch the board's pinmux, regulators, other PCIe devices,
  * ext4 partition, or any controller other than the SD-slot SDHCI.
  */
 sd_phase=1u;
 const uint16_t ver=R16(0xfe);
 if(ver==0u || ver==0xffffu) {log_error=0x104u;return -1;}
 /* Pi5 DT uses cd-gpios; internal SDHCI PRESENT bit16 is not card-detect authority. */
 sd_phase=2u;
 /* Reset command and data state machines, not the board/controller power. */
 R8(0x2fu)=6u;
 unsigned t=TIMEOUT;
 while(t && (R8(0x2fu)&6u)) t--;
 if(!t) {log_error=0x112u;return -1;}
 /* 400 kHz or slower during card discovery. SDHCI v3 divisor:
  * SDCLK = base_clock / (2 * div). When host CAP has no base clock
  * advertised, use div=256 to stay conservative on BCM2712.
  */
 const uint32_t cap=R32(SD_CAP);
 const uint32_t mhz=(cap>>8)&0xffu;
 uint32_t divisor=256u;
 if(mhz>=10u && mhz<=250u) {
     divisor=(mhz*1000000u+799999u)/800000u;
     if(divisor<1u)divisor=1u;
     if(divisor>1023u)divisor=1023u;
 }
 sd_phase=3u;
 SET16(SD_CLOCK,0u);
 const uint16_t select=(uint16_t)(((divisor&255u)<<8)|
                                   (((divisor>>8)&3u)<<6));
 SET16(SD_CLOCK,(uint16_t)(select|1u));
 t=TIMEOUT;
 while(t && !(R16(SD_CLOCK)&2u)) t--;
 if(!t) {log_error=0x113u;return -1;}
 SET16(SD_CLOCK,(uint16_t)(select|5u));
 for(volatile unsigned delay=0;delay<10000u;delay++){}
 sd_phase=4u;
 SET32(SD_IRQ,UINT32_C(0xffffffff));
 SET32(SD_IRQ_ENABLE,UINT32_C(0x017f003f));
 SET32(SD_IRQ_SIGNAL,0u);
 /* Once CMD0 resets card to 1-bit mode, keep host 1-bit too. */
 R8(SD_HOST)&=(uint8_t)~2u;
 if(sd_cmd(0,0,0,0,0))return -1;
 sd_phase=5u;
 uint32_t r7=0;
 if(sd_cmd(8,0x1aau,0x1a,0,&r7) || (r7&0xfffu)!=0x1aau) {
     log_error=0x105u;return -1;
 }
 uint32_t ocr=0;
 int ready=0;
 for(unsigned i=0;i<3000u;i++) {
     if(sd_cmd(55,0,0x1a,0,0))return -1;
     if(sd_cmd(41,0x40300000u,0x02,0,&ocr))return -1;
     if(ocr&0x80000000u){ready=1;break;}
 }
 if(!ready) {log_error=0x106u;return -1;}
 sd_phase=6u;
 high_capacity=(ocr&0x40000000u)!=0u;
 if(sd_cmd(2,0,0x09,0,0))return -1;
 uint32_t response=0;
 if(sd_cmd(3,0,0x1a,0,&response))return -1;
 rca=(uint16_t)(response>>16);
 if(!rca) {log_error=0x107u;return -1;}
 if(sd_cmd(7,(uint32_t)rca<<16,0x1b,0,0))return -1;
 if(!high_capacity && sd_cmd(16,512u,0x1a,0,0))return -1;
 sd_phase=7u;
 return 0;
}


static int journal_read(void *ctx,uint32_t lba,uint8_t data[512]){
    (void)ctx;
    return read_sector(lba,data);
}
static int journal_write(void *ctx,uint32_t lba,const uint8_t data[512]){
    (void)ctx;
    return write_sector(lba,data);
}
/* Match the previous hardware-tested Pi5 development layout ONLY.
 * FAT32 boot partition start 63, volume ID FEE6-7C20.
 * Duplicate serial cards with a different start are rejected by parser.
 * The preallocated file must also carry a matching allocation signature.
 */
#define DEV_BOOT_LBA UINT32_C(63)
#define DEV_FAT_SERIAL UINT32_C(0xFEE67C20)
int pi5_sdlog_init(void) {
    logger_ready=0;
    log_error=0;
    sd_phase=0u;
    if(init_card())return -1;
    sd_phase=8u;
    int rc=frf_fatlog_open(&journal,0,journal_read,journal_write,
                           DEV_FAT_SERIAL,DEV_BOOT_LBA);
    if(rc!=FRF_LOG_OK){
        log_error=UINT32_C(0x200)|(uint32_t)rc;
        return -1;
    }
    logger_ready=1;
    sd_phase=11u;
    return 0;
}
int pi5_sdlog_record_detail(uint32_t build,uint32_t event,
                            uint32_t pc,uint32_t insns,uint32_t a7,
                            uint32_t isp,uint32_t slice,uint32_t flags) {
    if(!logger_ready)return -1;
    int rc=frf_fatlog_record(&journal,build,event,pc,insns,
                             a7,isp,slice,flags);
    if(rc!=FRF_LOG_OK){
        log_error=UINT32_C(0x300)|(uint32_t)rc;
        logger_ready=0;
        return -1;
    }
    log_written++;
    return 0;
}
/* Backwards-compatible legacy five-field caller; new call sites should
 * use pi5_sdlog_record_detail() to capture A7/ISP.
 */
int pi5_sdlog_record(uint32_t slice,uint32_t pc,uint32_t insns,
                     uint32_t frames,uint32_t error) {
    return pi5_sdlog_record_detail(0x61,error,pc,insns,0,0,slice,frames);
}
/* The LE exception-guard ABI carries only x0..x4. A fixed-size pending
 * record transfers all eight parameters without changing the guard.
 * The record is prepared while safe, then committed under the guarded
 * SDHCI invocation only after FAT allocation validation.
 */
static volatile uint32_t pending_detail[8];
void pi5_sdlog_prepare_detail(uint32_t build,uint32_t event,
                              uint32_t pc,uint32_t insns,uint32_t a7,
                              uint32_t isp,uint32_t slice,uint32_t flags) {
    pending_detail[0]=build;pending_detail[1]=event;
    pending_detail[2]=pc;pending_detail[3]=insns;
    pending_detail[4]=a7;pending_detail[5]=isp;
    pending_detail[6]=slice;pending_detail[7]=flags;
    __asm__ volatile("":::"memory");
}
int pi5_sdlog_record_pending(void) {
    return pi5_sdlog_record_detail(
       pending_detail[0],pending_detail[1],pending_detail[2],
       pending_detail[3],pending_detail[4],pending_detail[5],
       pending_detail[6],pending_detail[7]);
}
uint32_t pi5_sdlog_count(void){return log_written;}
uint32_t pi5_sdlog_error(void){return log_error;}
uint32_t pi5_sdlog_phase(void){return sd_phase;}
uint32_t pi5_sdlog_host_version(void){return (uint32_t)R16(0xfe);}
uint32_t pi5_sdlog_clock(void){return (uint32_t)R16(SD_CLOCK);}
uint32_t pi5_sdlog_present(void){return R32(SD_PRESENT);}
uint32_t pi5_sdlog_irq(void){return R32(SD_IRQ);}
