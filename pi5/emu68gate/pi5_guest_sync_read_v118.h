/* Pi5 v118: exact A64 guest custom/CIA read emulation.
 * Reject unsupported encodings rather than simulate missing hardware.
 */
#ifndef PI5_GUEST_SYNC_READ_V118_H
#define PI5_GUEST_SYNC_READ_V118_H
#include <stdint.h>
typedef struct {
    uint32_t addr;
    uint8_t size,reg,base,writeback,extend;
    uint64_t new_base;
} pi5_guest_read_v118_t;
/* extend: 0=zero extended W, 1=sign extended W, 2=sign extended X */
int pi5_guest_read_decode_v118(uint32_t ins,uint64_t esr,uint64_t far,
                                const uint64_t regs[31],
                                pi5_guest_read_v118_t *out);
uint64_t pi5_guest_read_value_v118(uint64_t value,unsigned size,unsigned extend);
#endif
