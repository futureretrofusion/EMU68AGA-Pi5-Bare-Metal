/* SPDX-License-Identifier: MIT */
#include "frf_fatlog.h"
#define FAT32_LO 0x0bu
#define FAT32_LBA 0x0cu
#define FRF_MAGIC "FRF EMU68 SD LOG V1"
#define FRF_REC "FRFLOG1 "
static const uint8_t filename[11]={'F','R','F','T','R','A','C','E','B','I','N'};
static uint16_t rd16(const uint8_t *p,unsigned n){return (uint16_t)p[n]|((uint16_t)p[n+1]<<8);}
static uint32_t rd32(const uint8_t *p,unsigned n){return (uint32_t)rd16(p,n)|((uint32_t)rd16(p,n+2)<<16);}
static void wr32(uint8_t *p,unsigned n,uint32_t v){
    p[n]=(uint8_t)v;p[n+1]=(uint8_t)(v>>8);
    p[n+2]=(uint8_t)(v>>16);p[n+3]=(uint8_t)(v>>24);
}
static int equal(const uint8_t *a,const uint8_t *b,unsigned n){
    for(unsigned i=0;i<n;i++)if(a[i]!=b[i])return 0;
    return 1;
}
static void zero(void *p,size_t n){
    uint8_t *b=p;for(size_t i=0;i<n;i++)b[i]=0;
}
uint32_t frf_fatlog_crc(const uint8_t *data,size_t n) {
    uint32_t crc=0xffffffffu;
    for(size_t i=0;i<n;i++){
        crc^=data[i];
        for(unsigned j=0;j<8;j++)crc=(crc>>1)^((crc&1)?0xedb88320u:0u);
    }
    return ~crc;
}
static int read_block(FrfFatLog *l,uint32_t sec,uint8_t buf[512]){
    if(l->read(l->device,sec,buf)!=0){l->last_error=FRF_LOG_IO;return -1;}
    return 0;
}
static int in_partition(const FrfFatLog*l,uint32_t abs) {
    return abs>=l->part_start && abs-l->part_start<l->part_size;
}
static int next_cluster(FrfFatLog *l,uint32_t fat0,uint32_t fatsz,uint32_t cl,uint32_t *next){
    if(cl<2 || cl>=0x0ffffff0u)return -1;
    uint64_t rel=((uint64_t)cl*4u)/512u;
    if(rel>=fatsz)return -1;
    uint64_t addr=(uint64_t)fat0+rel;
    if(addr>UINT32_MAX || !in_partition(l,(uint32_t)addr))return -1;
    if(read_block(l,(uint32_t)addr,l->scratch))return -1;
    *next=rd32(l->scratch,(cl&127u)*4u)&0x0fffffffu;
    /* Mirrored FATs must agree before ANY direct file sector write. */
    addr+=(uint64_t)fatsz;
    if(addr>UINT32_MAX || !in_partition(l,(uint32_t)addr))return -1;
    if(read_block(l,(uint32_t)addr,l->scratch))return -1;
    if((rd32(l->scratch,(cl&127u)*4u)&0x0fffffffu)!=*next)return -1;
    return 0;
}
static int log_record_valid(const uint8_t *b,uint32_t *seq){
    static const uint8_t key[]="FRFLOG1 ";
    if(!equal(b,key,8))return 0;
    if(rd32(b,508)!=frf_fatlog_crc(b,508))return 0;
    *seq=rd32(b,480);
    return *seq!=0u && *seq!=0xffffffffu;
}
int frf_fatlog_open(FrfFatLog *l,void *dev,frf_read_fn rd,frf_write_fn wr,
                    uint32_t expected_serial,uint32_t expected_start){
    if(!l)return FRF_LOG_SAFETY;
    zero(l,sizeof(*l));
    if(!rd || !wr || !expected_serial || !expected_start){
        l->last_error=FRF_LOG_SAFETY;return l->last_error;
    }
    l->read=rd;l->write=wr;l->device=dev;
    if(read_block(l,0,l->scratch))return l->last_error;
    if(l->scratch[510]!=0x55 || l->scratch[511]!=0xaa){
        l->last_error=FRF_LOG_NO_MBR;return l->last_error;
    }
    uint8_t type=l->scratch[450];
    uint32_t begin=rd32(l->scratch,454), count=rd32(l->scratch,458);
    if((type!=FAT32_LO && type!=FAT32_LBA)||
       begin!=expected_start || count<FRF_LOG_SECTORS+128u ||
       begin>UINT32_MAX-count){
        l->last_error=FRF_LOG_SAFETY;return l->last_error;
    }
    l->part_start=begin;l->part_size=count;
    if(read_block(l,begin,l->scratch))return l->last_error;
    const uint8_t *v=l->scratch;
    if(v[510]!=0x55 ||v[511]!=0xaa||rd16(v,11)!=512 ||
       rd16(v,17)!=0 || rd16(v,22)!=0 ||
       rd32(v,67)!=expected_serial) {
        l->last_error=FRF_LOG_NO_FAT32;return l->last_error;
    }
    uint32_t bpb_count=rd32(v,32),reserved=rd16(v,14);
    uint32_t nfat=v[16],fat_size=rd32(v,36),root=rd32(v,44);
    uint32_t spc=v[13];
    if(!bpb_count||bpb_count>count||!reserved||nfat!=2 ||
       !fat_size||!spc||spc>128||(spc&(spc-1))||
       root<2||root>=0x0ffffff0u){
        l->last_error=FRF_LOG_NO_FAT32;return l->last_error;
    }
    uint64_t datarel=(uint64_t)reserved+(uint64_t)nfat*fat_size;
    if(datarel>=bpb_count) {
        l->last_error=FRF_LOG_NO_FAT32;return l->last_error;
    }
    uint32_t data0=begin+(uint32_t)datarel,fat0=begin+reserved;
    uint32_t clusters=(bpb_count-(uint32_t)datarel)/spc;
    if(clusters<65525 || clusters>=0x0ffffff0u){
        l->last_error=FRF_LOG_NO_FAT32;return l->last_error;
    }
    if(root>=clusters+2u){
        l->last_error=FRF_LOG_NO_FAT32;return l->last_error;
    }
    uint32_t first=0,file_size=0;
    uint32_t cluster=root;
    for(uint32_t depth=0;depth<clusters && depth<8192u;depth++){
        if(cluster<2||cluster>=clusters+2u)break;
        uint64_t rootlba=(uint64_t)data0+(uint64_t)(cluster-2u)*spc;
        for(uint32_t sec=0;sec<spc;sec++){
            uint64_t abs=rootlba+sec;
            if(abs>UINT32_MAX||!in_partition(l,(uint32_t)abs)){
                l->last_error=FRF_LOG_SAFETY;return l->last_error;
            }
            if(read_block(l,(uint32_t)abs,l->scratch))return l->last_error;
            for(unsigned off=0;off<512u;off+=32u) {
                uint8_t entry=l->scratch[off];
                if(entry==0x00u)goto search_end;
                if(entry==0xe5u || l->scratch[off+11]==0x0fu ||
                   (l->scratch[off+11]&0x08u))continue;
                if(equal(l->scratch+off,filename,11)){
                    if(l->scratch[off+11]&0x10u){
                        l->last_error=FRF_LOG_SAFETY;return l->last_error;
                    }
                    first=((uint32_t)rd16(l->scratch,off+20)<<16)|
                            rd16(l->scratch,off+26);
                    file_size=rd32(l->scratch,off+28);
                    goto search_end;
                }
            }
        }
        uint32_t nxt;
        if(next_cluster(l,fat0,fat_size,cluster,&nxt)) {
            l->last_error=FRF_LOG_NO_FAT32;return l->last_error;
        }
        if(nxt>=0x0ffffff8u)break;
        if(nxt==cluster)break;
        cluster=nxt;
    }
search_end:
    if(!first){
        l->last_error=FRF_LOG_NOT_FOUND;return l->last_error;
    }
    if(file_size!=FRF_LOG_SECTORS*512u||
       first<2||first>=clusters+2u) {
        l->last_error=FRF_LOG_TOO_SMALL;return l->last_error;
    }
    uint32_t required=(FRF_LOG_SECTORS+spc-1u)/spc;
    if(required>clusters||first>clusters+2u-required){
        l->last_error=FRF_LOG_SAFETY;return l->last_error;
    }
    for(uint32_t i=0;i<required;i++){
        uint32_t next;
        if(next_cluster(l,fat0,fat_size,first+i,&next)) {
            if(!l->last_error)l->last_error=FRF_LOG_FRAGMENTED;
            return l->last_error;
        }
        if(i+1u<required){
            if(next!=first+i+1u){
                l->last_error=FRF_LOG_FRAGMENTED;return l->last_error;
            }
        }else if(next<0x0ffffff8u) {
            l->last_error=FRF_LOG_FRAGMENTED;return l->last_error;
        }
    }
    uint64_t lba=(uint64_t)data0+(uint64_t)(first-2u)*spc;
    if(lba>UINT32_MAX || !in_partition(l,(uint32_t)lba)||
       FRF_LOG_SECTORS>l->part_size-((uint32_t)lba-l->part_start)){
        l->last_error=FRF_LOG_SAFETY;return l->last_error;
    }
    l->file_start=(uint32_t)lba;
    if(read_block(l,l->file_start,l->scratch))return l->last_error;
    static const uint8_t magic[]=FRF_MAGIC;
    if(!equal(l->scratch,magic,(unsigned)sizeof(magic)-1u)){
        l->last_error=FRF_LOG_SIGNATURE;return l->last_error;
    }
    /* Scan existing journal on boot. An incomplete/failed sector is
     * ignored, and never trusted to set write boundaries or sequence.
     */
    uint32_t max=0,slot=0;
    for(uint32_t i=1;i<FRF_LOG_SECTORS;i++){
        if(read_block(l,l->file_start+i,l->scratch))return l->last_error;
        uint32_t seq=0;
        if(log_record_valid(l->scratch,&seq) && seq>max){
            max=seq;slot=i;
        }
    }
    if(max==0xfffffffeu){
        l->last_error=FRF_LOG_SAFETY;return l->last_error;
    }
    l->next_seq=max+1u;
    l->next_slot=(max==0u||slot+1u>=FRF_LOG_SECTORS)?1u:slot+1u;
    l->volume_serial=expected_serial;
    l->armed=1u;
    l->last_error=FRF_LOG_OK;
    return FRF_LOG_OK;
}
static size_t append(char *buffer,size_t at,const char *str){
    for(unsigned i=0;str[i];i++){
        if(at>=480u)return at;
        buffer[at++]=str[i];
    }
    return at;
}
static size_t hex(char *buffer,size_t at,uint32_t v){
    static const char d[]="0123456789ABCDEF";
    if(at>472u)return at;
    for(unsigned i=0;i<8;i++)buffer[at++]=d[(v>>(28u-4u*i))&15u];
    return at;
}
int frf_fatlog_record(FrfFatLog*l,uint32_t build,uint32_t code,
                      uint32_t guest_pc,uint32_t insns,
                      uint32_t a7,uint32_t isp,
                      uint32_t slice,uint32_t flags){
    if(!l||!l->armed||!l->write||!l->read)return FRF_LOG_NO_WRITE;
    if(l->next_slot==0 || l->next_slot>=FRF_LOG_SECTORS ||
       !in_partition(l,l->file_start+l->next_slot)){
        l->armed=0;l->last_error=FRF_LOG_SAFETY;return l->last_error;
    }
    zero(l->scratch,512);
    char *b=(char*)l->scratch;
    size_t n=0;
    n=append(b,n,FRF_REC);
#define FIELD(x,v) do {n=append(b,n,x);n=hex(b,n,v);n=append(b,n," ");}while(0)
    FIELD("SEQ=",l->next_seq);FIELD("BUILD=",build);
    FIELD("CODE=",code);FIELD("PC=",guest_pc);FIELD("INSNS=",insns);
    FIELD("A7=",a7);FIELD("ISP=",isp);FIELD("SLICE=",slice);
    FIELD("FLAGS=",flags);
#undef FIELD
    b[n++]='\r';b[n++]='\n';
    wr32(l->scratch,480,l->next_seq);
    wr32(l->scratch,508,frf_fatlog_crc(l->scratch,508));
    uint32_t absolute=l->file_start+l->next_slot;
    if(l->write(l->device,absolute,l->scratch)){
        l->armed=0;l->last_error=FRF_LOG_IO;return l->last_error;
    }
    uint32_t expected=rd32(l->scratch,508);
    uint8_t verify[512];
    if(read_block(l,absolute,verify)||!equal(verify,l->scratch,512) ||
       rd32(verify,508)!=expected){
        l->armed=0;l->last_error=FRF_LOG_BAD_RECORD;return l->last_error;
    }
    l->written++;
    l->next_seq++;
    l->next_slot=(l->next_slot+1u==FRF_LOG_SECTORS)?1u:l->next_slot+1u;
    return FRF_LOG_OK;
}
