/* SPDX-License-Identifier: MIT
 * RP1 native USB host bounded read-only enumeration preparation.
 * A real xHCI + HID DMA engine is NOT operational in this version.
 */
#include "pi5_rp1_xhci_v129.h"

static int rd(pi5_rp1_xhci_read32_v129 read,void *ctx,uint64_t base,
       uint32_t off,uint32_t *v){
    if(!v || off>=PI5_RP1_USB_BLOCK_BYTES || (off&3u))return -1;
    *v=0;
    return read(ctx,base+(uint64_t)off,v);
}
int pi5_rp1_xhci_probe_readonly_v129(uint64_t cpu_base,
    pi5_rp1_xhci_read32_v129 reader,void *context,
    pi5_rp1_xhci_info_v129_t *out)
{
    if(!reader || !out ||
       (cpu_base!=PI5_RP1_USB0_CANDIDATE &&
        cpu_base!=PI5_RP1_USB1_CANDIDATE))return -1;
    pi5_rp1_xhci_info_v129_t c={0};
    uint32_t cap=0,hcs1=0,hcs2=0,hcc1=0,db=0,rt=0,port=0;
    if(rd(reader,context,cpu_base,0,&cap) ||
       rd(reader,context,cpu_base,4,&hcs1) ||
       rd(reader,context,cpu_base,8,&hcs2) ||
       rd(reader,context,cpu_base,16,&hcc1) ||
       rd(reader,context,cpu_base,20,&db) ||
       rd(reader,context,cpu_base,24,&rt))return -2;
    c.cpu_addr=cpu_base;
    c.cap_length=cap&255u;
    c.hciversion=cap>>16u;
    c.maxslots=hcs1&255u;
    c.maxintrs=(hcs1>>8u)&2047u;
    c.maxports=hcs1>>24u;
    c.maxscratchpads=((hcs2>>27u)&31u)<<5u | ((hcs2>>21u)&31u);
    c.ctxbytes=(hcc1&(1u<<2u))?64u:32u;
    c.op_offset=c.cap_length;
    c.doorbell_offset=db&~3u;
    c.runtime_offset=rt&~31u;
    /* Fail closed on all-ones PCIe completion, bad/mirrored BARs,
     * unexpected version, impossible port/slot counts or aliased
     * runtime, operational or doorbell register windows. */
    if(cap==UINT32_MAX || hcs1==UINT32_MAX ||
       c.cap_length<0x20u || c.cap_length>0xf0u ||
       c.hciversion<0x0100u || c.hciversion>0x0120u ||
       !c.maxslots || c.maxslots>64u ||
       !c.maxintrs || c.maxintrs>256u ||
       !c.maxports || c.maxports>PI5_RP1_USB_MAX_PORTS ||
       c.maxscratchpads>64u ||
       c.doorbell_offset<0x100u ||
       c.runtime_offset<0x100u ||
       c.doorbell_offset>=PI5_RP1_USB_BLOCK_BYTES-4u ||
       c.runtime_offset>=PI5_RP1_USB_BLOCK_BYTES-0x40u ||
       c.doorbell_offset==c.runtime_offset ||
       c.op_offset+0x400u+4u*c.maxports>=PI5_RP1_USB_BLOCK_BYTES)
        return -3;
    if(rd(reader,context,cpu_base,c.op_offset+PI5_RP1_XHCI_OP_PORTSC1,
          &port))return -4;
    if(port==UINT32_MAX)return -5;
    c.portsc1=port;
    *out=c;
    return 0;
}
int pi5_rp1_hid_mouse_config_v129(const uint8_t *cfg,size_t length,
                         pi5_rp1_hid_mouse_iface_v129_t *out)
{
    if(!cfg || !out || length<9u || length>4096u ||
       cfg[0]<9u || cfg[1]!=2u)return -1;
    const size_t total=(size_t)cfg[2]|(size_t)cfg[3]<<8u;
    if(total<9u || total>length)return -2;
    int mouse=0;uint8_t iface=0,proto=0;
    for(size_t pos=0;pos<total;) {
        if(total-pos<2u)return -3;
        const size_t n=cfg[pos];
        const uint8_t type=cfg[pos+1u];
        if(n<2u || n>total-pos)return -3;
        if(type==4u){
            if(n<9u)return -4;
            /* Every interface descriptor resets context: do not
             * let an endpoint from a later unrelated interface
             * complete the earlier mouse declaration. */
            mouse=(cfg[pos+3u]==0u && cfg[pos+5u]==3u &&
                   cfg[pos+6u]==1u && cfg[pos+7u]==2u);
            iface=cfg[pos+2u];proto=cfg[pos+7u];
        } else if(type==5u && mouse){
            if(n<7u)return -5;
            const uint8_t ep=cfg[pos+2u],attr=cfg[pos+3u];
            const uint16_t mps=(uint16_t)cfg[pos+4u]|
                               ((uint16_t)cfg[pos+5u]<<8u);
            const uint8_t interval=cfg[pos+6u];
            if((ep&0x80u) && (ep&15u) &&
               ((attr&3u)==3u) && mps>=3u && mps<=64u &&
               interval!=0u) {
                pi5_rp1_hid_mouse_iface_v129_t tmp={
                   .interface_num=iface,.protocol=proto,
                   .endpoint=ep,.interval=interval,
                   .max_packet=mps};
                *out=tmp;
                return 0;
            }
        }
        pos+=n;
    }
    return -6;
}
