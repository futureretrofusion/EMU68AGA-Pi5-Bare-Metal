/* SPDX-License-Identifier: MIT
 * Pi5 upstream Emu68: filter firmware-advertised banks for safe guest RAM.
 * This is a RANGE FILTER ONLY. Allocation/JIT remain owned by upstream MMU.
 * Windows preserve firmware VC RAM, Zorro expansion hole, and PCIe aperture.
 */
#ifndef FRF_PI5_RAM_PLAN_V1_H
#define FRF_PI5_RAM_PLAN_V1_H
#include <stdint.h>
#include <stddef.h>
#define FRF_PI5_RAM_MAX 128u
#define FRF_PI5_RAM_ALIGN UINT64_C(0x200000)
typedef struct { uint64_t lo,hi; } frf_pi5_ram_region_v1;
static inline uint64_t frf_pi5_min64(uint64_t a,uint64_t b){return a<b?a:b;}
static inline uint64_t frf_pi5_max64(uint64_t a,uint64_t b){return a>b?a:b;}
static inline int frf_pi5_add_region(frf_pi5_ram_region_v1 *out,size_t *n,size_t cap,uint64_t lo,uint64_t hi) {
    if(lo>=hi)return 0;
    if(*n>=cap)return -1;
    out[*n]=(frf_pi5_ram_region_v1){lo,hi}; ++*n;
    return 0;
}
/* Returns -1 on malformed ranges/capacity. No range can be fabricated: every
 * output must be a subset of an actual input bank and an allowed window. */
static inline int frf_pi5_ram_plan_v1(
    const frf_pi5_ram_region_v1 *banks,size_t n_banks,
    const frf_pi5_ram_region_v1 *excluded,size_t n_excluded,
    frf_pi5_ram_region_v1 *out,size_t cap,size_t *n_out)
{
    static const frf_pi5_ram_region_v1 windows[2]={
        {UINT64_C(0x00000000),UINT64_C(0x3e000000)},
        {UINT64_C(0x42000000),UINT64_C(0x7f800000)}
    };
    if(!banks||!out||!n_out||n_banks>FRF_PI5_RAM_MAX||
       n_excluded>FRF_PI5_RAM_MAX||(!excluded&&n_excluded) ||
       cap>FRF_PI5_RAM_MAX)return -1;
    *n_out=0;
    for(size_t b=0;b<n_banks;b++){
        if(banks[b].lo>=banks[b].hi)return -1;
        for(unsigned w=0;w<2;w++){
            frf_pi5_ram_region_v1 cur[FRF_PI5_RAM_MAX];
            frf_pi5_ram_region_v1 nxt[FRF_PI5_RAM_MAX];
            size_t nc=0;
            const uint64_t lo=frf_pi5_max64(banks[b].lo,windows[w].lo);
            const uint64_t hi=frf_pi5_min64(banks[b].hi,windows[w].hi);
            if(frf_pi5_add_region(cur,&nc,FRF_PI5_RAM_MAX,lo,hi))return -1;
            for(size_t e=0;e<n_excluded;e++){
                if(excluded[e].lo>excluded[e].hi)return -1;
                if(excluded[e].lo==excluded[e].hi)continue;
                size_t nn=0;
                for(size_t k=0;k<nc;k++){
                    const uint64_t el=excluded[e].lo,eh=excluded[e].hi;
                    if(eh<=cur[k].lo || el>=cur[k].hi){
                        if(frf_pi5_add_region(nxt,&nn,FRF_PI5_RAM_MAX,cur[k].lo,cur[k].hi))return -1;
                    } else {
                        if(frf_pi5_add_region(nxt,&nn,FRF_PI5_RAM_MAX,cur[k].lo,frf_pi5_min64(el,cur[k].hi)))return -1;
                        if(frf_pi5_add_region(nxt,&nn,FRF_PI5_RAM_MAX,frf_pi5_max64(eh,cur[k].lo),cur[k].hi))return -1;
                    }
                }
                nc=nn;
                for(size_t k=0;k<nc;k++)cur[k]=nxt[k];
            }
            for(size_t k=0;k<nc;k++){
                /* Align usable fragments INWARDS; never round over a reservation. */
                if(cur[k].lo>UINT64_MAX-(FRF_PI5_RAM_ALIGN-1u))return -1;
                const uint64_t al=(cur[k].lo+(FRF_PI5_RAM_ALIGN-1u)) & ~(FRF_PI5_RAM_ALIGN-1u);
                const uint64_t ah=cur[k].hi & ~(FRF_PI5_RAM_ALIGN-1u);
                /* Upstream mmu_init may carve VC4 and JIT from a single
                 * listed block. Do not expose tiny fragments to it. */
                if(al<ah && ah-al>=UINT64_C(0x08000000) &&
                   frf_pi5_add_region(out,n_out,cap,al,ah))return -1;
            }
        }
    }
    /* mmu_init() uses last block for JIT and highest block for kernel. */
    for(size_t i=1;i<*n_out;i++){
        frf_pi5_ram_region_v1 r=out[i];size_t j=i;
        while(j && out[j-1].lo>r.lo){out[j]=out[j-1];--j;}
        out[j]=r;
    }
    for(size_t i=1;i<*n_out;i++) {
        /* Overlap/duplicate firmware entries are treated as malformed,
         * not published twice as Amiga RAM. */
        if(out[i-1].hi>out[i].lo)return -1;
    }
    if(!*n_out)return -1;
    /* Last/highest region must have room for upstream 64MB JIT,
     * 32MB kernel relocation, MMU tables and a reserve margin. */
    if(out[*n_out-1].hi-out[*n_out-1].lo < UINT64_C(0x08000000))
        return -1;
    return 0;
}
#endif
