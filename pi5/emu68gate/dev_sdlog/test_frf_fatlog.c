/* SPDX-License-Identifier: MIT
 * Host integration test for FRF Pi5 FAT32 preallocated sector journal.
 * Runs on a temporary artificial MBR+FAT32 disk image, not on SD hardware.
 */
#define _GNU_SOURCE
#include "frf_fatlog.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>

typedef struct {int fd;uint32_t starts,writes,reads,rejects;int fail_writes;} Dev;
static int reader(void *ctx,uint32_t lba,uint8_t out[512]) {
    Dev*d=(Dev*)ctx;
    d->reads++;
    return pread(d->fd,out,512,(off_t)lba*512u)==512 ? 0 : -1;
}
static int writer(void *ctx,uint32_t lba,const uint8_t in[512]) {
    Dev*d=(Dev*)ctx;
    if(d->fail_writes)return -1;
    if(lba<d->starts){d->rejects++;return -1;}
    d->writes++;
    return pwrite(d->fd,in,512,(off_t)lba*512u)==512 ? 0 : -1;
}
static uint32_t read32(const uint8_t*b,unsigned n) {
    return (uint32_t)b[n]|((uint32_t)b[n+1]<<8)|
           ((uint32_t)b[n+2]<<16)|((uint32_t)b[n+3]<<24);
}
#define TEST(c,msg) do{if(!(c)){fprintf(stderr,"FAIL %s:%d %s\n",__FILE__,__LINE__,msg);return 1;}}while(0)
int main(int argc,char**argv){
    TEST(argc==2,"usage: test_fatlog <temp_disk_image>");
    Dev d={0};
    d.fd=open(argv[1],O_RDWR);
    TEST(d.fd>=0,"open temporary image");
    uint8_t s[512];
    TEST(reader(&d,0,s)==0,"MBR read");
    uint32_t part=read32(s,454);
    TEST(part>=1,"MBR start");
    TEST(reader(&d,part,s)==0,"VBR read");
    uint32_t serial=read32(s,67);
    TEST(serial!=0,"VBR serial");
    FrfFatLog l;
    TEST(frf_fatlog_open(&l,&d,reader,writer,serial,part)==FRF_LOG_OK,"valid FAT32 contiguous log");
    d.starts=l.file_start+1u;
    fprintf(stdout,"PASS: FAT32 validated start=%u, file=%u, next=%u\n",part,l.file_start,l.next_slot);
    TEST(l.file_start>part && l.file_start+FRF_LOG_SECTORS<part+l.part_size,"data bounds");
    TEST(l.next_slot==1 && l.next_seq==1,"fresh log");
    TEST(d.writes==0,"open is read-only");
    TEST(frf_fatlog_record(&l,0x61,0x62,0x00f8041c,442378,0x400,0x3fc,108,3)==FRF_LOG_OK,"record first");
    TEST(l.written==1 && d.writes==1,"one sector one write");
    TEST(reader(&d,l.file_start+1u,s)==0,"read first sector");
    TEST(memcmp(s,"FRFLOG1 ",8)==0,"human-readable log");
    TEST(strstr((char*)s,"PC=00F8041C")!=NULL,"PC logged");
    TEST(strstr((char*)s,"A7=00000400")!=NULL,"A7 logged");
    TEST(strstr((char*)s,"ISP=000003FC")!=NULL,"ISP logged");
    TEST(read32(s,508)==frf_fatlog_crc(s,508),"CRC recorded");
    TEST(frf_fatlog_record(&l,0x61,0x40,0x00f803b0,442240,0x3fc,0x400,107,0)==FRF_LOG_OK,"record second");
    TEST(l.written==2 && l.next_slot==3,"second sector");
    TEST(fsync(d.fd)==0,"disk flush");
    FrfFatLog reopened;
    TEST(frf_fatlog_open(&reopened,&d,reader,writer,serial,part)==FRF_LOG_OK,"restart scan");
    TEST(reopened.next_seq==3 && reopened.next_slot==3,"reboot sequence preserved");
    TEST(frf_fatlog_record(&reopened,0x61,0x63,0x00f803ee,442245,0x3fc,0x400,107,0)==FRF_LOG_OK,"post restart write");
    FrfFatLog denied;
    uint32_t old_writes=d.writes;
    TEST(frf_fatlog_open(&denied,&d,reader,writer,serial^0x100u,part)!=FRF_LOG_OK,"wrong volume serial rejected");
    TEST(frf_fatlog_open(&denied,&d,reader,writer,serial,part+1)!=FRF_LOG_OK,"wrong partition start rejected");
    TEST(d.writes==old_writes,"bad-identity open never writes");
    TEST(reader(&d,part,s)==0,"read VBR for metadata corruption test");
    uint8_t orig=s[67];
    s[67]^=0x10u;
    TEST(pwrite(d.fd,s,512,(off_t)part*512u)==512,"mutate temp VBR");
    TEST(frf_fatlog_open(&denied,&d,reader,writer,serial,part)!=FRF_LOG_OK,"corrupted volume rejected");
    s[67]=orig;
    TEST(pwrite(d.fd,s,512,(off_t)part*512u)==512,"restore temp VBR");
    /* Corrupt only the preallocated signature in the *mock disk* */
    uint8_t marker[512];
    TEST(reader(&d,l.file_start,marker)==0,"signature read");
    marker[0]^=1u;
    TEST(pwrite(d.fd,marker,512,(off_t)l.file_start*512u)==512,"corrupt signature");
    TEST(frf_fatlog_open(&denied,&d,reader,writer,serial,part)==FRF_LOG_SIGNATURE,"bad signature rejected");
    marker[0]^=1u;
    TEST(pwrite(d.fd,marker,512,(off_t)l.file_start*512u)==512,"restore signature");
    TEST(frf_fatlog_open(&denied,&d,reader,writer,serial,part)==FRF_LOG_OK,"recovery after signature restored");
    d.fail_writes=1;
    TEST(frf_fatlog_record(&denied,0x61,9,0,0,0,0,0,0)==FRF_LOG_IO,"failed physical write caught");
    TEST(denied.armed==0,"write failure disarms logger");
    TEST(d.rejects==0,"no writes escaped data extent");
    /* Real FAT chain fault injection: corrupt the first FAT only, then
     * corrupt both copies identically to a fragmented next-cluster.
     * Neither case can ever enable a write.
     */
    TEST(reader(&d,part,s)==0,"VBR before FAT tests");
    uint32_t rsv=(uint32_t)s[14]|((uint32_t)s[15]<<8);
    uint32_t fatsz=read32(s,36);
    uint32_t spc=s[13];
    uint32_t datalba=part+rsv+2u*fatsz;
    TEST(l.file_start>=datalba && (l.file_start-datalba)%spc==0,
         "proven FAT log allocation has valid cluster alignment");
    uint32_t filecl=2u+(l.file_start-datalba)/spc;
    TEST(filecl>=2u,"FAT log cluster derived from validated file start");
    uint32_t fatsec=part+rsv+filecl/128u,offset=(filecl&127u)*4u;
    uint8_t fat_orig[512],fatmut[512];
    TEST(reader(&d,fatsec,fat_orig)==0,"FAT read");
    memcpy(fatmut,fat_orig,512);
    uint32_t true_next=read32(fatmut,offset);
    uint32_t bad_next=(filecl+2u)&0x0fffffffu;
    TEST(bad_next!=true_next,"corruption changes chain");
    fatmut[offset]=(uint8_t)bad_next;
    fatmut[offset+1]=(uint8_t)(bad_next>>8);
    fatmut[offset+2]=(uint8_t)(bad_next>>16);
    fatmut[offset+3]=(uint8_t)(bad_next>>24);
    TEST(pwrite(d.fd,fatmut,512,(off_t)fatsec*512u)==512,"first FAT corrupted (mock)");
    uint32_t before=d.writes;
    TEST(frf_fatlog_open(&denied,&d,reader,writer,serial,part)!=FRF_LOG_OK,
         "mirrored FAT disagreement rejected");
    TEST(d.writes==before,"mirrored FAT disagreement no writes");
    TEST(pwrite(d.fd,fatmut,512,(off_t)(fatsec+fatsz)*512u)==512,"second FAT corrupted (mock)");
    TEST(frf_fatlog_open(&denied,&d,reader,writer,serial,part)==FRF_LOG_FRAGMENTED,
         "identical fragmentation in both FATs rejected");
    TEST(d.writes==before,"fragmented FAT no writes");
    TEST(pwrite(d.fd,fat_orig,512,(off_t)fatsec*512u)==512,"restore FAT1");
    TEST(pwrite(d.fd,fat_orig,512,(off_t)(fatsec+fatsz)*512u)==512,"restore FAT2");
    TEST(frf_fatlog_open(&denied,&d,reader,writer,serial,part)==FRF_LOG_OK,
         "both FATs restored");
    TEST(fsync(d.fd)==0,"sync image");
    close(d.fd);
    printf("PASS: persistent, CRC-checked, preallocated FAT32 log and wrong-card/corruption/write-fail rejection\n");
    return 0;
}
