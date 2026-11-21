/* SPDX-License-Identifier: MIT
 * C stand-in using EXACT real Emu68 argument signature; the real
 * assembly be_payload_entry is under test (not duplicated in C).
 */
#include <stdint.h>
#include <stddef.h>
int emu68_be_entry(uint8_t *report,uintptr_t rom_pa,uint32_t rom_bytes){
    if(!report || rom_pa!=(uintptr_t)0x01001000u ||
       rom_bytes!=(uint32_t)0x00100000u)
        return 21; /* physical Pi5 "FAILED JIT EXACT CODE 15" */
    report[0]='B';
    report[1]='E';
    report[10]=2u;
    return 0;
}
