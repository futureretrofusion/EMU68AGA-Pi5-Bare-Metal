/* SPDX-License-Identifier: MIT
 * P32 Pi5 AGA scanout - AGABOOT RTG Image SCALE INTEGER default.
 *
 * Match the Pi4 aga_hvs.c scale_mode=1, fit() algorithm for PAL:
 *   sw = crop_w * 520, sh = crop_h * 1000;
 *   first fit into HDMI visible area, then round the destination height
 *   DOWN to a whole multiple of Amiga source lines and recompute width
 *   from PAL aspect. Centre the result and black the surrounding borders.
 *
 * Default AGABOOT zoom crop=whole overscan 800x286, scale=integer.
 * Firmware CEA VIC19 remains 1280x720p50, independent of crop. RGB/BGR
 * mailbox order 0=BGR, 1=RGB retained. No guest CPU/audio/IRQ changes.
 */
#include <stdint.h>
#include <stddef.h>
#include "stormaga_pi5_video_blit.h"
#define AGA_W 800u
#define AGA_H 286u
#define MAX_W 4096u
typedef struct {
    uint32_t x,y,w,h;
} frf_integer_fit_t;
static __attribute__((unused)) frf_integer_fit_t frf_agaboot_integer_fit_p32(uint32_t display_w,uint32_t display_h) {
    const uint64_t sw=(uint64_t)AGA_W*520u;
    const uint64_t sh=(uint64_t)AGA_H*1000u;
    uint32_t target_w,target_h;
    if((uint64_t)display_w*sh <= (uint64_t)display_h*sw) {
        target_w=display_w;
        target_h=(uint32_t)((uint64_t)display_w*sh/sw);
    } else {
        target_h=display_h;
        target_w=(uint32_t)((uint64_t)display_h*sw/sh);
    }
    if(target_h>=AGA_H) {
        target_h=(target_h/AGA_H)*AGA_H;
        target_w=(uint32_t)((uint64_t)target_h*sw/sh);
    }
    if(target_w>display_w)target_w=display_w;
    if(target_h>display_h)target_h=display_h;
    if(!target_w)target_w=1;
    if(!target_h)target_h=1;
    return (frf_integer_fit_t){
        .x=(display_w-target_w)/2u,
        .y=(display_h-target_h)/2u,
        .w=target_w,.h=target_h
    };
}

/* P93: AGABoot guest->StormAGA display-control bridge, based on Pi4 R166
 * custom register $DFF1F2. CPU0 publishes atomic configuration words;
 * the native AGA renderer reads them per output frame.
 * NO RTG, HDMI firmware, audio, hotkey, IRQ, guest chipset or SDIO writes.
 * Support genuine options only: zoom 0/1/2, look 0/1/2, scale 0/1/2,
 * scanlines 0..4 (25% increments), optional border, position, brightness.
 * All unrecognised instructions MUST reach the original chipset/RTG path.
 */
static uint32_t p93_zoom=0u,p93_look=0u,p93_scale=0u,p93_scan=0u;
static uint32_t p93_border_x=0u,p93_border_y=0u,p93_brightness=0u;
static uint32_t p93_posx=0u,p93_posy=0u;
volatile uint32_t p93_agaboot_commands=0u,p93_agaboot_last=0u;
int stormaga_pi5_agaboot_write(uint16_t word){
    const uint32_t v=(uint32_t)word;
    uint32_t *param=0;uint32_t val=0;
    if((v&0xFFF0u)==0x5900u){param=&p93_zoom;val=v&7u;}
    else if((v&0xFFFCu)==0x5920u){param=&p93_look;val=v&3u;}
    else if((v&0xFFF8u)==0x5970u){param=&p93_scale;val=v&7u;}
    else if((v&0xFFF8u)==0x5980u){param=&p93_scan;val=v&7u;}
    else if((v&0xFFF0u)==0x59B0u){param=&p93_border_x;val=v&15u;}
    else if((v&0xFFF0u)==0x59C0u){param=&p93_border_y;val=v&15u;}
    else if((v&0xFFF8u)==0x59F0u){param=&p93_brightness;val=v&7u;}
    else if((v&0xFF00u)==0x5700u){param=&p93_posx;val=(uint32_t)(int32_t)(int8_t)(v&0xffu);}
    else if((v&0xFF00u)==0x5600u){param=&p93_posy;val=(uint32_t)(int32_t)(int8_t)(v&0xffu);}
    else return 0;
    __atomic_store_n(param,val,__ATOMIC_RELEASE);
    __atomic_store_n(&p93_agaboot_last,v,__ATOMIC_RELAXED);
    __atomic_add_fetch(&p93_agaboot_commands,1u,__ATOMIC_RELAXED);
    return 1;
}


/* P104 AGAStorm native OSD: menu labels, glyphs and control semantics
 * sourced from AGA-STORM 1.125 aga_hvs.c. This Pi5 port currently
 * implements display controls only; do NOT claim native screenshot/
 * save-state/CRT mask parity until those upstream subsystems are ported.
 * Separate from P81 ARM diagnostics; never uses HVS list hijack. */
static volatile uint32_t p104_agastorm_visible,p104_agastorm_row;
volatile uint32_t p104_agastorm_requests,p104_agastorm_commands;
static uint32_t p104_choice(uint32_t row) {
    switch(row) {
    case 0: return __atomic_load_n(&p93_scan,__ATOMIC_ACQUIRE);
    case 1: return __atomic_load_n(&p93_look,__ATOMIC_ACQUIRE);
    case 2: return __atomic_load_n(&p93_zoom,__ATOMIC_ACQUIRE);
    case 3: return __atomic_load_n(&p93_scale,__ATOMIC_ACQUIRE);
    case 4: return __atomic_load_n(&p93_brightness,__ATOMIC_ACQUIRE);
    default:return 0;
    }
}
unsigned stormaga_pi5_osd_p104_visible(void){
    return __atomic_load_n(&p104_agastorm_visible,__ATOMIC_ACQUIRE);
}
void stormaga_pi5_osd_p104_control(unsigned cmd){
    uint32_t open=stormaga_pi5_osd_p104_visible();
    if(cmd==1u){ /* CTRL + LALT + F12 */
        open^=1u;
        __atomic_store_n(&p104_agastorm_visible,open,__ATOMIC_RELEASE);
        __atomic_add_fetch(&p104_agastorm_requests,1u,__ATOMIC_RELAXED);
        return;
    }
    if(!open)return;
    uint32_t row=__atomic_load_n(&p104_agastorm_row,__ATOMIC_RELAXED);
    if(cmd==2u){__atomic_store_n(&p104_agastorm_row,(row+5u)%6u,__ATOMIC_RELEASE);return;}
    if(cmd==3u){__atomic_store_n(&p104_agastorm_row,(row+1u)%6u,__ATOMIC_RELEASE);return;}
    if(cmd==7u){__atomic_store_n(&p104_agastorm_visible,0u,__ATOMIC_RELEASE);return;}
    if(row==5u && (cmd==6u||cmd==5u)){
        __atomic_store_n(&p104_agastorm_visible,0u,__ATOMIC_RELEASE);return;
    }
    if(row>=5u||(cmd!=4u&&cmd!=5u&&cmd!=6u))return;
    const uint32_t limits[5]={4u,2u,2u,2u,4u};
    uint32_t n=p104_choice(row);
    const uint32_t max=limits[row];
    const int increase=cmd==5u||cmd==6u;
    n=increase ? (n>=max?0u:n+1u) : (n? n-1u:max);
    const uint16_t base[5]={0x5980u,0x5920u,0x5900u,0x5970u,0x59f0u};
    if(stormaga_pi5_agaboot_write((uint16_t)(base[row]|n)))
        __atomic_add_fetch(&p104_agastorm_commands,1u,__ATOMIC_RELAXED);
}
static inline void p104_ospixel(volatile uint8_t *b,uint32_t pitch,
      uint32_t w,uint32_t h,uint32_t depth,uint32_t order,
      unsigned x,unsigned y,uint8_t r,uint8_t g,uint8_t blue){
    if(x>=w||y>=h)return;
    const unsigned bpp=depth/8u;
    volatile uint8_t *p=b+(uintptr_t)y*pitch+(uintptr_t)x*bpp;
    if(depth==16u){
        uint16_t px=order==0u?
          (uint16_t)(((uint16_t)(r>>3)<<11)|((uint16_t)(g>>2)<<5)|(blue>>3)):
          (uint16_t)(((uint16_t)(blue>>3)<<11)|((uint16_t)(g>>2)<<5)|(r>>3));
        p[0]=(uint8_t)px;p[1]=(uint8_t)(px>>8u);
    }else{
        if(order==0u){p[0]=blue;p[1]=g;p[2]=r;}
        else{p[0]=r;p[1]=g;p[2]=blue;}
        p[3]=0u;
    }
}
static void p104_osrect(volatile uint8_t *b,uint32_t pitch,
    uint32_t w,uint32_t h,uint32_t depth,uint32_t order,
    unsigned x,unsigned y,unsigned rw,unsigned rh,unsigned color){
    for(unsigned yy=y;yy<y+rh&&yy<h;yy++)
      for(unsigned xx=x;xx<x+rw&&xx<w;xx++)
        p104_ospixel(b,pitch,w,h,depth,order,xx,yy,
           (uint8_t)(color>>16u),(uint8_t)(color>>8u),(uint8_t)color);
}
static const char osd_chars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ %:.-<>/()";
static const uint8_t osd_font[][7] = {
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},   /* 0 1 */
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E},   /* 2 3 */
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},   /* 4 5 */
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},   /* 6 7 */
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},   /* 8 9 */
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E},   /* A B */
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C},   /* C D */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10},   /* E F */
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, {0x11,0x11,0x11,0x1F,0x11,0x11,0x11},   /* G H */
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, {0x07,0x02,0x02,0x02,0x02,0x12,0x0C},   /* I J */
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},   /* K L */
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, {0x11,0x11,0x19,0x15,0x13,0x11,0x11},   /* M N */
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10},   /* O P */
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11},   /* Q R */
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},   /* S T */
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, {0x11,0x11,0x11,0x11,0x11,0x0A,0x04},   /* U V */
    {0x11,0x11,0x11,0x15,0x15,0x15,0x0A}, {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11},   /* W X */
    {0x11,0x11,0x11,0x0A,0x04,0x04,0x04}, {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F},   /* Y Z */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, {0x18,0x19,0x02,0x04,0x08,0x13,0x03},   /* space % */
    {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}, {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C},   /* : . */
    {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, {0x02,0x04,0x08,0x10,0x08,0x04,0x02},   /* - < */
    {0x08,0x04,0x02,0x01,0x02,0x04,0x08}, {0x00,0x01,0x02,0x04,0x08,0x10,0x00},   /* > / */
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02}, {0x08,0x04,0x02,0x02,0x02,0x04,0x08},   /* ( ) */
};


static unsigned p104_glyph(char c){
    if(c>='a'&&c<='z')c=(char)(c-32);
    for(unsigned i=0;osd_chars[i];i++)if(osd_chars[i]==c)return i;
    return 36u;
}
static void p104_ostext(volatile uint8_t *b,uint32_t pitch,
    uint32_t w,uint32_t h,uint32_t depth,uint32_t order,
    unsigned x,unsigned y,const char *s,unsigned color){
    for(;*s && x+9u<w;s++,x+=12u){
        const uint8_t *g=osd_font[p104_glyph(*s)];
        for(unsigned row=0;row<7u;row++)
          for(unsigned col=0;col<5u;col++)
            if(g[row]&(0x10u>>col))
                p104_osrect(b,pitch,w,h,depth,order,x+2u*col,y+2u*row,
                           2u,2u,color);
    }
}
static void p104_osd_render(volatile uint8_t *buf,uint32_t pitch,
    uint32_t w,uint32_t h,uint32_t depth,uint32_t order){
    if(!stormaga_pi5_osd_p104_visible()||w<640u||h<360u)return;
    const unsigned x=(w-560u)/2u,y=(h-254u)/2u;
    p104_osrect(buf,pitch,w,h,depth,order,x,y,560u,254u,0x071523u);
    p104_osrect(buf,pitch,w,h,depth,order,x,y,560u,3u,0x37b7dfu);
    p104_ostext(buf,pitch,w,h,depth,order,x+16u,y+12u,
                "AGASTORM 1.125  PI5 VIDEO",0xeffaffu);
    p104_ostext(buf,pitch,w,h,depth,order,x+16u,y+36u,
                "CTRL LALT F12   ARROWS   ENTER   ESC",0x95c4d4u);
    const char *labels[6]={"SCANLINES","LOOK","SIZE","SCALE","BRIGHTNESS","CLOSE"};
    static const char *const scan_names[5]={"OFF","25%","50%","75%","100%"};
    static const char *const look_names[3]={"SHARP","SMOOTH","TV"};
    static const char *const size_names[3]={"FULL","720X272","640X256"};
    static const char *const scale_names[3]={"4:3","INTEGER","FILL"};
    static const char *const light_names[5]={"100%","110%","120%","135%","150%"};
    const unsigned sel=__atomic_load_n(&p104_agastorm_row,__ATOMIC_ACQUIRE)%6u;
    for(unsigned row=0;row<6u;row++){
        const unsigned ry=y+67u+row*28u;
        if(row==sel)
            p104_osrect(buf,pitch,w,h,depth,order,x+12u,ry-3u,
                       536u,25u,0x17506cu);
        p104_ostext(buf,pitch,w,h,depth,order,x+22u,ry,
                    row==sel?">":" ",0xffd86au);
        p104_ostext(buf,pitch,w,h,depth,order,x+44u,ry,
                    labels[row],0xe7f3ffu);
        unsigned n=p104_choice(row);
        const char *val=row==0u?scan_names[n<=4u?n:0u]:
                        row==1u?look_names[n<=2u?n:0u]:
                        row==2u?size_names[n<=2u?n:0u]:
                        row==3u?scale_names[n<=2u?n:0u]:
                        row==4u?light_names[n<=4u?n:0u]:"";
        p104_ostext(buf,pitch,w,h,depth,order,x+350u,ry,val,0x8be0ffu);
    }
}

/* Physical output can have a DIFFERENT aspect from the native RGB565
 * surface. VideoCore5.card's 720x576 scanout plane is stretched by HVS to
 * the HDMI 1280x720 canvas; compensate BEFORE writing pixels to the plane.
 * CPU2/CPU3 firmware native renderers call the traditional wrapper below
 * with matching physical and visible extents. Never touch RTG planes. */
int stormaga_pi5_video_blit_calibrated(volatile void *dst,uint32_t dst_bytes,
    uint32_t pitch,uint32_t width,uint32_t height,
    uint32_t depth,uint32_t order,const uint32_t *argb,
    uint32_t display_width,uint32_t display_height)
{
    if(!dst||!argb||(depth!=16u&&depth!=32u)||
       (order!=0u&&order!=1u)||
       !display_width||!display_height||
       width<640u||height<AGA_H*2u||
       width>MAX_W||height>2160u)return -1;
    const uint32_t bpp=depth/8u;
    if(pitch<width*bpp || pitch%bpp ||
       (uint64_t)pitch*height>dst_bytes)return -2;
    /* Crop presets match the actual working Pi4 aga_hvs.c AGABoot code.
     * Unimplemented auto/custom crop modes deliberately fall back to FULL.
     */
    const uint32_t zoom=__atomic_load_n(&p93_zoom,__ATOMIC_ACQUIRE);
    const uint32_t scale=__atomic_load_n(&p93_scale,__ATOMIC_ACQUIRE);
    const uint32_t look=__atomic_load_n(&p93_look,__ATOMIC_ACQUIRE);
    const uint32_t scan=__atomic_load_n(&p93_scan,__ATOMIC_ACQUIRE);
    const uint32_t bright=__atomic_load_n(&p93_brightness,__ATOMIC_ACQUIRE);
    const uint32_t bx=__atomic_load_n(&p93_border_x,__ATOMIC_ACQUIRE);
    const uint32_t by=__atomic_load_n(&p93_border_y,__ATOMIC_ACQUIRE);
    int cx=(zoom==1u)?40:(zoom==2u)?80:0;
    int cy=(zoom==1u)?7:(zoom==2u)?15:0;
    const uint32_t cw=(zoom==1u)?720u:(zoom==2u)?640u:AGA_W;
    const uint32_t ch=(zoom==1u)?272u:(zoom==2u)?256u:AGA_H;
    cx-=(int32_t)__atomic_load_n(&p93_posx,__ATOMIC_ACQUIRE);
    cy-=(int32_t)__atomic_load_n(&p93_posy,__ATOMIC_ACQUIRE);
    if(cx<0)cx=0;
    if(cy<0)cy=0;
    if((uint32_t)cx>AGA_W-cw)cx=(int)(AGA_W-cw);
    if((uint32_t)cy>AGA_H-ch)cy=(int)(AGA_H-ch);
    const uint32_t aw=width-width*(bx>10u?10u:bx)/100u;
    const uint32_t ah=height-height*(by>10u?10u:by)/100u;
    frf_integer_fit_t dstrect={.x=0u,.y=0u,.w=aw,.h=ah};
    if(scale!=2u) {
        /* Donor Pi4 1.125: PAL source aspect is crop_w*520:crop_h*1000,
         * scale 3 = 5:4 pixel aspect, 4..7 predefined wide formats.
         * The VideoCore5 720x576 image is subsequently re-scaled to
         * the 1280x720 HDMI output: destination buffer coordinates MUST
         * be corrected by (width/display_width)*(display_height/height)
         * to make displayed pixels match the requested aspect.
         * For direct CPU3 1280x720 buffers these factors cancel. */
        static const uint8_t shapes[8][2]={
           {0u,0u},{0u,0u},{0u,0u},{0u,0u},
           {16u,9u},{16u,10u},{21u,9u},{32u,9u}};
        uint64_t sw=(uint64_t)cw*(scale==3u?500u:520u);
        uint64_t sh=(uint64_t)ch*1000u;
        if(scale>=4u && scale<=7u){
            sw=shapes[scale][0];sh=shapes[scale][1];
        }
        sw*=width;sw*=display_height;
        sh*=height;sh*=display_width;
        if((uint64_t)aw*sh <= (uint64_t)ah*sw){
            dstrect.w=aw;
            dstrect.h=(uint32_t)((uint64_t)aw*sh/sw);
        }else{
            dstrect.h=ah;
            dstrect.w=(uint32_t)((uint64_t)ah*sw/sh);
        }
        if(scale==1u && dstrect.h>=ch){
            dstrect.h=(dstrect.h/ch)*ch;
            dstrect.w=(uint32_t)((uint64_t)dstrect.h*sw/sh);
        }
    }
    if(dstrect.w>aw)dstrect.w=aw;
    if(dstrect.h>ah)dstrect.h=ah;
    if(!dstrect.w)dstrect.w=1u;
    if(!dstrect.h)dstrect.h=1u;
    dstrect.x=(width-dstrect.w)/2u;
    dstrect.y=(height-dstrect.h)/2u;
    uint16_t xmap[MAX_W];
    for(uint32_t x=0;x<dstrect.w;x++)
        xmap[x]=(uint16_t)((uint32_t)cx+(uint64_t)x*cw/dstrect.w);
    volatile uint8_t *out=(volatile uint8_t*)dst;
    const volatile uint8_t *src=(const volatile uint8_t*)(const void*)argb;
    for(uint32_t y=0;y<height;y++) {
        volatile uint8_t *row=out+(uintptr_t)y*pitch;
        if(y<dstrect.y||y>=dstrect.y+dstrect.h) {
            for(uint32_t x=0;x<width*bpp;x++)row[x]=0;
            continue;
        }
        /* Side borders must be cleared every frame, not just during POST.
         * This avoids leftover Workbench UI on zoom/scaling transitions. */
        for(uint32_t x=0;x<dstrect.x*bpp;x++)row[x]=0;
        for(uint32_t x=(dstrect.x+dstrect.w)*bpp;x<width*bpp;x++)row[x]=0;
        const uint32_t cypos=y-dstrect.y;
        const uint32_t sy=(uint32_t)cy+(uint32_t)((uint64_t)cypos*ch/dstrect.h);
        const uint32_t nextsy=(uint32_t)((uint64_t)(cypos+1u)*ch/dstrect.h);
        /* Pi4 uses last pixel row of each source line as scanline mask.
         * Disable when fewer than two target rows per source line. */
        const unsigned scanline=scan!=0u && dstrect.h>=2u*ch &&
             (nextsy != (uint32_t)((uint64_t)cypos*ch/dstrect.h));
        const uint32_t dark=scanline ? 100u-(scan>4u?4u:scan)*25u:100u;
        const uint32_t light=bright==1u?110u:bright==2u?120u:
                             bright==3u?135u:bright==4u?150u:100u;
        const volatile uint8_t *line=src+(uintptr_t)sy*AGA_W*4u;
        for(uint32_t x=0;x<dstrect.w;x++) {
            const uintptr_t i=(uintptr_t)xmap[x]*4u;
            const uintptr_t j=(uintptr_t)(dstrect.x+x)*bpp;
            uint32_t rr=line[i+1u],gg=line[i+2u],bb=line[i+3u];
            /* Look 0 SHARP preserves P49 nearest pixels; SMOOTH and TV
             * use bounded horizontal neighbour filtering, no extra DMA. */
            if(look==1u || look==2u){
                const uint32_t srcx=xmap[x];
                const uintptr_t ni=(uintptr_t)(srcx+1u<AGA_W?srcx+1u:srcx)*4u;
                if(look==1u){
                    rr=(rr+line[ni+1u])/2u;
                    gg=(gg+line[ni+2u])/2u;
                    bb=(bb+line[ni+3u])/2u;
                }else{
                    rr=(rr*3u+line[ni+1u])/4u;
                    gg=(gg*3u+line[ni+2u])/4u;
                    bb=(bb*3u+line[ni+3u])/4u;
                }
            }
            if(scanline || bright) {
                const uint32_t factor=dark*light;
                rr=rr*factor/10000u;gg=gg*factor/10000u;
                bb=bb*factor/10000u;
                if(rr>255u)rr=255u;
                if(gg>255u)gg=255u;
                if(bb>255u)bb=255u;
            }
            const uint8_t r=(uint8_t)rr,g=(uint8_t)gg,b=(uint8_t)bb;
            if(depth==32u) {
                if(order==0u){row[j]=b;row[j+1]=g;row[j+2]=r;}
                else {row[j]=r;row[j+1]=g;row[j+2]=b;}
                row[j+3]=0u;
            } else {
                const uint16_t v=order==0u ?
                    (uint16_t)(((uint16_t)(r>>3)<<11)|
                     ((uint16_t)(g>>2)<<5)|(b>>3)) :
                    (uint16_t)(((uint16_t)(b>>3)<<11)|
                     ((uint16_t)(g>>2)<<5)|(r>>3));
                row[j]=(uint8_t)v;row[j+1]=(uint8_t)(v>>8);
            }
        }
    }
    p104_osd_render((volatile uint8_t*)dst,pitch,width,height,depth,order);
    return 0;
}
/* Source-compatible scaler wrapper for native firmware framebuffer and P69.
 * Their canvas and native buffer are both 1280x720, so no correction.
 */
int stormaga_pi5_video_blit(volatile void *dst,uint32_t dst_bytes,
    uint32_t pitch,uint32_t width,uint32_t height,
    uint32_t depth,uint32_t order,const uint32_t *argb){
    return stormaga_pi5_video_blit_calibrated(dst,dst_bytes,pitch,width,height,
                            depth,order,argb,width,height);
}
