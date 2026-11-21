/* Pure host test: per-insn A64 -> 680x0 mapping survives relocation. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "pi5_jit_guestmap_v125.h"
static unsigned nfail,npass;
#define CK(e) do{if(e)npass++;else {nfail++;printf("FAIL %d %s\n",__LINE__,#e);}}while(0)
int main(void) {
  pi5_fx_entry_v125_t e={0};
  uint32_t ix=99;
  e.code_rw=UINT64_C(0x2001A1C0);
  e.code_nwords=32;
  e.owner_pc=UINT32_C(0x00f9f280);
  e.count=4;
  e.insn[0]=(pi5_fx_insn_v125_t){.arm_word=0,.guest_pc=0x00f9f280,.guest_opcode=0x2f0e};
  e.insn[1]=(pi5_fx_insn_v125_t){.arm_word=3,.guest_pc=0x00f9f286,.guest_opcode=0x5229};
  e.insn[2]=(pi5_fx_insn_v125_t){.arm_word=9,.guest_pc=0x00f9f28a,.guest_opcode=0x2c69};
  e.insn[3]=(pi5_fx_insn_v125_t){.arm_word=20,.guest_pc=0x00f9f28e,.guest_opcode=0x2029};
  e.valid=PI5_FX_MAGIC;
  CK(pi5_fx_find_offset_v125(&e,0x102001A1C0u,&ix)==1 && ix==0);
  CK(pi5_fx_find_offset_v125(&e,0x102001A1D4u,&ix)==1 && ix==1);
  CK(pi5_fx_find_offset_v125(&e,0x102001A1E8u,&ix)==1 && ix==2);
  CK(pi5_fx_find_offset_v125(&e,0x102001A210u,&ix)==1 && ix==3);
  CK(pi5_fx_find_offset_v125(&e,0x102001A23Cu,&ix)==1);
  CK(!pi5_fx_find_offset_v125(&e,0x102001A240u,&ix));
  CK(!pi5_fx_find_offset_v125(&e,0x102001A1BFu,&ix));
  CK(!pi5_fx_find_offset_v125(&e,0x102001A1D5u,&ix));
  CK(!pi5_fx_find_offset_v125(&e,0x102001A1D4u,0));
  e.valid=0;
  CK(!pi5_fx_find_offset_v125(&e,0x102001A1D4u,&ix));
  e.valid=PI5_FX_MAGIC;
  e.code_rw=UINT64_C(0x2008A1C0); /* relocated by tlsf */
  CK(!pi5_fx_find_offset_v125(&e,0x102001A1D4u,&ix));
  CK(pi5_fx_find_offset_v125(&e,0x102008A1D4u,&ix)==1 && ix==1);
  CK(e.insn[ix].guest_pc==0x00f9f286 && e.insn[ix].guest_opcode==0x5229);
  printf("PASS v125 JIT source location: %u pass, %u fail\n",npass,nfail);
  return !!nfail;
}
