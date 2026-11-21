/* SPDX-License-Identifier: MIT
 * v1.25: preserve native EMU68 per-guest-instruction JIT offsets across
 * the translator's tlsf_realloc. Diagnostic data only; no guest PC patch.
 */
#ifndef PI5_GUESTMAP_V125_H
#define PI5_GUESTMAP_V125_H
#include <stdint.h>
#include <stddef.h>
#define PI5_FX_UNITS 128u
#define PI5_FX_INSNS 128u
#define PI5_FX_MAGIC UINT32_C(0xF125ABCD)
#define PI5_FX_RX_DELTA UINT64_C(0x1000000000)
#define PI5_FX_RX_BASE UINT64_C(0x1020000000)
#define PI5_FX_JIT_BYTES UINT64_C(0x00200000)
typedef struct {
 uint32_t arm_word;
 uint32_t guest_pc;
 uint16_t guest_opcode;
 uint16_t reserved;
} pi5_fx_insn_v125_t;
typedef struct {
 uint64_t code_rw;
 uint32_t code_nwords;
 uint32_t owner_pc;
 uint32_t count;
 uint32_t valid;
 pi5_fx_insn_v125_t insn[PI5_FX_INSNS];
} pi5_fx_entry_v125_t;
static inline int pi5_fx_find_offset_v125(const pi5_fx_entry_v125_t *e,
 uint64_t elr,uint32_t *index) {
 if(!e || !index || e->valid!=PI5_FX_MAGIC ||
    elr<PI5_FX_RX_BASE || elr>=PI5_FX_RX_BASE+PI5_FX_JIT_BYTES ||
    (elr&3u)) return 0;
 const uint64_t rw=elr-PI5_FX_RX_DELTA;
 if(rw<e->code_rw || rw-e->code_rw>=(uint64_t)e->code_nwords*4u)
   return 0;
 const uint32_t off=(uint32_t)((rw-e->code_rw)/4u);
 uint32_t found=UINT32_MAX,best=0u;
 for(uint32_t i=0;i<e->count && i<PI5_FX_INSNS;i++) {
    if(e->insn[i].arm_word<=off &&
       (found==UINT32_MAX || e->insn[i].arm_word>=best)) {
       found=i;best=e->insn[i].arm_word;
    }
 }
 if(found==UINT32_MAX)return 0;
 *index=found;
 return 1;
}
#endif
