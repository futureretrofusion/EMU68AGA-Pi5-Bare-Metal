/* SPDX-License-Identifier: MIT
 * Experimental BCM2712 firmware framebuffer console for Pi5 ONLY.
 *
 * The Pi5 firmware may refuse framebuffer allocation or return a 16-bpp
 * buffer even if config.txt requests 32-bpp. This driver only uses the
 * boot firmware's existing scanout; no RP1 or VC4/HVS registers are written.
 *
 * Mailbox MMIO: BCM2712 @ 0x107c013880 (Linux bcm2712.dtsi).
 * Mailbox property tags: Raspberry Pi firmware property interface.
 */
#include "../hwtest/display.h"
#include <stdint.h>
#include <stddef.h>
#include "be_fingerprint_v61.h"

#define MBOX_BASE UINT64_C(0x107c013880)
#define MBOX0_READ 0x00u
#define MBOX0_STATUS 0x18u
#define MBOX1_WRITE 0x20u
#define MBOX1_STATUS 0x38u
#define MBOX_FULL UINT32_C(0x80000000)
#define MBOX_EMPTY UINT32_C(0x40000000)
#define PROPERTY_CHANNEL 8u
#define MBOX_OK UINT32_C(0x80000000)
#define GET_FB UINT32_C(0x00040001)
#define GET_PHYS UINT32_C(0x00040003)
#define GET_DEPTH UINT32_C(0x00040005)
#define GET_ORDER UINT32_C(0x00040006)
#define GET_PITCH UINT32_C(0x00040008)
#define MAX_FB_BYTES UINT32_C(0x02800000)
#define MAILBOX_SPINS 3000000u
#define CHAR_SCALE 2u
#define ROW_HEIGHT 22u
#define FIRST_ROW 110u

static struct pi5_hdmi_fb screen;
static unsigned last_stage;
static uint8_t *pixels;
static volatile uint32_t property[16] __attribute__((aligned(64)));

static uint32_t mmio32(uint32_t off) {
    return *(volatile uint32_t *)(uintptr_t)(MBOX_BASE+(uint64_t)off);
}
static void put32(uint32_t off,uint32_t val) {
    *(volatile uint32_t *)(uintptr_t)(MBOX_BASE+(uint64_t)off)=val;
}
static void barrier(void) {
    __asm__ volatile("dsb sy" ::: "memory");
}

/* Firmware HDMI is a bus master. DSB alone does NOT publish CPU cache
 * contents. Flush only modified rows to Point of Coherency when the
 * framebuffer may be cacheable before EL1 MMU activation. Once the MMU is
 * enabled the pixels are mapped as Normal Non-Cacheable; the same explicit
 * flush remains safe and keeps behaviour consistent across firmware.
 */
static void framebuffer_publish_rows(uint32_t first,uint32_t last) {
    if(!screen.enabled || !pixels || first>=screen.height) return;
    if(last>screen.height) last=screen.height;
    if(last<=first) return;
    uintptr_t ctr=0u;
    __asm__ volatile("mrs %0,ctr_el0" : "=r"(ctr));
    const uintptr_t dline=(uintptr_t)4u << ((ctr>>16)&15u);
    if(dline==0u || dline>2048u) return;
    const uintptr_t start=(uintptr_t)pixels+(uintptr_t)first*screen.pitch;
    const uintptr_t finish=(uintptr_t)pixels+(uintptr_t)last*screen.pitch;
    __asm__ volatile("dsb sy" ::: "memory");
    for(uintptr_t addr=start&~(dline-1u);addr<finish;addr+=dline)
        __asm__ volatile("dc cvac,%0"::"r"(addr):"memory");
    __asm__ volatile("dsb sy" ::: "memory");
}
static int mailbox_call(void) {
    const uintptr_t p=(uintptr_t)property;
    if((p&15u)!=0u || p>=UINT64_C(0x40000000)) return -1;
    const uint32_t request=((uint32_t)p&~15u)|PROPERTY_CHANNEL;
    /* Pre-EL1-MMU boot path: firmware supplied physical 1:1 VA,
     * caches normally off. Clean to PoC in case data cache was on.
     */
    barrier();
    uintptr_t start=p&~(uintptr_t)63u;
    for(uintptr_t a=start;a<p+sizeof(property);a+=64u)
        __asm__ volatile("dc cvac,%0"::"r"(a):"memory");
    barrier();
    uint32_t n=MAILBOX_SPINS;
    while(n-- && (mmio32(MBOX1_STATUS)&MBOX_FULL)) {}
    if(n==UINT32_MAX) return -2;
    put32(MBOX1_WRITE,request);
    n=MAILBOX_SPINS;
    while(n--) {
        if(mmio32(MBOX0_STATUS)&MBOX_EMPTY) continue;
        const uint32_t reply=mmio32(MBOX0_READ);
        if(reply==request) {
            barrier();
            for(uintptr_t a=start;a<p+sizeof(property);a+=64u)
                __asm__ volatile("dc ivac,%0"::"r"(a):"memory");
            barrier();
            return property[1]==MBOX_OK ? 0 : -4;
        }
    }
    return -3;
}

static int query(uint32_t tag,uint32_t values,uint32_t *a,uint32_t *b) {
    if(values!=1u && values!=2u) return -1;
    property[0]= (uint32_t)(6u+values)*4u;
    property[1]=0;
    property[2]=tag;
    property[3]=values*4u;
    property[4]=0;
    property[5]=0;
    property[6]=0;
    property[7]=0;
    if(mailbox_call()!=0 || !(property[4]&MBOX_OK) ||
       (property[4]&0xffffu)<values*4u) return -2;
    if(a)*a=property[5];
    if(b)*b=values==2u?property[6]:0;
    return 0;
}
static int alloc_buffer(uint32_t *base,uint32_t *size) {
    property[0]=32u;
    property[1]=0;
    property[2]=GET_FB;
    property[3]=8u;
    property[4]=4u;
    property[5]=4096u;
    property[6]=0u;
    property[7]=0u;
    if(mailbox_call()!=0 || !(property[4]&MBOX_OK) ||
       (property[4]&0xffffu)<8u) return -1;
    *base=property[5];
    *size=property[6];
    return 0;
}

static uint32_t rgb(uint8_t r,uint8_t g,uint8_t b) {
    if(screen.order==0u) { const uint8_t tmp=r;r=b;b=tmp; }
    if(screen.depth==16u) {
        return (((uint32_t)r>>3)<<11)|(((uint32_t)g>>2)<<5)|((uint32_t)b>>3);
    }
    return ((uint32_t)r<<16)|((uint32_t)g<<8)|(uint32_t)b;
}
static void pixel(uint32_t x,uint32_t y,uint32_t color) {
    if(!screen.enabled || x>=screen.width || y>=screen.height) return;
    uint8_t *where=pixels+(uintptr_t)y*screen.pitch+
                   (uintptr_t)x*(screen.depth/8u);
    if(screen.depth==16u) {
        *(volatile uint16_t *)(void*)where=(uint16_t)color;
    } else {
        *(volatile uint32_t *)(void*)where=color;
    }
}
static void rect(uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint32_t color) {
    if(!screen.enabled || x>=screen.width || y>=screen.height) return;
    if(w>screen.width-x) w=screen.width-x;
    if(h>screen.height-y) h=screen.height-y;
    for(uint32_t yy=y;yy<y+h;yy++)
        for(uint32_t xx=x;xx<x+w;xx++) pixel(xx,yy,color);
}
#define G(a,b,c,d,e,f,g) do { \
    out[0]=(a);out[1]=(b);out[2]=(c);out[3]=(d); \
    out[4]=(e);out[5]=(f);out[6]=(g); } while(0)
/* Original 5x7 uppercase glyphs, each row stored in the low five bits. */
static void glyph(char c,uint8_t out[7]) {
    for(unsigned n=0;n<7;n++) out[n]=0;
    if(c>='a'&&c<='z') c=(char)(c-('a'-'A'));
    switch(c) {
    case 'A': G(14,17,17,31,17,17,17);break;
    case 'B': G(30,17,17,30,17,17,30);break;
    case 'C': G(14,17,16,16,16,17,14);break;
    case 'D': G(30,17,17,17,17,17,30);break;
    case 'E': G(31,16,16,30,16,16,31);break;
    case 'F': G(31,16,16,30,16,16,16);break;
    case 'G': G(14,17,16,23,17,17,14);break;
    case 'H': G(17,17,17,31,17,17,17);break;
    case 'I': G(14,4,4,4,4,4,14);break;
    case 'J': G(7,2,2,2,18,18,12);break;
    case 'K': G(17,18,20,24,20,18,17);break;
    case 'L': G(16,16,16,16,16,16,31);break;
    case 'M': G(17,27,21,21,17,17,17);break;
    case 'N': G(17,25,21,19,17,17,17);break;
    case 'O': G(14,17,17,17,17,17,14);break;
    case 'P': G(30,17,17,30,16,16,16);break;
    case 'Q': G(14,17,17,17,21,18,13);break;
    case 'R': G(30,17,17,30,20,18,17);break;
    case 'S': G(15,16,16,14,1,1,30);break;
    case 'T': G(31,4,4,4,4,4,4);break;
    case 'U': G(17,17,17,17,17,17,14);break;
    case 'V': G(17,17,17,17,17,10,4);break;
    case 'W': G(17,17,17,21,21,21,10);break;
    case 'X': G(17,17,10,4,10,17,17);break;
    case 'Y': G(17,17,10,4,4,4,4);break;
    case 'Z': G(31,1,2,4,8,16,31);break;
    case '0': G(14,17,19,21,25,17,14);break;
    case '1': G(4,12,4,4,4,4,14);break;
    case '2': G(14,17,1,2,4,8,31);break;
    case '3': G(30,1,1,6,1,1,30);break;
    case '4': G(2,6,10,18,31,2,2);break;
    case '5': G(31,16,16,30,1,1,30);break;
    case '6': G(14,16,16,30,17,17,14);break;
    case '7': G(31,1,2,4,8,8,8);break;
    case '8': G(14,17,17,14,17,17,14);break;
    case '9': G(14,17,17,15,1,1,14);break;
    case ':': G(0,4,4,0,4,4,0);break;
    case '.': G(0,0,0,0,0,12,12);break;
    case '-': G(0,0,0,31,0,0,0);break;
    case '/': G(1,1,2,4,8,16,16);break;
    case '+': G(0,4,4,31,4,4,0);break;
    case '=': G(0,31,0,31,0,0,0);break;
    case '_': G(0,0,0,0,0,0,31);break;
    case '#': G(10,10,31,10,31,10,10);break;
    case '?': G(14,17,1,2,4,0,4);break;
    case '!': G(4,4,4,4,4,0,4);break;
    case '(': G(2,4,8,8,8,4,2);break;
    case ')': G(8,4,2,2,2,4,8);break;
    case '[': G(14,8,8,8,8,8,14);break;
    case ']': G(14,2,2,2,2,2,14);break;
    case ' ': break;
    default:G(31,17,2,4,4,0,4);break;
    }
}
static void write_glyph(uint32_t x,uint32_t y,char c,uint32_t color,
                        uint32_t scale) {
    uint8_t bits[7];
    glyph(c,bits);
    for(uint32_t row=0;row<7;row++) {
        for(uint32_t col=0;col<5;col++) {
            if(bits[row]&(1u<<(4u-col)))
                rect(x+col*scale,y+row*scale,scale,scale,color);
        }
    }
}
static void write_text(uint32_t x,uint32_t y,const char *str,
                       uint32_t color,uint32_t scale) {
    if(!str) return;
    const uint32_t cell=6u*scale;
    while(*str && x+cell<screen.width) {
        write_glyph(x,y,*str++,color,scale);
        x+=cell;
    }
}
static void header(void) {
    if(!screen.enabled) return;
    /* Initial firmware scanout needn't clear 40MiB of video RAM before
     * displaying useful evidence. Only initialise top rows of the log.
     */
    /* V93: never clear 430 rows before the very first text/checkpoint.
     * Firmware scanout may cease being writable across some region.
     * Commit a tiny 64x24 rectangle immediately as a framebuffer probe. */
    rect(16u,8u,64u,24u,rgb(255,0,255));
    framebuffer_publish_rows(8u,32u);
    /* No full-screen clear: only paint the top 84px in four segments,
     * publishing each part immediately; later logging paints its own row. */
    for(uint32_t y=0u;y<84u;y+=21u) {
        rect(0u,y,screen.width,21u,rgb(18,34,63));
        framebuffer_publish_rows(y,y+21u);
    }
    rect(0u,89u,screen.width,3u,rgb(45,173,233));
    framebuffer_publish_rows(89u,92u);
    /* Early boot identity is painted before any BE switch.
     * The prefix is SHA-256 of the independently built BE payload,
     * NOT the self-referential hash of this enclosing raw boot image.
     */
    write_text(16u,15u,"FRF PI5 EMU68 V1.15",rgb(238,244,255),
               screen.width<480u?2u:3u);
    char boot_id[]="AGA119 SYSINFO | BE SHA8: XXXXXXXX";
    static const char digs[]="0123456789ABCDEF";
    const uint32_t prefix=(uint32_t)(FRF_BE_FINGERPRINT_SHA256_HIGH64>>32);
    for(unsigned i=0;i<8u;i++)boot_id[26u+i]=digs[(prefix>>(28u-4u*i))&15u];
    write_text(17u,60u,boot_id,rgb(117,207,255),2u);
    framebuffer_publish_rows(0u,94u);
}


/* v92 persists a non-text milestone trace at top of firmware scanout.
 * Ten 20px-wide blocks (0..9) are painted progressively left to right;
 * previous ones remain, independent of the log scroll, glyph renderer,
 * guest ROM or frame compositor. This is diagnostic, not a JIT fix. */
void pi5_hdmi_checkpoint_v115(unsigned step) {
    if(!screen.enabled || screen.width<320u || step>=10u)return;
    const uint32_t x=20u+step*27u;
    const uint32_t v=(step&1u)?rgb(246,208,48):rgb(47,235,134);
    rect(x,72u,23u,14u,v);
    framebuffer_publish_rows(72u,86u);
}
int pi5_hdmi_init(void) {
    uint32_t b=0,size=0,w=0,h=0,pitch=0,depth=0,order=0;
    screen.enabled=0;
    pixels=0;
    if(alloc_buffer(&b,&size)!=0 ||
       query(GET_PHYS,2,&w,&h)!=0 ||
       query(GET_DEPTH,1,&depth,0)!=0 ||
       query(GET_PITCH,1,&pitch,0)!=0 ||
       query(GET_ORDER,1,&order,0)!=0) return -1;
    /* The legacy property interface returns a GPU bus alias. On this
     * exploratory Pi5 path only framebuffer addresses in low 1GiB RAM
     * are accepted, excluding the 0..2MiB kernel/firmware reserve.
     * Reject all unknown mappings instead of blindly scribbling memory.
     */
    uintptr_t addr=(uintptr_t)(b&UINT32_C(0x3fffffff));
    uint32_t bpp=depth==16u?2u:depth==32u?4u:0u;
    if(!bpp || !w || !h || w>4096u || h>2160u ||
       w<320u || h<240u || (order!=0u && order!=1u) ||
       size==0u || size>MAX_FB_BYTES ||
       (addr&15u)!=0u || addr<UINT32_C(0x00200000) ||
       addr>=UINT32_C(0x40000000) ||
       (uint64_t)addr+size>UINT64_C(0x40000000) ||
       pitch<(uint64_t)w*bpp || (pitch%bpp)!=0u ||
       (uint64_t)pitch*h>size)
        return -2;
    /* Pi5 Emu68 binary is 7MiB at 0x80000. Legacy firmware mailbox
     * GPU bus alias may be any low-RAM PA: reject aliasing the kernel,
     * embedded BE translator or LE/BE stacks before drawing any pixel.
     */
    extern char __image_start[],__image_end[];
    const uintptr_t begin=(uintptr_t)__image_start;
    const uintptr_t end=(uintptr_t)__image_end;
    if(addr<end && (uintptr_t)addr+size>begin) return -3;
    screen.phys=addr;
    screen.size=size;
    screen.width=w;
    screen.height=h;
    screen.pitch=pitch;
    screen.depth=depth;
    screen.order=order;
    screen.cursor_row=0u;
    pixels=(uint8_t*)addr;
    screen.enabled=1;
    /* Highly visible, immediate probe: colored bar at y=0..16.
     * This is drawn before header() and independent of glyph drawing. */
    rect(16u,106u,96u,4u,rgb(255,0,255));
    framebuffer_publish_rows(106u,110u);
    header();
    pi5_hdmi_stage(0u);
    pi5_hdmi_line("PASS: HDMI FRAMEBUFFER DETECTED");
    pi5_hdmi_checkpoint_v115(0u);
    return 0;
}
const struct pi5_hdmi_fb *pi5_hdmi_state(void) { return &screen; }
void pi5_hdmi_fill(uint8_t r,uint8_t g,uint8_t b) {
    if(!screen.enabled) return;
    rect(0,0,screen.width,screen.height,rgb(r,g,b));
}
static int pi5_compact_failure_v61;
/* One-shot diagnostic page: smaller 14px glyphs at 16px pitch so a
 * 720p screen fits complete 16-entry bus history, D/A registers,
 * root cause and the final FAIL text without wrapping/clearing.
 */
/* v1.01: clear and reserve log area for JUST the actionable fault
 * registers. Older verbose reports hid the new fields via row overflow.
 * Called only after the permanent BE runtime has aborted. */
void pi5_hdmi_fault_mode_v115(void) {
    if(!screen.enabled)return;
    pi5_compact_failure_v61=1;
    screen.cursor_row=0;
    rect(0u,FIRST_ROW,screen.width,screen.height-FIRST_ROW,rgb(10,17,31));
    framebuffer_publish_rows(FIRST_ROW,screen.height);
}
void pi5_hdmi_diagnostic_mode_v61(void) {
    if(!screen.enabled)return;
    pi5_compact_failure_v61=1;
    screen.cursor_row=0;
    /* Keep any earlier text and progress evidence on screen.
     * Do not clear existing log when switching to compact mode. */
}
void pi5_hdmi_line(const char *message) {
    if(!screen.enabled || !message) return;
    const uint32_t scale=pi5_compact_failure_v61?2u:
                          (screen.width>=960u?3u:CHAR_SCALE);
    const uint32_t row_height=pi5_compact_failure_v61?16u:
                              (scale==3u?29u:ROW_HEIGHT);
    const uint32_t rows=(screen.height>FIRST_ROW+row_height)?
        (screen.height-FIRST_ROW-row_height)/row_height:0u;
    if(!rows) return;
    if(screen.cursor_row>=rows) {
        rect(0,FIRST_ROW,screen.width,screen.height-FIRST_ROW,rgb(10,17,31));
        screen.cursor_row=0;
    }
    const uint32_t row=screen.cursor_row++;
    const uint32_t y=FIRST_ROW+row*row_height;
    const int fail=message[0]=='F'&&message[1]=='A'&&message[2]=='I'&&message[3]=='L';
    const int pass=message[0]=='P'&&message[1]=='A'&&message[2]=='S'&&message[3]=='S';
    const uint32_t fg=fail?rgb(255,168,175):pass?rgb(124,255,182):rgb(220,231,245);
    const uint32_t bar=fail?rgb(163,44,66):pass?rgb(24,128,75):rgb(51,94,145);
    rect(16u,y,5u,scale*7u,bar);
    write_text(29u,y,message,fg,scale);
    framebuffer_publish_rows(y,y+row_height);
}
/* Paint the stage IN THE EXISTING header, not just the scrolling log.
 * In particular an abort during the first uart_write or EL transition
 * still leaves the last completed stage legible in the top-right.
 */
void pi5_hdmi_stage(unsigned stage) {
    if(!screen.enabled || screen.width<320u) return;
    if(stage>9u) stage=9u;
    last_stage=stage;
    const uint32_t x=screen.width-110u;
    const uint32_t background=stage==9u?rgb(10,92,55):
                               stage==6u?rgb(133,72,18):
                                         rgb(26,64,105);
    rect(x,4u,105u,82u,background);
    write_text(x+8u,9u,"STEP",rgb(241,246,255),2u);
    write_glyph(x+52u,21u,(char)('0'+stage),rgb(255,255,255),8u);
    rect(0u,94u,screen.width,11u,
         stage==9u?rgb(33,202,101):
         stage==6u?rgb(255,167,46):rgb(48,144,225));
    framebuffer_publish_rows(0u,106u);
}

void pi5_hdmi_failed(void) {
    if(!screen.enabled || screen.width<320u) return;
    const uint32_t x=screen.width-110u;
    rect(x,4u,105u,82u,rgb(167,35,55));
    write_text(x+8u,9u,"FAIL",rgb(255,245,245),2u);
    write_glyph(x+52u,21u,(char)('0'+last_stage),
                rgb(255,255,255),8u);
    rect(0u,94u,screen.width,11u,rgb(245,60,63));
    framebuffer_publish_rows(0u,106u);
}
void pi5_hdmi_hex(const char *label,uint64_t value) {
    char line[80];
    static const char digits[]="0123456789ABCDEF";
    size_t len=0;
    if(label) {
        for(size_t i=0;label[i] && len<55u;i++) line[len++]=label[i];
    }
    if(len<59u) line[len++]=' ';
    line[len++]='0'; line[len++]='x';
    for(unsigned i=0;i<16u;i++)
        line[len++]=digits[(value>>(60u-4u*i))&15u];
    line[len]=0;
    pi5_hdmi_line(line);
}
#ifdef PI5_TEST_CONSOLE
int pi5_hdmi_attach_test(void *base,uint32_t width,uint32_t height,
                         uint32_t pitch,uint32_t depth) {
    if(!base || width<320 || height<240 || (depth!=16u && depth!=32u) ||
       pitch<width*(depth/8u)) return -1;
    pixels=base;
    screen.phys=(uintptr_t)base;
    screen.size=pitch*height;
    screen.width=width;
    screen.height=height;
    screen.pitch=pitch;
    screen.depth=depth;
    screen.order=1u;
    screen.cursor_row=0;
    screen.enabled=1;
    header();
    return 0;
}
#endif

/* Fixed live execution HUD at right of HDMI framebuffer.
 * Works without UART and does not scroll with diagnostic text.
 * code==0xffffffff means BE call in progress. Other codes are
 * actual BE gate return values. Paint AFTER boot stage 9 only.
 */
void pi5_hdmi_live_hud(uint32_t slice,uint32_t pc,uint32_t insns,
                       uint32_t frames,uint32_t code) {
    if(!screen.enabled || screen.width<640u || screen.height<420u)
        return;
    const uint32_t x=screen.width-310u;
    const uint32_t y=112u;
    const uint32_t fg=rgb(232,244,255);
    const uint32_t bg=rgb(11,32,52);
    rect(x,y,306u,175u,bg);
    char txt[64];
    static const char hexes[]="0123456789ABCDEF";
    const uint32_t values[5]={slice,pc,insns,frames,code};
    const char *names[5]={"SLICE","GUEST PC","68K INSNS","AGA FRAMES","RETURN"};
    for(unsigned n=0;n<5u;n++){
        unsigned pos=0;
        const char *src=names[n];
        while(*src && pos<16u)txt[pos++]=*src++;
        txt[pos++]=' ';
        const uint32_t v=values[n];
        for(unsigned j=0;j<8u;j++)
            txt[pos++]=hexes[(v>>(28u-j*4u))&15u];
        txt[pos]=0;
        write_text(x+8u,y+7u+n*32u,txt,fg,2u);
    }
    framebuffer_publish_rows(y,y+175u);
}


/* Original PiStormAGA complete frame -> firmware HDMI scanout.
 * The Emu68 core runs big-endian; source pixels are read bytewise as
 * BE 0xAARRGGBB. No image is generated if the chipset has no bitplanes.
 * Use the existing firmware-allocated framebuffer (no Pi3 HVS MMIO).
 */
int pi5_hdmi_present_aga(const void *source,uint32_t phys) {
    const uintptr_t start=(uintptr_t)UINT32_C(0x02800000);
    const uintptr_t end=(uintptr_t)UINT32_C(0x03000000);
    const uint32_t aga_w=800u,aga_h=286u;
    const uintptr_t bytes=(uintptr_t)aga_w*aga_h*4u;
    if(!screen.enabled || !source || screen.width<aga_w ||
       screen.height<620u || phys<start ||
       (uintptr_t)phys>end-bytes) return -1;
    /* Use 1:1 hires width and 2:1 vertical doubling. On 720p output
     * the image is 800x572, centered below the diagnostic header.
     */
    const uint32_t left=(screen.width-aga_w)/2u;
    const uint32_t top=120u;
    if(top+aga_h*2u>screen.height) return -2;
    const volatile uint8_t *src=(const volatile uint8_t*)source;
    for(uint32_t y=0;y<aga_h;y++) {
        for(uint32_t x=0;x<aga_w;x++) {
            const uintptr_t idx=((uintptr_t)y*aga_w+x)*4u;
            const uint8_t r=src[idx+1],g=src[idx+2],b=src[idx+3];
            const uint32_t c=rgb(r,g,b);
            pixel(left+x,top+2u*y,c);
            pixel(left+x,top+2u*y+1u,c);
        }
    }
    framebuffer_publish_rows(top,top+aga_h*2u);
    return 0;
}
