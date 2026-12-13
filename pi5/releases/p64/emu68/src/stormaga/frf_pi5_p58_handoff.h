/* Exact Pi4 handoff predicate port for Pi5 firmware scanout.
 * A zero/removed RTG list is NOT proof of active native AGA output. */
#ifndef FRF_PI5_P58_HANDOFF_H
#define FRF_PI5_P58_HANDOFF_H
static inline int frf_pi5_p58_native_qualified(int native_active,
           int display_lines,int had_data,int picture){
    return native_active && display_lines>=16 && had_data && picture;
}
static inline int frf_pi5_p58_choose_native(int pi4_decision,
           int surface,unsigned rtg_was_displayed,unsigned native_run,
           int native_active,int display_lines,int had_data,int picture,
           unsigned requested){
    const int qualified=frf_pi5_p58_native_qualified(native_active,
                                      display_lines,had_data,picture);
    /* P96 unblank request wins, even if its descriptor has yet to arrive. */
    if(requested==2u)return 0;
    /* After first RTG desktop, do not switch to a black framebuffer
     * merely because P96 temporarily hid its HVS display list. */
    if(rtg_was_displayed&&!native_run&&!qualified)return 0;
    /* Before first Picasso96 RTG desktop, boot native Kickstart as before. */
    if(!surface)return 1;
    if(requested==1u&&(native_run||qualified))return 1;
    /* Once native is running, Pi4's arbiter decides if real P96 has
     * restored the desktop; a blank game frame must NOT revoke ownership. */
    return pi4_decision;
}
#endif
