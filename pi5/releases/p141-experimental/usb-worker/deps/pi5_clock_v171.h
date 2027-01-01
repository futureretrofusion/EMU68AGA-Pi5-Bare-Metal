/* Firmware-owned DVFS: request stock 2400 MHz once only when
 * actual temperature and throttle flags are valid and safe.
 * Never change voltage, turbo configuration, or protection limits.
 */
#ifndef PI5_CLOCK_V171_H
#define PI5_CLOCK_V171_H
#include <stdint.h>
#define PI5_STOCK_HZ_V171 2400000000u
static inline int clock_can_request_v171(unsigned mask,const uint32_t *v){
 return (mask&11u)==11u && v[0]<65000u && v[0]>0 &&
        v[1]<PI5_STOCK_HZ_V171 && v[3]==0;
}
static inline void clock_build_v171(volatile uint32_t *p){
 p[0]=36;p[1]=0;p[2]=0x38002;p[3]=12;p[4]=12;
 p[5]=3;p[6]=PI5_STOCK_HZ_V171;p[7]=0;p[8]=0;
}
static inline int clock_decode_v171(const volatile uint32_t *p){
 return p[1]==0x80000000u && p[2]==0x38002u && p[3]==12u &&
  (p[4]==0x80000008u||p[4]==0x8000000cu) && p[5]==3 &&
  p[6]==PI5_STOCK_HZ_V171;
}
#endif
