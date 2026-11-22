/* SPDX-License-Identifier: MIT
 * Original Emu68 AArch64 BE native JIT v89: synchronous AGA register writes.
 * Decode only exact STRB/H/W and STURB/H/W, no pre/post indexing.
 * Word/byte order follows the original BE guest. Permission fault
 * DFSC=0xf (L3), WnR=1, EC=0x25.
 */
#include <stdint.h>
#include <stddef.h>
#include "pi5_aga_sync_mmio_v91.h"
#include "pi5_guest_sync_read_v118.h"
#include "pi5_rom_bus_v126.h"
static int is_cia_shadow_v98(uint64_t a) {
    return (a>=UINT64_C(0x00bfe000) && a<UINT64_C(0x00bff000)) ||
           (a>=UINT64_C(0x00bfd000) && a<UINT64_C(0x00bfe000)) ||
           (a>=UINT64_C(0x00bfa000) && a<UINT64_C(0x00bfb000));
}
extern int pi5_live_cia_write_v98(uint32_t,unsigned,uint32_t);
#define V89_CUSTOM_START UINT64_C(0x00dff000)
#define V89_CUSTOM_END UINT64_C(0x00dff200)
#define EXEC_VA UINT64_C(0x1020000000)
#define EXEC_LENGTH UINT64_C(0x00200000)
int pi5_custom_decode_v89(uint32_t ins,uint64_t esr,uint64_t far,
                          const uint64_t regs[31],
                          pi5_custom_write_v89_t *cmd){
    if(!regs || !cmd || ((esr>>26)&63u)!=0x25u ||
       ((esr&63u)!=15u && (esr&63u)!=7u) || !(esr&UINT64_C(0x40)))return 0;
    const int iscustom=(far>=V89_CUSTOM_START && far<V89_CUSTOM_END);
    const int iscia=is_cia_shadow_v98(far);
    if(!iscustom && !iscia)return 0;
    const unsigned rn=(ins>>5)&31u,rt=ins&31u;
    const unsigned size=1u<<((ins>>30)&3u);
    if(rn==31u || size>4u)return 0; /* SP and 64-bit/custom unsupported */
    uint64_t address=0,new_base=0;
    unsigned writeback=0;
    /* Non-vector STR[B/H/W] unsigned imm12. */
    if((ins&UINT32_C(0x3fc00000))==UINT32_C(0x39000000)){
        address=regs[rn]+(uint64_t)((ins>>10)&4095u)*size;
    } else if((ins&UINT32_C(0x3fe00000))==UINT32_C(0x38000000)){
        const unsigned mode=(ins>>10)&3u;
        int64_t imm=(int64_t)((ins>>12)&511u);
        if(imm&256)imm-=512;
        if(mode==2u)return 0; /* unprivileged STTR, not regular STR */
        if(mode==0u) address=regs[rn]+(uint64_t)imm;
        else if(mode==1u){ /* post-index uses ORIGINAL base as address */
            if(rn==rt)return 0; /* architectural constrained unpredictable */
            address=regs[rn];new_base=regs[rn]+(uint64_t)imm;writeback=1;
        } else { /* pre-index */
            if(rn==rt)return 0;
            new_base=regs[rn]+(uint64_t)imm;address=new_base;writeback=1;
        }
    } else if((ins&UINT32_C(0x3fe00c00))==UINT32_C(0x38200800)){
        /* Register offset STR with legal extend options. */
        const unsigned rm=(ins>>16)&31u,option=(ins>>13)&7u;
        const unsigned scaled=(ins>>12)&1u;
        if(rm==31u)return 0; /* reject ambiguous zero register offsets */
        uint64_t offset=0;
        switch(option){
          case 2u: offset=(uint32_t)regs[rm];break; /* UXTW */
          case 3u: offset=regs[rm];break;           /* UXTX / LSL */
          case 6u: offset=(uint64_t)(int64_t)(int32_t)regs[rm];break; /* SXTW */
          case 7u: offset=regs[rm];break;           /* SXTX */
          default:return 0;
        }
        if(scaled)offset<<=((size==1u)?0u:(size==2u)?1u:2u);
        address=regs[rn]+offset;
    } else return 0;
    const uint64_t end=iscustom?V89_CUSTOM_END:
        ((far & ~UINT64_C(0xfff))+UINT64_C(0x1000));
    /* Native ARM permits an unaligned 32-bit STR at a *word-aligned*
     * Amiga custom-register location (e.g. $DFF072). 680x0 MOVE.L
     * must be delivered to the 16-bit bus as two consecutive words,
     * rather than being rejected for failing A64 4-byte alignment. */
    if(address!=far || far+size>end ||
       (iscustom ? (size>1u && (far&1u)) : (size!=1u)))return 0;
    cmd->addr=(uint32_t)far;
    cmd->size=size;
    const uint32_t v=rt==31u?0u:(uint32_t)regs[rt];
    cmd->value=size==1u?v&255u:size==2u?v&65535u:v;
    cmd->writeback=writeback;
    cmd->base_reg=rn;
    cmd->new_base=new_base;
    return 1;
}

/* Guest loads must be synchronous: DSKBYTR clears byte-ready on READ;
 * CLXDAT clears collision bits; the CIA ICR clears pending IRQ bits.
 * The v117 read-only MMIO shadows lost all three semantics.
 *
 * All guest custom + CIA shadow PTEs are now INVALID at stage-1 L3.
 * The handler receives EC=0x25, DFSC=0x07 and WnR=0 for a load.
 * Only a JIT RX faulting instruction is eligible for ERET+4. */
static int v118_guest_read_source(uint64_t far) {
 return (far>=UINT64_C(0x00dff000) &&
         far<UINT64_C(0x00dff200)) ||
        is_cia_shadow_v98(far);
}
/* Arm64 unsigned imm12, signed imm9 pre/post or register offset. */
int pi5_guest_read_decode_v118(uint32_t ins,uint64_t esr,uint64_t far,
                               const uint64_t regs[31],
                               pi5_guest_read_v118_t *out) {
 if(!regs || !out || ((esr>>26)&63u)!=0x25u ||
    (esr&63u)!=7u || (esr&UINT64_C(0x40)) ||
    !v118_guest_read_source(far)) return 0;
 const unsigned rt=ins&31u,rn=(ins>>5)&31u;
 if(rn==31u)return 0; /* SP base requires separate saved SP logic */
 /* Normalize unscaled/pre/post/register forms (bit24=0) to the
  * equivalent imm12 load-size and sign-extension class (bit24=1). */
 const uint32_t op=(ins&UINT32_C(0xffc00000))|UINT32_C(0x01000000);
 unsigned bytes=0u,extend=0u;
 switch(op) {
 case 0x39400000u:bytes=1u;break;       /* LDRB W */
 case 0x39800000u:bytes=1u;extend=2u;break;/* LDRSB X */
 case 0x39c00000u:bytes=1u;extend=1u;break;/* LDRSB W */
 case 0x79400000u:bytes=2u;break;       /* LDRH W */
 case 0x79800000u:bytes=2u;extend=2u;break;/* LDRSH X */
 case 0x79c00000u:bytes=2u;extend=1u;break;/* LDRSH W */
 case 0xb9400000u:bytes=4u;break;       /* LDR W */
 case 0xb9800000u:bytes=4u;extend=2u;break;/* LDRSW X */
 default:return 0; /* SIMD, load-pair, 64-bit or unknown not guessed */
 }
 uint64_t addr=0u,newbase=0u;
 unsigned wb=0u;
 if((ins&UINT32_C(0x3b000000))==UINT32_C(0x39000000)) {
  /* A64 unsigned scaled immediate uses bit24=1, bit21=0. */
  const uint64_t off=(uint64_t)((ins>>10)&4095u)*bytes;
  addr=regs[rn]+off;
 } else if((ins&UINT32_C(0x3b200000))==UINT32_C(0x38000000)) {
  /* Signed imm9: LDUR, preindex and postindex. */
  const unsigned mode=(ins>>10)&3u;
  int64_t off=(int64_t)((ins>>12)&511u);
  if(off&256)off-=512;
  if(mode==2u)return 0;
  if(mode==0u)addr=regs[rn]+(uint64_t)off;
  else {
    if(rn==rt)return 0;
    newbase=regs[rn]+(uint64_t)off;wb=1u;
    addr=(mode==1u)?regs[rn]:newbase;
  }
 } else if((ins&UINT32_C(0x3b200c00))==UINT32_C(0x38200800)) {
  /* Register offset (not unprivileged LDTR).
   * Signed load address ignores the result destination extension. */
  const unsigned rm=(ins>>16)&31u,option=(ins>>13)&7u;
  if(rm==31u)return 0;
  uint64_t off=0;
  if(option==2u)off=(uint32_t)regs[rm];
  else if(option==3u)off=regs[rm];
  else if(option==6u)off=(uint64_t)(int64_t)(int32_t)regs[rm];
  else if(option==7u)off=regs[rm];
  else return 0;
  if((ins>>12)&1u)off<<=(bytes==1u?0u:bytes==2u?1u:2u);
  addr=regs[rn]+off;
 } else return 0;
 if(addr!=far || !bytes ||
    (far>=UINT64_C(0x00dff000)?
       far+bytes>UINT64_C(0x00dff200) ||
       (bytes>1u && (far&1u)) :
       bytes!=1u ||
       (far+bytes>(far&~UINT64_C(0xfff))+UINT64_C(0x1000))))
   return 0;
 out->addr=(uint32_t)far;out->size=(uint8_t)bytes;
 out->reg=(uint8_t)rt;out->base=(uint8_t)rn;
 out->writeback=(uint8_t)wb;out->new_base=newbase;
 out->extend=(uint8_t)extend;
 return 1;
}
uint64_t pi5_guest_read_value_v118(uint64_t raw,unsigned bytes,unsigned ex){
 if(bytes==1u)raw&=UINT64_C(0xff);
 else if(bytes==2u)raw&=UINT64_C(0xffff);
 else if(bytes==4u)raw&=UINT64_C(0xffffffff);
 else return 0u;
 if(ex==1u) {
  int32_t s=(bytes==1u)?(int8_t)raw:(int16_t)raw;
  return (uint32_t)s; /* signed W, zero-extended in Xt */
 }
 if(ex==2u) {
  if(bytes==1u)return (uint64_t)(int64_t)(int8_t)raw;
  if(bytes==2u)return (uint64_t)(int64_t)(int16_t)raw;
  return (uint64_t)(int64_t)(int32_t)raw;
 }
 return raw;
}

/* Pi5 v1.26: exact native A64 ROM-bus write acknowledgement.
 * The 680x0 can probe ROM to determine RAM boundaries. The upstream
 * PiStorm path forwards this to real hardware; its ROM ignores it.
 * This standalone Pi5 has no physical Amiga ROM bus: emulate that
 * non-writable bus response WITHOUT ever changing Kickstart backing.
 *
 * Every write must decode, have saved base+offset==FAR, be inside
 * the two mapped ROM regions, and not cross a memory page. Original
 * JIT source/opcode ring retained for forensic attribution.
 * Guard repeated faults to detect pathological JIT loops rather than
 * hiding an emulator bug forever. All counters are BE-private.
 */
volatile uint32_t pi5_v126_rom_bus_writes,pi5_v126_rom_bus_rejects;
volatile uint32_t pi5_v126_rom_bus_last_far,pi5_v126_rom_bus_last_value;
volatile uint32_t pi5_v126_rom_bus_last_size,pi5_v126_rom_bus_last_insn;
volatile uint32_t pi5_v126_rom_bus_first_pc,pi5_v126_rom_bus_last_pc;
volatile uint32_t pi5_v126_rom_bus_rom_before,pi5_v126_rom_bus_rom_after;
volatile uint32_t pi5_v126_rom_bus_rom_changed;
volatile uint64_t pi5_v126_rom_bus_last_elr;
extern int pi5_fx_lookup_v125(uint64_t elr,volatile uint8_t *report);
extern volatile uint32_t pi5_v125_last_guest_pc;

/* Maintain v124 HUD name for backwards-compatible screenshot readout. */
volatile uint32_t pi5_v124_rom_probe_accepts;
volatile uint32_t pi5_v124_rom_probe_hits;
volatile uint32_t pi5_v124_rom_probe_value,pi5_v124_rom_probe_guest_pc;
volatile uint64_t pi5_v124_rom_probe_elr;

static inline uint32_t pi5_v126_read_rom_be32(uint64_t far) {
    const volatile uint8_t *p=(const volatile uint8_t *)(uintptr_t)far;
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|
            ((uint32_t)p[2]<<8)|p[3];
}
int pi5_rom_bus_write_v126(uint64_t esr,uint64_t far,uint64_t elr,
                           uint64_t regs[31]) {
    if(!regs || elr<EXEC_VA || elr>=EXEC_VA+EXEC_LENGTH-4u)return 0;
    if(((esr>>26)&63u)!=0x25u || (esr&63u)!=15u ||
       !(esr&UINT64_C(0x40)) || (esr&UINT64_C(0x480)))
       return 0;
    if(!((far>=PI5_V126_ROM_F8 && far<PI5_V126_ROM_F8_END) ||
         (far>=PI5_V126_ROM_E0 && far<PI5_V126_ROM_E0_END)))
       return 0;
    /* No exception for unknown stores. They remain fatal and reportable. */
    const uint32_t op=__builtin_bswap32(
        *(volatile const uint32_t *)(uintptr_t)elr);
    pi5_rom_bus_store_v126_t cmd={0};
    if(!pi5_rom_bus_decode_v126(op,esr,far,elr,regs,&cmd)){
       pi5_v126_rom_bus_rejects++;
       return 0;
    }
    /* Bound temporary exploratory handling, never blanket-suppress a
     * runaway ROM-store loop. The limit covers regular Kickstart probes
     * and will report any unreasonably repeated ROM-write behavior. */
    if(pi5_v126_rom_bus_writes>=4096u){
       pi5_v126_rom_bus_rejects++;
       return 0;
    }
#ifndef PI5_CUSTOM_HOST_TEST
    /* Original per-instruction translator trace: update WPC if present.
     * Do not require ring metadata to acknowledge a legitimate ROM
     * bus store, because translation units may have been LRU-evicted. */
    const int found=pi5_fx_lookup_v125(elr,(volatile uint8_t*)0);
    if(found)pi5_v126_rom_bus_last_pc=pi5_v125_last_guest_pc;
#endif
    const uint32_t before=pi5_v126_read_rom_be32(far&~UINT64_C(3));
    /* The intentional 'write': no stores to far or ROM backing. */
    const uint32_t after=pi5_v126_read_rom_be32(far&~UINT64_C(3));
    pi5_v126_rom_bus_rom_before=before;
    pi5_v126_rom_bus_rom_after=after;
    if(before!=after){pi5_v126_rom_bus_rom_changed++;return 0;}
    if(cmd.writeback)regs[cmd.rn]=cmd.new_base;
    pi5_v126_rom_bus_writes++;
    pi5_v126_rom_bus_last_far=cmd.far;
    pi5_v126_rom_bus_last_value=cmd.value;
    pi5_v126_rom_bus_last_size=cmd.size;
    pi5_v126_rom_bus_last_insn=op;
    pi5_v126_rom_bus_last_elr=elr;
    pi5_v124_rom_probe_accepts=pi5_v126_rom_bus_writes;
    pi5_v124_rom_probe_hits=pi5_v126_rom_bus_writes;
    pi5_v124_rom_probe_value=cmd.value;
    pi5_v124_rom_probe_guest_pc=pi5_v126_rom_bus_last_pc;
    pi5_v124_rom_probe_elr=elr;
    if(pi5_v126_rom_bus_writes==1u)
        pi5_v126_rom_bus_first_pc=pi5_v126_rom_bus_last_pc;
    return 1; /* assembly advances ELR once, resumes native JIT */
}
#ifndef PI5_CUSTOM_HOST_TEST
/* v118 exact native MMIO read: output goes into original spilled
 * AArch64 destination register; original GPRs/FPU restored before ERET.
 */
extern int pi5_live_cia_read_v118(uint32_t a,unsigned size,uint64_t *value);
extern uint32_t pi5_aga119_custom_read(void *b,uint32_t addr,int size);
extern uint32_t pi5_live_beam_read_v122(uint32_t addr,unsigned size);
extern void *pi5_v118_live_aga_bridge(void);
volatile uint32_t pi5_v118_custom_reads,pi5_v118_cia_reads,pi5_v118_dskbytr_reads;
int pi5_custom_emulate_read_v118(uint64_t esr,uint64_t far,uint64_t elr,
                                 uint64_t regs[31]) {
 if(elr<EXEC_VA || elr>=EXEC_VA+EXEC_LENGTH-4u ||
    !regs || ((esr>>26)&63u)!=0x25u ||
    (esr&63u)!=7u || (esr&UINT64_C(0x40)))return 0;
 const uint32_t ins=__builtin_bswap32(*(volatile const uint32_t*)(uintptr_t)elr);
 pi5_guest_read_v118_t cmd={0};
 if(!pi5_guest_read_decode_v118(ins,esr,far,regs,&cmd))return 0;
 uint64_t v=0;
 if(far>=V89_CUSTOM_START && far<V89_CUSTOM_END) {
   /* Native AGA donor read, not a shadow: preserves DSKBYTR/CLXDAT
    * read-acknowledge and live INTENAR/INTREQR/VPOSR semantics. */
   const uint32_t reg=cmd.addr&UINT32_C(0x1fe);
   if(reg==UINT32_C(0x004) || reg==UINT32_C(0x006))
       v=pi5_live_beam_read_v122(cmd.addr,cmd.size);
   else
       v=pi5_aga119_custom_read(pi5_v118_live_aga_bridge(),cmd.addr,cmd.size);
   pi5_v118_custom_reads++;
   if((cmd.addr&~UINT32_C(1))==UINT32_C(0x00dff01a))
      pi5_v118_dskbytr_reads++;
 } else {
   if(!pi5_live_cia_read_v118(cmd.addr,cmd.size,&v))return 0;
   pi5_v118_cia_reads++;
 }
 if(cmd.reg!=31u)regs[cmd.reg]=
    pi5_guest_read_value_v118(v,cmd.size,cmd.extend);
 if(cmd.writeback)regs[cmd.base]=cmd.new_base;
 return 1;
}
/* Observed register writes are not "fixed" by modifying the JIT or
 * guest 68K registers. The guest executes one original native STORE
 * via an exact single-instruction emulation in EL1 and resumes at
 * ELR+4 with every original register unchanged. */
volatile uint32_t pi5_v89_custom_writes,pi5_v89_dsklen_writes;
volatile uint32_t pi5_v89_last_custom_addr,pi5_v89_last_custom_value;
int pi5_custom_emulate_v89(uint64_t esr,uint64_t far,uint64_t elr,
                           uint64_t regs[31]){
    if(elr<EXEC_VA || elr>=EXEC_VA+EXEC_LENGTH-4u ||
       !regs || ((esr>>26)&63u)!=0x25u)
        return 0;
    if(!((far>=V89_CUSTOM_START && far<V89_CUSTOM_END) ||
         is_cia_shadow_v98(far)))return 0;
    const uint32_t stored=*(volatile uint32_t *)(uintptr_t)elr;
    const uint32_t opcode=__builtin_bswap32(stored);
    pi5_custom_write_v89_t w={0};
    if(!pi5_custom_decode_v89(opcode,esr,far,regs,&w))
        return 0;
    const int iscia=is_cia_shadow_v98(w.addr);
    if(!(iscia?pi5_live_cia_write_v98(w.addr,w.size,w.value):
         pi5_live_custom_write_v89(w.addr,w.size,w.value)))
        return 0;
    if(w.writeback)regs[w.base_reg]=w.new_base; /* saved exception frame */
    pi5_v89_custom_writes++;
    if(w.addr==UINT32_C(0x00dff024) && w.size==2u)
        pi5_v89_dsklen_writes++;
    pi5_v89_last_custom_addr=w.addr;
    pi5_v89_last_custom_value=w.value;
    return 1;
}
#endif
