/* Pi5 P75 real BCM2712 HVS v6 read-only register guide.
 * Linux vc4_regs.h / bcm2712.dtsi (C0=0x53, D0=0x54).
 * NEVER allow older VideoCore.card F2400000 shadow to alias live HVS!
 * No writes, ownership changes, or HDMI timing alterations.
 */
#ifndef FRF_P75_BCM2712_HVS_H
#define FRF_P75_BCM2712_HVS_H
#include <stdint.h>
#define FRF_P75_HVS_PA UINT64_C(0x107c580000)
#define FRF_P75_HVS_SIZE UINT32_C(0x1a000)
#define FRF_P75_HVS_VERSION 0x000u
#define FRF_P75_HVS_CONTROL 0x020u
#define FRF_P75_HVS_GEN_C0 0x53u
#define FRF_P75_HVS_GEN_D0 0x54u
typedef struct {
    uint8_t version;
    uint8_t generation;
    uint16_t _pad;
    uint32_t status_offsets[3];
    uint32_t list_offsets[3];
} frf_p75_hvs_layout_t;
static inline unsigned frf_p75_hvs_layout(unsigned version,
                                         frf_p75_hvs_layout_t *out){
    if(!out)return 0;
    const unsigned id=version&0xffu;
    out->version=(uint8_t)id;
    if(id==FRF_P75_HVS_GEN_C0){
       out->generation=6u;
       out->status_offsets[0]=0x44u;
       out->status_offsets[1]=0x64u;
       out->status_offsets[2]=0x84u;
       out->list_offsets[0]=0x48u;
       out->list_offsets[1]=0x68u;
       out->list_offsets[2]=0x88u;
       return 1u;
    }
    if(id==FRF_P75_HVS_GEN_D0){
       out->generation=7u;
       out->status_offsets[0]=0x118u;
       out->status_offsets[1]=0x158u;
       out->status_offsets[2]=0x198u;
       out->list_offsets[0]=0x11cu;
       out->list_offsets[1]=0x15cu;
       out->list_offsets[2]=0x19cu;
       return 1u;
    }
    out->generation=0u;
    return 0u;
}
static inline unsigned frf_p75_hvs_status_mode(unsigned val){
    return (val>>13u)&3u;
}
static inline unsigned frf_p75_hvs_status_line(unsigned val){
    return val&0x1fffu;
}
static inline unsigned frf_p75_hvs_status_frame(unsigned val){
    return (val>>16u)&63u;
}
static inline unsigned frf_p75_hvs_is_running(unsigned val){
    return frf_p75_hvs_status_mode(val)==2u;
}
#endif
