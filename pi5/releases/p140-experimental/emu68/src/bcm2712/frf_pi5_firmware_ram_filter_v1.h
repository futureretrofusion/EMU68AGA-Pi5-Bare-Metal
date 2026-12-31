/* SPDX-License-Identifier: MIT
 * Restrict Pi5 StormAGA upstream /memory to authenticated, usable spans.
 * The upstream Emu68 mmu_init remains the ONLY allocator/JIT owner.
 * Unlike the old BCM2712 code this never fabricates missing banks.
 */
#ifndef FRF_PI5_FIRMWARE_RAM_FILTER_V1_H
#define FRF_PI5_FIRMWARE_RAM_FILTER_V1_H
#include "frf_pi5_ram_plan_v1.h"
static inline int frf_pi5_ram_push_v1(frf_pi5_ram_region_v1 *arr,
        size_t *n,uint64_t lo,uint64_t size) {
    if(size==0)return 1;
    if(size>UINT64_MAX-lo || *n>=FRF_PI5_RAM_MAX)return 0;
    arr[(*n)++]=(frf_pi5_ram_region_v1){lo,lo+size};
    return 1;
}
static inline int frf_pi5_ram_cells_v1(const uint32_t *words,
        unsigned n,uint64_t *out) {
    if(!words||!out||(n!=1u&&n!=2u))return 0;
    *out=(n==2u)?(((uint64_t)BE32(words[0])<<32)|BE32(words[1])):
                     (uint64_t)BE32(words[0]);
    return 1;
}
static inline void frf_pi5_write_cells_v1(uint32_t *words,
        unsigned n,uint64_t value) {
    if(n==2u){words[0]=BE32((uint32_t)(value>>32));words[1]=BE32((uint32_t)value);}
    else words[0]=BE32((uint32_t)value);
}
/* Returns 1 only after publishing a fully filtered FDT /memory property.
 * Caller MUST stop boot on failure, before upstream mmu_init() executes. */
static inline int frf_pi5_upstream_ram_filter_v1(void) {
    frf_pi5_ram_region_v1 banks[FRF_PI5_RAM_MAX],excluded[FRF_PI5_RAM_MAX];
    frf_pi5_ram_region_v1 selected[FRF_PI5_RAM_MAX];
    size_t nb=0,ne=0,ns=0;
    of_node_t *mem=dt_find_node("/memory");
    of_property_t *mp=dt_find_property(mem,"reg");
    if(!mem||!mp||!mp->op_value)return 0;
    const unsigned ac=dt_get_property_value_u32(mem,"#address-cells",1,TRUE);
    const unsigned sc=dt_get_property_value_u32(mem,"#size-cells",1,TRUE);
    if((ac!=1u&&ac!=2u)||(sc!=1u&&sc!=2u))return 0;
    const unsigned stride=ac+sc;
    if(!mp->op_length || mp->op_length%(4u*stride))return 0;
    const uint32_t *reg=(const uint32_t*)mp->op_value;
    for(size_t off=0;off<mp->op_length/4u;off+=stride){
        uint64_t lo=0,size=0;
        if(!frf_pi5_ram_cells_v1(reg+off,ac,&lo)||
           !frf_pi5_ram_cells_v1(reg+off+ac,sc,&size)||
           !frf_pi5_ram_push_v1(banks,&nb,lo,size))return 0;
    }
    /* The original first 32MiB contains firmware, boot program and
     * initrd loading addresses. Do not advertise it as free RAM. */
    if(!frf_pi5_ram_push_v1(excluded,&ne,0u,UINT64_C(0x02000000)))return 0;
    /* P31: physically isolated little-endian RP1 USB CPU1 worker:
     * $02200000-$024FFFFF binary+BSS, $02500000-$025FFFFF FDT,
     * $02600000 byte-wide endian-neutral mouse ring. Reserve the
     * entire 6MiB slab from native Emu68's JIT/Fast/Chip allocator.
     * Proven original PI5 firmware RAM plan remains the single owner. */
    if(!frf_pi5_ram_push_v1(excluded,&ne,
           UINT64_C(0x02200000),UINT64_C(0x00600000)))return 0;
    /* Firmware FDT /memreserve/ entries are endian-defined U64 pairs. */
    const struct fdt_header *hdr=(const struct fdt_header*)dt_fdt_base();
    if(!hdr)return 0;
    const uint32_t total=BE32(hdr->totalsize);
    const uint32_t rsv=BE32(hdr->off_mem_rsvmap);
    if(total<40u || total>UINT32_C(1048576) || (rsv&7u) ||
       rsv>total || total-rsv<16u)return 0;
    const uint8_t *fdt=(const uint8_t*)hdr;
    int terminated=0;
    for(uint32_t off=rsv;off<=total-16u;off+=16u){
        const struct fdt_reserve_entry *rs=
            (const struct fdt_reserve_entry*)(const void*)(fdt+off);
        const uint64_t addr=BE64(rs->address),size=BE64(rs->size);
        if(!addr && !size){terminated=1;break;}
        if(!frf_pi5_ram_push_v1(excluded,&ne,addr,size))return 0;
        if(off>rsv+4096u)return 0;
    }
    if(!terminated)return 0;
    /* Fixed /reserved-memory child reg properties. Nodes with a dynamic
     * size and no assigned reg do not reserve an actual PA yet. */
    of_node_t *reserved=dt_find_node("/reserved-memory");
    if(reserved){
        const unsigned rac=dt_get_property_value_u32(reserved,"#address-cells",ac,FALSE);
        const unsigned rsc=dt_get_property_value_u32(reserved,"#size-cells",sc,FALSE);
        if((rac!=1u&&rac!=2u)||(rsc!=1u&&rsc!=2u))return 0;
        for(of_node_t *child=reserved->on_children;child;child=child->on_next){
            of_property_t *status=dt_find_property(child,"status");
            if(status && status->op_length>=9u &&
               !strcmp((const char*)status->op_value,"disabled"))continue;
            of_property_t *rp=dt_find_property(child,"reg");
            if(!rp) {
                /* An unassigned dynamic reservation is not a known PA.
                 * For P20 only an unallocated Linux-only reusable CMA
                 * pool is nonbinding: this is bare metal, not Linux.
                 * Reject unknown dynamic allocations rather than
                 * pretending their memory is free. */
                of_property_t *requested=dt_find_property(child,"size");
                if(requested) {
                    const int cma_name=child->on_name &&
                        (!strcmp(child->on_name,"linux,cma") ||
                         !strcmp(child->on_name,"linux,cma@0"));
                    const int reusable=dt_find_property(child,"reusable")!=NULL;
                    const int marked=dt_find_property(child,"no-map")==NULL;
                    if(!cma_name || !reusable || !marked) {
                        kprintf("[PI5 RAM P20] unsupported dynamic reserved-memory node %s\n",
                                child->on_name?child->on_name:"?");
                        return 0;
                    }
                    kprintf("[PI5 RAM P20] ignored unallocated Linux CMA request (not running Linux)\n");
                }
                continue;
            }
            const unsigned rs=rac+rsc;
            if(!rp->op_length || rp->op_length%(4u*rs))return 0;
            const uint32_t *v=(const uint32_t*)rp->op_value;
            for(size_t off=0;off<rp->op_length/4u;off+=rs){
                uint64_t lo=0,size=0;
                if(!frf_pi5_ram_cells_v1(v+off,rac,&lo)||
                   !frf_pi5_ram_cells_v1(v+off+rac,rsc,&size)||
                   !frf_pi5_ram_push_v1(excluded,&ne,lo,size))return 0;
            }
        }
    }
    if(frf_pi5_ram_plan_v1(banks,nb,excluded,ne,
                           selected,FRF_PI5_RAM_MAX,&ns)!=0)return 0;
    uint32_t *output=tlsf_malloc(tlsf,ns*4u*stride);
    if(!output)return 0;
    for(size_t i=0;i<ns;i++){
        const uint64_t lo=selected[i].lo;
        const uint64_t size=selected[i].hi-lo;
        frf_pi5_write_cells_v1(output+i*stride,ac,lo);
        frf_pi5_write_cells_v1(output+i*stride+ac,sc,size);
        kprintf("[PI5 RAM] FDT-proven usable %p-%p (%u MiB)\n",
                (void*)(uintptr_t)lo,(void*)(uintptr_t)(selected[i].hi-1u),
                (unsigned)(size>>20));
    }
    mp->op_value=output;
    mp->op_length=(uint32_t)(ns*4u*stride);
    kprintf("[PI5 RAM] published %u genuine fragments, %u firmware exclusions\n",
            (unsigned)ns,(unsigned)ne);
    return 1;
}
#endif
