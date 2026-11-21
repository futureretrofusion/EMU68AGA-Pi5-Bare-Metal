/* FRF Pi5 BCM2712 SDHCI experimental FAT32 bounded logger.
 * All storage writes are constrained to validated clusters belonging to
 * EMU68LOG.TXT on the known-volume FAT32 BOOT partition.
 * Any failed register, media, directory or FAT check DISABLES writes.
 * No sector 0, BPB, FAT, directory or ext4 writes.
 */
#include <stdint.h>
#include <stddef.h>
#define SDHCI_BASE UINT64_C(0x107cfff000)
#define SD_MAGIC UINT32_C(0x54c587df)
#define R16(o) (*(volatile uint16_t*)(uintptr_t)(SDHCI_BASE+(o)))
#define R32(o) (*(volatile uint32_t*)(uintptr_t)(SDHCI_BASE+(o)))
#define R8(o)  (*(volatile uint8_t*)(uintptr_t)(SDHCI_BASE+(o)))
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
#define TIMEOUT 180000u /* bounded wait during SD bring-up */

static uint16_t rca;
static uint8_t high_capacity;
static uint8_t logger_ready;
static uint32_t part_lba, part_sectors, data_lba, fat_lba, fat_size, root_cluster;
static uint32_t sectors_cluster, log_first_cluster, log_sectors, log_next_sector;
static uint32_t log_written, log_error;
static uint8_t block[512] __attribute__((aligned(64)));
static const uint8_t log_name[11]={'E','M','U','6','8','L','O','G','T','X','T'};
static uint16_t rd16(const uint8_t *b,unsigned at) {
 return (uint16_t)b[at]|((uint16_t)b[at+1]<<8);
}
static uint32_t rd32(const uint8_t *b,unsigned at) {
 return (uint32_t)rd16(b,at)|((uint32_t)rd16(b,at+2)<<16);
}
static void wr32(uint8_t *b,unsigned at,uint32_t v) {
 b[at]=(uint8_t)v;b[at+1]=(uint8_t)(v>>8);
 b[at+2]=(uint8_t)(v>>16);b[at+3]=(uint8_t)(v>>24);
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
 if(!logger_ready || lba<part_lba || lba>=part_lba+part_sectors) {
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
 /* Boot firmware configured pinmux and power. Do not toggle regulators.
  * The SDHCI card clock must be operating to enumerate the card.
  * If the current firmware configuration is not usable, fail closed. */
 if((R16(0xfe)&0xffu)==0u || (R16(SD_CLOCK)&4u)==0u) {
     log_error=0x104u;return -1;
 }
 SET32(SD_IRQ_ENABLE,UINT32_C(0xffffffff));
 SET32(SD_IRQ_SIGNAL,0);
 R8(SD_HOST)&=(uint8_t)~2u; /* 1-bit bus */
 if(sd_cmd(0,0,0,0,0))return -1;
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
 high_capacity=(ocr&0x40000000u)!=0u;
 if(sd_cmd(2,0,0x09,0,0))return -1;
 uint32_t response=0;
 if(sd_cmd(3,0,0x1a,0,&response))return -1;
 rca=(uint16_t)(response>>16);
 if(!rca) {log_error=0x107u;return -1;}
 if(sd_cmd(7,(uint32_t)rca<<16,0x1b,0,0))return -1;
 if(!high_capacity && sd_cmd(16,512u,0x1a,0,0))return -1;
 return 0;
}
static uint32_t cluster_lba(uint32_t cluster) {
 return data_lba+(cluster-2u)*sectors_cluster;
}
static uint32_t fat_next(uint32_t cluster) {
 uint32_t sec=fat_lba+(cluster>>7);
 if(read_sector(sec,block))return 0;
 return rd32(block,(cluster&127u)*4u)&0x0fffffffu;
}
static int prepare_log(void) {
 if(init_card())return -1;
 if(read_sector(0,block) || block[510]!=0x55 || block[511]!=0xaa) {
     log_error=0x108u;return -1;
 }
 /* Exactly one expected MBR FAT partition. Reject unknown layouts. */
 part_lba=rd32(block,454);
 uint32_t count=rd32(block,458);
 uint8_t type=block[450];
 if((type!=0x0cu && type!=0x0bu) || count!=262144u ||
    part_lba!=2048u) {log_error=0x109u;return -1;}
 part_sectors=count;
 if(read_sector(part_lba,block) ||
    block[510]!=0x55 || block[511]!=0xaa ||
    rd16(block,11)!=512u || rd16(block,17)!=0u ||
    rd32(block,67)!=SD_MAGIC) {log_error=0x10au;return -1;}
 sectors_cluster=block[13];
 uint32_t reserved=rd16(block,14),nfats=block[16];
 fat_size=rd32(block,36);root_cluster=rd32(block,44);
 if(!sectors_cluster || (sectors_cluster&(sectors_cluster-1u)) ||
    sectors_cluster>128u || !reserved || nfats!=2u ||
    !fat_size || root_cluster<2u) {log_error=0x10bu;return -1;}
 fat_lba=part_lba+reserved;
 data_lba=fat_lba+nfats*fat_size;
 if(data_lba>=part_lba+count) {log_error=0x10cu;return -1;}
 uint32_t c=root_cluster;
 for(unsigned n=0;n<64u;n++) {
   if(c<2u || c>=0x0ffffff8u)break;
   for(unsigned s=0;s<sectors_cluster;s++) {
     if(read_sector(cluster_lba(c)+s,block))return -1;
     for(unsigned off=0;off<512u;off+=32u) {
       if(block[off]==0x00u)break;
       if(block[off]==0xe5u || block[off+11]==0x0fu)continue;
       unsigned k=0;
       for(;k<11u && block[off+k]==log_name[k];k++){}
       if(k==11u && (block[off+11]&0x10u)==0u) {
         log_first_cluster=((uint32_t)rd16(block,off+20)<<16)|rd16(block,off+26);
         log_sectors=rd32(block,off+28)/512u;
         if(log_first_cluster<2u || log_sectors!=2048u ||
            cluster_lba(log_first_cluster)+log_sectors>part_lba+part_sectors) {
              log_error=0x10du;return -1;
         }
         /* The log file must be contiguous. Fail rather than writing
          * into any other FAT allocation when clusters are fragmented. */
         uint32_t cl=log_first_cluster;
         uint32_t needed=(log_sectors+sectors_cluster-1u)/sectors_cluster;
         for(uint32_t j=1;j<needed;j++){
             uint32_t next=fat_next(cl);
             if(next!=cl+1u){log_error=0x10eu;return -1;}
             cl=next;
         }
         /* First sector contains preallocation signature; never write it. */
         if(read_sector(cluster_lba(log_first_cluster),block))return -1;
         const char *magic="FRF EMU68 PI5 PERSISTENT LOG SLOT";
         for(unsigned j=0;magic[j];j++)
             if(block[j]!=(uint8_t)magic[j]){log_error=0x10fu;return -1;}
         log_next_sector=1u;
         logger_ready=1u;
         return 0;
       }
     }
   }
   c=fat_next(c);
 }
 log_error=0x110u;return -1;
}
static void ascii_hex(char *p,uint32_t v) {
 static const char chars[]="0123456789ABCDEF";
 for(unsigned i=0;i<8;i++) p[i]=chars[(v>>(28-4*i))&15u];
}
int pi5_sdlog_init(void) {
 logger_ready=0;
 return prepare_log();
}
uint32_t pi5_sdlog_error(void){return log_error;}
uint32_t pi5_sdlog_count(void){return log_written;}
int pi5_sdlog_record(uint32_t slice,uint32_t pc,uint32_t insns,
                     uint32_t frames,uint32_t error) {
 if(!logger_ready)return -1;
 if(log_next_sector>=log_sectors)log_next_sector=1u;
 for(unsigned i=0;i<512u;i++)block[i]=' ';
 const char *fields[5]={"SLICE=","PC=","INSNS=","FRAMES=","ERROR="};
 uint32_t values[5]={slice,pc,insns,frames,error};
 unsigned n=0;
 const char *prefix="FRFLOG22 ";
 for(unsigned j=0;prefix[j];j++)block[n++]=(uint8_t)prefix[j];
 for(unsigned x=0;x<5;x++) {
    for(unsigned j=0;fields[x][j];j++)block[n++]=(uint8_t)fields[x][j];
    ascii_hex((char*)block+n,values[x]);n+=8;
    block[n++]=' ';
 }
 block[n++]='\r';block[n++]='\n';
 uint32_t target=cluster_lba(log_first_cluster)+log_next_sector;
 if(write_sector(target,block)) {logger_ready=0;return -1;}
 log_written++;log_next_sector++;
 return 0;
}

/* Diagnostic register snapshot: safe, read-only SDHCI register accesses. */
uint32_t pi5_sdlog_host_version(void){return (uint32_t)R16(0xfe);}
uint32_t pi5_sdlog_clock(void){return (uint32_t)R16(SD_CLOCK);}
uint32_t pi5_sdlog_present(void){return R32(SD_PRESENT);}
uint32_t pi5_sdlog_irq(void){return R32(SD_IRQ);}
