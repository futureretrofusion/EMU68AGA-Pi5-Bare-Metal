/* SPDX-License-Identifier: MIT */
#include "mouse.h"
void pi5_mouse_reset(pi5_mouse_t *m) {
    if(m) *m=(pi5_mouse_t){0};
}
int pi5_mouse_boot_report(pi5_mouse_t *m,const uint8_t *data,size_t n) {
    if(!m) return -1;
    if(!data || n<3u) {m->bad_reports++;return -2;}
    /* Standard USB HID boot mouse: flags, signed DX, signed DY, optional
     * wheel. No fake input is synthesized without an actual report.
     */
    const int dx=(int)(int8_t)data[1];
    const int dy=(int)(int8_t)data[2];
    const uint8_t buttons=data[0];
    if((buttons&0x7u)!=((m->left?1u:0u)|(m->right?2u:0u)|
                        (m->middle?4u:0u))) m->button_events++;
    m->left=(uint8_t)((buttons&1u)!=0u);
    m->right=(uint8_t)((buttons&2u)!=0u);
    m->middle=(uint8_t)((buttons&4u)!=0u);
    if(dx || dy) m->movement_events++;
    m->x_counter=(uint8_t)((unsigned)m->x_counter+(unsigned)(uint8_t)dx);
    m->y_counter=(uint8_t)((unsigned)m->y_counter+(unsigned)(uint8_t)dy);
    m->packets++;
    return 0;
}
uint16_t pi5_mouse_joy0dat(const pi5_mouse_t *m) {
    if(!m) return 0;
    return (uint16_t)(((uint16_t)m->y_counter<<8)|m->x_counter);
}
uint8_t pi5_mouse_ciaa_pra(const pi5_mouse_t *m,uint8_t previous) {
    /* CIA-A PRA bit 6 is Amiga mouse/joystick port0 fire, active LOW.
     * Preserve all other CIA inputs (disk status, joystick, etc).
     */
    if(m && m->left) return (uint8_t)(previous&~0x40u);
    return (uint8_t)(previous|0x40u);
}
uint16_t pi5_mouse_potgor(const pi5_mouse_t *m,uint16_t previous) {
    /* POTGOR bit10 = right mouse button, active LOW. Bit8 = middle.
     * Preserve bits driven by gameports/callbacks.
     */
    if(m && m->right) previous=(uint16_t)(previous&~0x0400u);
    else previous=(uint16_t)(previous|0x0400u);
    if(m && m->middle) previous=(uint16_t)(previous&~0x0100u);
    else previous=(uint16_t)(previous|0x0100u);
    return previous;
}
