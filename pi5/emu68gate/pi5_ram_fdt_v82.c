/* SPDX-License-Identifier: MIT
 * Raspberry Pi 5 boot-time FAT/EMU68 diagnostic: validate a prospective
 * physical Fast RAM window against the firmware device tree.
 * No device-tree mutation, no allocation and no guest RAM writes.
 */
#include <stdint.h>
#include <stddef.h>
#define FDT_MAGIC UINT32_C(0xd00dfeed)
#define FDT_MAX_BYTES UINT32_C(1048576)
#define FDT_BEGIN_NODE 1u
#define FDT_END_NODE 2u
#define FDT_PROP 3u
#define FDT_NOP 4u
#define FDT_END 9u
static uint32_t f32(const uint8_t *p) {
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|
           ((uint32_t)p[2]<<8)|p[3];
}
static uint64_t f64(const uint8_t *p) {
    return ((uint64_t)f32(p)<<32)|f32(p+4u);
}
static int checked(uint32_t off,uint32_t n,uint32_t lim) {
    return off<=lim && n<=lim-off;
}
static int equals(const uint8_t *p,uint32_t len,const char *name,int prefix) {
    uint32_t i=0u;
    while(name[i] && i<len && p[i]==(uint8_t)name[i])i++;
    if(name[i] || i>=len)return 0;
    return p[i]==0u || (prefix && p[i]=='@');
}
static int intersects(uint64_t p,uint64_t n,uint64_t w,uint64_t len) {
    /* v79: a zero-sized FDT reg/memreserve entry reserves NO bytes.
     * Pi5 firmware DTBs include a reserved-memory nvram@0 with
     * reg=<0 0 0 0>. v78 treated n==0 as a universal collision,
     * wrongly rejecting every 32MiB Fast RAM candidate (FAIL4).
     * Keep fail-closed for genuinely overflowing ranges. */
    if(n==0u || len==0u)return 0;
    if(n>UINT64_MAX-p || len>UINT64_MAX-w)return 1;
    return p<w+len && w<p+n;
}
static uint64_t cells(const uint8_t *p,unsigned n) {
    return n==2u?f64(p):(uint64_t)f32(p);
}
/* Returns 0 only if the entire aligned [w,w+len) region is in a
 * firmware-announced root memory bank, no memreserve entry overlaps,
 * no /reserved-memory child reg overlaps, and the DTB itself does not
 * overlap. Nonzero errors are fail-closed. */
int pi5_fdt_check_fast_ram_v77(const void *blob,uint64_t w,uint64_t len,
                                uint64_t *bank_begin,uint64_t *bank_end) {
    if(bank_begin)*bank_begin=0u;
    if(bank_end)*bank_end=0u;
    if(!blob || !bank_begin || !bank_end ||
       !len || (w&0x1fffffu) || (len&0x1fffffu) ||
       w>UINT64_MAX-len)return -1;
    const uint8_t *b=(const uint8_t*)blob;
    if(f32(b)!=FDT_MAGIC)return -2;
    const uint32_t total=f32(b+4u),soff=f32(b+8u),
        strsoff=f32(b+12u),rsv=f32(b+16u),
        slen=f32(b+36u),strslen=f32(b+32u);
    if(total<40u || total>FDT_MAX_BYTES ||
       (soff&3u) || (strsoff&3u) || (rsv&7u) ||
       !checked(soff,slen,total) ||
       !checked(strsoff,strslen,total) ||
       !checked(rsv,16u,total))return -3;
    /* The DTB's own physical location is checked separately by caller,
     * because this helper is also used in host tests with virtual blob. */
    int reserve_terminated=0;
    for(uint32_t off=rsv;checked(off,16u,total);off+=16u) {
        uint64_t addr=f64(b+off),size=f64(b+off+8u);
        if(!addr && !size) {reserve_terminated=1;break;}
        if(intersects(addr,size,w,len))return -4;
        if(off>rsv+4096u)return -5;
    }
    if(!reserve_terminated)return -5;
    const uint8_t *sb=b+soff,*strings=b+strsoff;
    uint32_t pos=0u,depth=0u;
    unsigned root_ac=2u,root_sc=2u,mem_ac=2u,mem_sc=2u;
    int in_mem=0,in_reserved=0,has_ram=0,ended=0;
    while(checked(pos,4u,slen)) {
        uint32_t tag=f32(sb+pos);pos+=4u;
        if(tag==FDT_BEGIN_NODE) {
            uint32_t first=pos;
            while(pos<slen && sb[pos])pos++;
            if(pos>=slen || depth>=64u)return -6;
            const uint32_t name_len=pos-first+1u;
            pos=(pos+4u)&~3u;
            if(pos>slen)return -6;
            depth++;
            if(depth==2u) {
                in_mem=equals(sb+first,name_len,"memory",1);
                in_reserved=equals(sb+first,name_len,"reserved-memory",0);
                mem_ac=root_ac;mem_sc=root_sc;
            }
        } else if(tag==FDT_END_NODE) {
            if(!depth)return -7;
            if(depth==2u){in_mem=0;in_reserved=0;}
            depth--;
        } else if(tag==FDT_PROP) {
            if(!checked(pos,8u,slen))return -8;
            uint32_t n=f32(sb+pos),nameoff=f32(sb+pos+4u);
            pos+=8u;
            if(!checked(pos,n,slen) || nameoff>=strslen)return -8;
            const uint8_t *v=sb+pos,*name=strings+nameoff;
            const uint32_t nmax=strslen-nameoff;
            uint32_t ni=0;
            while(ni<nmax && name[ni])ni++;
            if(ni>=nmax)return -8;
            pos=(pos+n+3u)&~3u;
            if(pos>slen)return -8;
            if(depth==1u && n==4u) {
                if(equals(name,ni+1u,"#address-cells",0))root_ac=f32(v);
                if(equals(name,ni+1u,"#size-cells",0))root_sc=f32(v);
                if(root_ac<1u || root_ac>2u ||
                   root_sc<1u || root_sc>2u)return -9;
            } else if(depth==2u && in_reserved && n==4u) {
                if(equals(name,ni+1u,"#address-cells",0))mem_ac=f32(v);
                if(equals(name,ni+1u,"#size-cells",0))mem_sc=f32(v);
                if(mem_ac<1u || mem_ac>2u ||
                   mem_sc<1u || mem_sc>2u)return -9;
            } else if(equals(name,ni+1u,"reg",0)) {
                int bank=(depth==2u && in_mem);
                int reserved=(depth==3u && in_reserved);
                if(!bank && !reserved)continue;
                unsigned ac=bank?root_ac:mem_ac;
                unsigned sc=bank?root_sc:mem_sc;
                unsigned tuple=(ac+sc)*4u;
                if(!tuple || !n || n%tuple)return -10;
                for(uint32_t k=0;k<n;k+=tuple) {
                    const uint64_t start=cells(v+k,ac);
                    const uint64_t size=cells(v+k+ac*4u,sc);
                    if(size>UINT64_MAX-start)return -10;
                    if(reserved && intersects(start,size,w,len))return -11;
                    if(bank && start<=w && w-start<=size &&
                       len<=size-(w-start)) {
                        has_ram=1;*bank_begin=start;*bank_end=start+size;
                    }
                }
            }
        } else if(tag==FDT_END) {
            if(depth!=0u)return -12;
            ended=1;break;
        } else if(tag!=FDT_NOP)return -12;
    }
    if(!ended)return -13;
    return has_ram?0:-14;
}


/* v78: choose a 32MiB PHYSICAL backing block, never the fixed guest VA.
 * Only regions explicitly in firmware memory banks and outside all
 * FDT memreserve/ reserved-memory ranges are eligible. The additional
 * LE framebuffer and DTB checks exclude firmware allocations which
 * might not be expressed in /reserved-memory. */
int pi5_fdt_select_fast_ram_v78(
    const void *dtb,uint64_t dtb_pa,uint64_t dtb_bytes,
    uint64_t framebuffer_pa,uint64_t framebuffer_bytes,
    uint64_t *selected_pa)
{
    if(selected_pa)*selected_pa=0u;
    if(!selected_pa || !dtb || !dtb_bytes)return -30;
    const uint64_t bytes=UINT64_C(0x02000000);
    for(uint64_t p=UINT64_C(0x10000000);
        p<UINT64_C(0x100000000);p+=bytes) {
        if(intersects(dtb_pa,dtb_bytes,p,bytes))continue;
        if(framebuffer_bytes &&
           intersects(framebuffer_pa,framebuffer_bytes,p,bytes))continue;
        uint64_t bank_lo,bank_hi;
        if(pi5_fdt_check_fast_ram_v77(
             dtb,p,bytes,&bank_lo,&bank_hi)==0) {
            *selected_pa=p;
            return 0;
        }
    }
    return -31;
}

/* v81: PiStorm-like sizable Fast RAM, not the 32MiB debugging window.
 * Return a single physically contiguous host bank validated against the
 * firmware FDT, memreserve, reserved-memory, framebuffer and DTB.
 * Search only low 4GiB AArch64 physical addresses. Fail closed.
 */
int pi5_fdt_select_fast_ram_v81(
    const void *dtb,uint64_t dtb_pa,uint64_t dtb_bytes,
    uint64_t fb_pa,uint64_t fb_bytes,
    uint64_t *selected_pa,uint32_t *selected_size)
{
    if(selected_pa)*selected_pa=0;
    if(selected_size)*selected_size=0;
    if(!dtb || !selected_pa || !selected_size || !dtb_bytes)return -30;
    static const uint32_t choices[] = {
        320u<<20,256u<<20,192u<<20,128u<<20
    };
    for(unsigned choice=0;choice<sizeof(choices)/sizeof(choices[0]);choice++) {
        const uint32_t bytes=choices[choice];
        for(uint64_t p=UINT64_C(0x10000000);
            p+bytes<=UINT64_C(0x100000000);
            p+=UINT64_C(0x02000000)) {
            if(intersects(dtb_pa,dtb_bytes,p,bytes))continue;
            if(fb_bytes && intersects(fb_pa,fb_bytes,p,bytes))continue;
            uint64_t lo,hi;
            if(pi5_fdt_check_fast_ram_v77(dtb,p,bytes,&lo,&hi)!=0)continue;
            *selected_pa=p;*selected_size=bytes;return 0;
        }
    }
    return -31;
}

/* v82: a physically independent ARM-side VIDEO pool, not emulated 68K RAM
 * and not firmware-owned HDMI scanout memory. Reserve Fast RAM + video
 * in the SAME selection pass so no region can overlap another.
 * 32 MiB supports 2x 1080p32 staging (~16MiB) plus headroom.
 * 16 MiB fallback supports 2x 720p32 staging (~7MiB).
 * No legacy GPU_MEM firmware split (unsupported on Raspberry Pi 5).
 */
int pi5_fdt_select_fast_video_v82(
    const void *dtb,uint64_t dtb_pa,uint64_t dtb_bytes,
    uint64_t fb_pa,uint64_t fb_bytes,
    uint64_t *fast_pa,uint32_t *fast_size,
    uint64_t *video_pa,uint32_t *video_size)
{
    if(fast_pa)*fast_pa=0u;
    if(fast_size)*fast_size=0u;
    if(video_pa)*video_pa=0u;
    if(video_size)*video_size=0u;
    if(!dtb || !dtb_bytes || !fast_pa || !fast_size ||
       !video_pa || !video_size)return -30;
    static const uint32_t fchoices[]={320u<<20,256u<<20,192u<<20,128u<<20};
    static const uint32_t vchoices[]={32u<<20,16u<<20};
    for(unsigned i=0;i<4u;i++) {
        const uint32_t fbytes=fchoices[i];
        for(uint64_t fpa=UINT64_C(0x10000000);
            fpa+fbytes<=UINT64_C(0x100000000);
            fpa+=UINT64_C(0x02000000)) {
            if(intersects(dtb_pa,dtb_bytes,fpa,fbytes) ||
               (fb_bytes && intersects(fb_pa,fb_bytes,fpa,fbytes)))
                continue;
            uint64_t lo=0,hi=0;
            if(pi5_fdt_check_fast_ram_v77(dtb,fpa,fbytes,&lo,&hi)!=0)
                continue;
            for(unsigned j=0;j<2u;j++) {
                const uint32_t vbytes=vchoices[j];
                for(uint64_t vpa=UINT64_C(0x10000000);
                    vpa+vbytes<=UINT64_C(0x100000000);
                    vpa+=UINT64_C(0x01000000)) {
                    if(intersects(fpa,fbytes,vpa,vbytes) ||
                       intersects(dtb_pa,dtb_bytes,vpa,vbytes) ||
                       (fb_bytes && intersects(fb_pa,fb_bytes,vpa,vbytes)))
                        continue;
                    uint64_t vlo=0,vhi=0;
                    if(pi5_fdt_check_fast_ram_v77(
                          dtb,vpa,vbytes,&vlo,&vhi)!=0)
                        continue;
                    *fast_pa=fpa;*fast_size=fbytes;
                    *video_pa=vpa;*video_size=vbytes;
                    return 0;
                }
            }
        }
    }
    return -32; /* fail closed, no overlapping video + Fast RAM pair */
}
