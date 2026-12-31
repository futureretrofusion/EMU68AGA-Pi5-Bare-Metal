/* SPDX-License-Identifier: GPL-2.0-only
 * P132: the settings menu, Kickstart and boot-drive choice, pause, machine settings, switching off and disks from
 * USB, as on the Pi 3 and Pi 4 (RC27, arm/aga_hvs.c and arm/frf_boot.h). The menu itself (frf_menu.h) is the same
 * file; here is what it asks of the machine. All of the menu runs on CPU2; CPU3 lays the window over the picture.
 */
#include <stdint.h>
#include <stddef.h>
#include "support.h"
#include "mmu.h"
#include "tlsf.h"
#include "M68k.h"
#include "config.h"
#include "aga/chipset.h"
#include "stormaga_menu_pi5.h"
#include "stormaga_usb_worker_p31.h"
#include "stormaga_pi5_usb_ingress.h"
#include "frf_kick.h"
#include "frf_boot_list.h"
#include "frf_machine_set.h"
#include "frf_files.h"
#include "frf_usb_mass.h"
#define FRF_MENU_PI5 1
#define FRF_MENU_MODEL "Raspberry Pi 5"
#define FRF_MENU_VERSION "P140"
#define FRF_KEY_MENU "Ctrl F9"
#define FRF_STATES_NOTE "Save states are not in the Pi 5 version yet."
extern void *tlsf;
extern struct M68KState *__m68k_state;
extern volatile uint8_t frf_cpu_interpreter;     /* ExecutionLoop.c */
extern volatile uint32_t frf_cpu_speed_ips;
static inline uint64_t now_ticks(void){ uint64_t t; __asm__ volatile("isb; mrs %0,cntpct_el0":"=r"(t)); return t; }
static inline uint64_t tick_rate(void){ uint64_t f; __asm__ volatile("mrs %0,cntfrq_el0":"=r"(f)); return f?f:54000000u; }

/* ---- what the menu asks */
static int osd_value(int item);
static void osd_change(int item,int dir);
static void osd_queue(int item,int dir){ osd_change(item,dir); }
static void osd_set_open(int on);
static void osd_info_text(int item,char *buf);
static int osd_rtg_screen(void){ return stormaga_hdmi_rtg_p132(); }
static int osd_state_used(int slot){ (void)slot; return 0; }
static const char *osd_state_text(int load){ (void)load; return ""; }
static int osd_gw_busy(void){ return 0; }
static void osd_gw_text(char *p);
static void osd_mouse_text(char *p){ *p=0; }
static const char *osd_rate_note(void){ return 0; }
static int hud_temp=-1,hud_fps=-1,hud_mhz=-1; static uint32_t hud_thr;
static const char *frf_boot_drive_name(int i);
static int frf_boot_holding(void);
static int aga_disk_drive_present(int d);
static int aga_disk_drive_slot(int d);
static int aga_disk_slot_available(int s);
static int aga_disk_slot_name(int slot,char *out,int n);
static void frf_pause(int on);
volatile int frf_paused; static volatile int pause_held,file_hold;
#include "frf_menu.h"
static const char *osd_no_rtg_note(void){ return 0; }
static void osd_gw_text(char *p){ osd_cat(p,"Not on the Pi 5 yet"); }
static volatile int osd_dirty;
int frf5_menu_is_open(void){ return osd_open; }

/* ---- a request to the 68k's core: it comes out of the JIT when INTF.RESET is set (ExecutionLoop.c) */
static volatile int want_reset;
static void amiga_reset(void){ frf_paused=0; __atomic_store_n(&want_reset,1,__ATOMIC_RELEASE); stormaga_kick68_p132(); }
static int reset_pending(void){ return __atomic_load_n(&want_reset,__ATOMIC_ACQUIRE); }
int frf5_main_service(struct M68KState *ctx)
{
    (void)ctx;
    while(__atomic_load_n(&frf_paused,__ATOMIC_ACQUIRE) || __atomic_load_n(&file_hold,__ATOMIC_ACQUIRE)){
        __atomic_store_n(&pause_held,1,__ATOMIC_RELEASE);
        while(__atomic_load_n(&frf_paused,__ATOMIC_ACQUIRE) || __atomic_load_n(&file_hold,__ATOMIC_ACQUIRE))__asm__ volatile("yield");
        __atomic_store_n(&pause_held,0,__ATOMIC_SEQ_CST); __atomic_thread_fence(__ATOMIC_SEQ_CST);     /* and look once more: CPU2 may just have counted on it */
    }
    return __atomic_exchange_n(&want_reset,0,__ATOMIC_ACQ_REL);
}
static void frf_pause(int on)
{
    if((on && frf_boot_holding()) || (!on && frf_off==3))return;
    __atomic_store_n(&frf_paused,on,__ATOMIC_RELEASE);
    if(on)stormaga_kick68_p132();
    osd_dirty=1;
}

/* ---- the drive it starts from: the 68k stands still in its write to $DFF1F2 (frf_kick.c put that in) */
static struct frf_boot_drive boot_drive[FRF_BOOT_DRIVES];
static volatile int boot_drives,boot_hold,strap_seen;
static char boot_first[FRF_BOOT_NAME];
static const char *frf_boot_drive_name(int i){ return i>=0 && i<boot_drives?boot_drive[i].name:""; }
static int frf_boot_holding(void){ return boot_hold; }
static void frf_boot_set_first(const char *s){ int i=0; for(;s[i] && i<FRF_BOOT_NAME-1;i++)boot_first[i]=s[i]; boot_first[i]=0; }
static uint8_t *boot_at(uint32_t a,uint32_t n)
{
    uint8_t *chip=stormaga_chip_p132(); const uint32_t size=stormaga_chip_bytes_p132;
    if(chip && a<size && n<=size-a)return chip+a;
    if(a<0x200000u || a+n<a)return 0;
    for(int i=0;i<2;i++){
        uint64_t par;
        __asm__ volatile("at s1e1r, %1; isb; mrs %0, PAR_EL1":"=r"(par):"r"((uint64_t)a+(i?n-1u:0u)));
        if(par&1u)return 0;
    }
    return (uint8_t*)(uintptr_t)a;
}
void frf5_strap(void)
{
    const int n=frf_boot_list_read(boot_at,boot_drive); int k=0;
    for(int i=0;i<n;i++){                                       /* the floppy has a line of its own in the menu */
        const char *s=boot_drive[i].name;
        if(!(s[0]=='D' && s[1]=='F' && s[2]>='0' && s[2]<='3' && !s[3]))boot_drive[k++]=boot_drive[i];
    }
    boot_drives=k; osd_dirty=1; strap_seen=1;
    kprintf("[BOOT] strap: %d drives, first \"%s\"\n",(int)boot_drives,boot_first);
    if(osd_open){
        __atomic_store_n(&boot_hold,1,__ATOMIC_RELEASE);
        while((osd_open && !reset_pending()) || file_hold)__asm__ volatile("yield");
        __atomic_store_n(&boot_hold,0,__ATOMIC_SEQ_CST); __atomic_thread_fence(__ATOMIC_SEQ_CST);
        while(__atomic_load_n(&file_hold,__ATOMIC_ACQUIRE))__asm__ volatile("yield");
        if(reset_pending())return;
    }
    if(boot_first[0] && !frf_boot_list_first(boot_at,boot_first))kprintf("[BOOT] \"%s\" is not there\n",boot_first);
}

/* ---- chipset, video, chip RAM: a reset takes them over */
struct frf_machine frf_machine_next={0,0,2},frf_machine_now={0,0,2};
int frf_machine_pending(void){ return frf_machine_next.chipset!=frf_machine_now.chipset || frf_machine_next.video!=frf_machine_now.video || frf_machine_next.chip!=frf_machine_now.chip; }
void frf5_reset_apply(void)
{
    const struct frf_machine m=frf_machine_next; const int memory=m.chip!=frf_machine_now.chip;
    int forget=frf_kick_reset(); strap_seen=0;
    (void)stormaga_set_machine_p132(m.chipset,m.video!=0,524288u<<m.chip);
    frf_machine_now=m;
    if(memory)forget=1;
    if(forget && stormaga_chip_p132())*(volatile uint32_t*)(void*)(stormaga_chip_p132()+4)=0;     /* the old system must not be found again */
}

/* ---- switching off: three seconds without anything written or read, then the board's own power-off */
volatile int frf_off; static uint64_t off_from,off_busy;
static volatile uint32_t *frum(void)                            /* there once Kickstart has configured the board (stormaga_frum_board.c) */
{
    volatile uint32_t *f=(volatile uint32_t*)(uintptr_t)UINT64_C(0xF2F10000);
    return frf_usb_p31_started() && mmu_virt2phys((uintptr_t)f)==UINT64_C(0x02780000) && f[0]==FRF_UM_MAGIC?f:0;
}
static int drives_busy(void)
{
    volatile uint32_t *f=frum(); static uint32_t seen;
    int busy=0;
    if(f){ if(f[3]==FRF_UM_REQ || f[3]==FRF_UM_BUSY || f[13]!=seen)busy=1; seen=f[13]; }
    if(mmu_virt2phys(UINT64_C(0xf2fff000))==UINT64_C(0x1000fff000)){
        const uint32_t s=__builtin_bswap32(*(volatile uint32_t*)(uintptr_t)UINT64_C(0xf2fff024));       /* SDHCI: command, data, writing, reading */
        if(s!=0xffffffffu && (s&0x307u))busy=1;
    }
    return busy;
}
void frf_switch_off(int on)
{
    if(!on){ if(frf_off==1 || frf_off==2)frf_off=0; return; }
    if(frf_off==2){ frf_off=3; off_from=now_ticks(); frf_pause(1); return; }
    if(frf_off)return;
    frf_pause(0); off_from=off_busy=now_ticks(); frf_off=1;
}
static void off_service(void)
{
    if(!frf_off)return;
    const uint64_t t=now_ticks(),f=tick_rate();
    if(frf_off==3){
        if(t-off_from>2u*f){
            kprintf("[P132] PSCI SYSTEM_OFF\n"); __asm__ volatile("dsb sy":::"memory");
            register uint64_t fid __asm__("x0")=UINT64_C(0x84000008);
            __asm__ volatile("smc #0":"+r"(fid)::"x1","x2","x3","memory");
            off_from=t+600u*f;                                  /* it came back: do not ask again */
        }
        return;
    }
    if(drives_busy())off_busy=t;
    if(t-off_busy>3u*f && t-off_from>4u*f){ frf_off=3; off_from=t; frf_pause(1); osd_dirty=1; }
    else if(t-off_from>30u*f && frf_off!=2){ frf_off=2; osd_dirty=1; }
}
static void restart_pi(void)
{
    __asm__ volatile("dsb sy":::"memory");
    register uint64_t fid __asm__("x0")=UINT64_C(0x84000009);
    __asm__ volatile("smc #0":"+r"(fid)::"x1","x2","x3","memory");
}

/* ---- ADF images: four slots, filled from USB */
#define SLOTS 4
static uint8_t *slot_image[SLOTS],*file_image; static uint32_t slot_size[SLOTS],slot_age[SLOTS],file_size,file_clock;
static char slot_name[SLOTS][26],file_name[26]; static uint8_t drive_slot[2]; static int file_drive=-1;
static int aga_disk_drive_present(int d){ return stormaga_disk_state_p132(d)&1; }
static int aga_disk_drive_slot(int d){ return d>=0 && d<2 && aga_disk_drive_present(d)?drive_slot[d]:0; }
static int aga_disk_slot_available(int s){ return s>=0 && s<SLOTS && slot_image[s]; }
static int aga_disk_slot_name(int s,char *out,int n)
{
    int i=0; if(n<2 || !aga_disk_slot_available(s)){ if(n>0)out[0]=0; return 0; }
    for(;slot_name[s][i] && i<n-1;i++)out[i]=slot_name[s][i];
    out[i]=0; return i>0;
}
static int slot_insert(int drive,int s)                        /* 1, 0 no, -2 unsaved writes in the drive */
{
    if(drive<0 || drive>1 || !aga_disk_slot_available(s))return 0;
    if(stormaga_disk_state_p132(drive)&2)return -2;
    if(stormaga_disk_insert_p132(drive,slot_image[s],slot_size[s]))return 0;
    drive_slot[drive]=(uint8_t)(s+1); return 1;
}
static const char *file_load(int drive,int index,const char *name)
{
    if(file_drive>=0 || frf_files.busy)return "Still busy.";
    if(index<0 || index>=frf_files.n)return "No such file.";
    if(stormaga_disk_state_p132(drive)&2)return "Unsaved writes in the drive: not changed.";
    if(!file_image)file_image=tlsf_malloc(tlsf,1802240u);
    if(!file_image)return "Not enough memory.";
    file_size=frf_files.f[index].size;
    int i=0; for(;name[i] && i<(int)sizeof file_name-1;i++)file_name[i]=name[i];
    file_name[i]=0;
    if(!frf_files_ask(FQ_LOAD,(uint32_t)index,file_image))return "Still busy.";
    file_drive=drive; return 0;
}
static int file_service(void)                                  /* as aga_file_service of the Pi 3/4: 0 nothing new, 1 in, 2 unsaved, 3 no */
{
    if(file_drive<0 || frf_files.busy)return 0;
    const int drive=file_drive; int s=-1; file_drive=-1;
    if(!frf_files.loaded)return 3;
    if(stormaga_disk_state_p132(drive)&2)return 2;
    for(int i=0;i<SLOTS && s<0;i++)if(!slot_image[i])s=i;
    if(s<0)for(int i=0;i<SLOTS;i++){
        if(aga_disk_drive_slot(0)==i+1 || aga_disk_drive_slot(1)==i+1)continue;
        if(s<0 || slot_age[i]<slot_age[s])s=i;
    }
    if(s<0)return 3;
    uint8_t *old=slot_image[s]; slot_image[s]=file_image; slot_size[s]=file_size; file_image=old;
    for(unsigned i=0;i<sizeof file_name;i++)slot_name[s][i]=file_name[i];
    slot_age[s]=++file_clock;
    const int rc=slot_insert(drive,s); return rc==1?1:rc==-2?2:3;
}
/* Sectors for frf_files.c, through the Amiga's own USB disk mailbox (the FRUM board): the USB side stays as it is.
 * The 68k is held between two instructions for each read, a request of its own is let finish first, and everything
 * touched is put back, so its driver never notices. */
#define EXT_REQ_UNIT (FRF_UM_EXT_OFFSET/4u+3u)
static uint8_t hf_data[8192] __attribute__((aligned(16)));
static uint32_t hf_keep[2048+8],hf_u,hf_lba,hf_n; static int hf_step; static uint64_t hf_from;
static const uint8_t hf_word[7]={3,8,9,10,11,12,13};
static volatile struct frf_um_extension *um_ext(void)
{
    volatile uint32_t *f=frum(); if(!f)return 0;
    volatile struct frf_um_extension *e=(volatile struct frf_um_extension*)(volatile void*)(f+FRF_UM_EXT_OFFSET/4u);
    return e->magic==FRF_UM_EXT_MAGIC?e:0;
}
uint32_t frf_msc_unit_sectors(unsigned u){ volatile struct frf_um_extension *e=um_ext(); return e && u<FRF_UM_MAX_UNITS && e->units[u].present?e->units[u].capacity:0u; }
uint32_t frf_msc_media(void)
{
    volatile struct frf_um_extension *e=um_ext(); uint32_t n=0;
    if(e)for(unsigned i=0;i<FRF_UM_MAX_UNITS;i++)n+=2u*e->units[i].media_change+(e->units[i].present?1u:0u);
    return n;
}
int frf_msc_host_read(unsigned u,uint32_t lba,uint32_t n)
{
    if(hf_step || !n || n>16u || !frf_msc_unit_sectors(u))return 0;
    hf_u=u; hf_lba=lba; hf_n=n; hf_from=now_ticks(); hf_step=1;
    __atomic_store_n(&file_hold,1,__ATOMIC_RELEASE); stormaga_kick68_p132(); __atomic_thread_fence(__ATOMIC_SEQ_CST); return 1;
}
static int hf_end(int r){ __atomic_store_n(&file_hold,0,__ATOMIC_RELEASE); hf_step=0; return r; }
int frf_msc_host_poll(const uint8_t **d)
{
    volatile uint32_t *f=frum(); const uint32_t w=hf_n*128u;
    if(!hf_step || !f)return hf_end(-1);
    const uint32_t state=f[3]; const int busy=state==FRF_UM_REQ || state==FRF_UM_BUSY;
    if(hf_step==1){
        if(!pause_held && !boot_hold){
            if(now_ticks()-hf_from>tick_rate()/2u)return hf_end(-1);
            stormaga_kick68_p132(); return 0;
        }
        if(busy)return 0;
        __asm__ volatile("dsb sy":::"memory");
        for(unsigned i=0;i<7u;i++)hf_keep[i]=f[hf_word[i]];
        hf_keep[7]=f[EXT_REQ_UNIT];
        for(uint32_t i=0;i<w;i++)hf_keep[8u+i]=f[16u+i];
        f[8]=hf_keep[1]+1u; f[9]=FRF_UM_READ; f[10]=hf_lba; f[11]=hf_n; f[EXT_REQ_UNIT]=hf_u;
        __asm__ volatile("dsb sy":::"memory"); f[3]=FRF_UM_REQ; hf_step=2; return 0;
    }
    if(busy)return 0;                                           /* the worker always answers, a drive that is gone with an error */
    __asm__ volatile("dsb sy":::"memory");
    const int ok=state==FRF_UM_DONE;
    if(ok)for(uint32_t i=0;i<w;i++)((uint32_t*)(void*)hf_data)[i]=f[16u+i];
    for(uint32_t i=0;i<w;i++)f[16u+i]=hf_keep[8u+i];
    for(unsigned i=1;i<7u;i++)f[hf_word[i]]=hf_keep[i];
    f[EXT_REQ_UNIT]=hf_keep[7]; __asm__ volatile("dsb sy":::"memory"); f[3]=hf_keep[0];
    *d=hf_data; return hf_end(ok?1:-1);
}

/* ---- values */
static int gamma_now,volume_now;
static const uint16_t volume_pct[5]={100,150,200,300,400};
static int same_text(const char *a,const char *b){ while(*a && *a==*b){ a++; b++; } return *a==*b; }
static int osd_value(int item)
{
    switch(item){
    case OI_SOFT_H: return stormaga_picture_get_p132(PV_SOFTH);   case OI_SOFT_V: return stormaga_picture_get_p132(PV_SOFTV);
    case OI_SCAN: return stormaga_picture_get_p132(PV_SCAN);      case OI_SHAPE: return stormaga_picture_get_p132(PV_SHAPE);
    case OI_MASK: return stormaga_picture_get_p132(PV_MASK);      case OI_LOOK: return stormaga_picture_get_p132(PV_LOOK);
    case OI_SIZE: return stormaga_picture_get_p132(PV_SIZE);      case OI_SCALE: return stormaga_picture_get_p132(PV_SCALE);
    case OI_BRIGHT: return stormaga_picture_get_p132(PV_BRIGHT);  case OI_GAMMA: return gamma_now;
    case OI_HUD: return hud_on;            case OI_KICK: return frf_kick_next;
    case OI_CHIPSET: return frf_machine_next.chipset;             case OI_VIDEO: return frf_machine_next.video?2:0;
    case OI_CHIPRAM: return frf_machine_next.chip;                case OI_PPC: return frf_ppc_next;
    case OI_FIRST:
        if(!boot_first[0])return 0;
        for(int i=0;i<boot_drives;i++)if(same_text(boot_first,boot_drive[i].name))return i+2;
        return same_text(boot_first,"DF0");
    case OI_SS_SLOT: return osd_ss_slot;   case OI_HDMI_VOLUME: return volume_now;
    case OI_DRIVE: return osd_drive;       case OI_INTERP: return frf_cpu_interpreter;
    case OI_SPEED: for(int i=1;i<OSD_NSPEED;i++)if(cpu_speeds[i].ips==frf_cpu_speed_ips)return i;
        return 0;
    }
    return 0;
}
static int within(int v,int lo,int hi){ return v<lo?lo:v>hi?hi:v; }
static void osd_change(int item,int dir)
{
    int v=osd_value(item);
    switch(item){
    case OI_SCAN: { const int s=(v+(dir>0?0:24))/25+dir; stormaga_picture_set_p132(PV_SCAN,25*within(s,0,4)); break; }
    case OI_SHAPE: stormaga_picture_set_p132(PV_SHAPE,(v+dir+3)%3); break;
    case OI_MASK: stormaga_picture_set_p132(PV_MASK,within(v+dir,0,4)); break;
    case OI_LOOK: stormaga_picture_set_p132(PV_LOOK,(v+dir+3)%3); break;
    case OI_SIZE: stormaga_picture_set_p132(PV_SIZE,(v+dir+5)%5); break;
    case OI_SCALE: stormaga_picture_set_p132(PV_SCALE,(v+dir+8)%8); break;
    case OI_SOFT_H: case OI_SOFT_V: stormaga_picture_set_p132(item==OI_SOFT_V?PV_SOFTV:PV_SOFTH,within(v+dir*10,0,100)); break;
    case OI_BRIGHT: stormaga_picture_set_p132(PV_BRIGHT,within(v+dir,0,4)); break;
    case OI_GAMMA: gamma_now=(v+dir+3)%3; stormaga_gamma_p132(gamma_now); break;
    case OI_HUD: hud_on=!v; break;
    case OI_SS_SLOT: osd_ss_slot=(v-1+dir+4)%4+1; break;
    case OI_HDMI_VOLUME: volume_now=within(v+dir,-1,4); stormaga_audio_gain_p132=volume_now<0?0:volume_pct[volume_now]; break;
    case OI_DRIVE: osd_drive^=1; osd_disk_msg=0; return;
    case OI_DISK1: case OI_DISK2: case OI_DISK3: case OI_DISK4: { const int rc=slot_insert(osd_drive,item-OI_DISK1); osd_disk_msg=rc==1?0:rc==-2?2:1; return; }
    case OI_FILE: { char name[26]; fl_short(name,frf_files.f[fl_row].name,25); fl_msg=file_load(osd_drive,fl_row,name); return; }
    case OI_EJECT:
        if(stormaga_disk_state_p132(osd_drive)&2){ osd_disk_msg=2; return; }
        stormaga_disk_eject_p132(osd_drive); drive_slot[osd_drive&1]=0; osd_disk_msg=0; return;
    case OI_KICK: if(frf_kicks)frf_kick_next=(v+dir+frf_kicks)%frf_kicks; return;
    case OI_CHIPSET: frf_machine_next.chipset=(v+dir+3)%3; return;
    case OI_VIDEO: frf_machine_next.video=v?0:2; return;
    case OI_CHIPRAM: frf_machine_next.chip=(v+dir+3)%3; return;
    case OI_PPC: frf_ppc_next=!frf_ppc_next; return;
    case OI_ACT_OFF: frf_switch_off(1); return;
    case OI_FIRST: {
        const int n=boot_drives+2; if(!frf_kick_hooked)return;
        v=(v+dir+n)%n; frf_boot_set_first(!v?"":v==1?"DF0":boot_drive[v-2].name); return; }
    case OI_START: {
        const int go_on=boot_hold && frf_kick_next==frf_kick_now && !frf_machine_pending() && !frf_ppc_pending();
        if(!go_on)amiga_reset();
        osd_set_open(0); return; }
    case OI_ACT_PAUSE: frf_pause(!frf_paused); return;
    case OI_INTERP: frf_cpu_interpreter=(uint8_t)((v+dir+3)%3); stormaga_kick68_p132(); return;
    case OI_SPEED: frf_cpu_speed_ips=cpu_speeds[(v+dir+OSD_NSPEED)%OSD_NSPEED].ips; stormaga_kick68_p132(); return;
    case OI_ACT_RESET: amiga_reset(); osd_set_open(0); return;
    case OI_ACT_REBOOT: osd_set_open(0); restart_pi(); return;
    default: return;
    }
    osd_saved=0;
}
static void osd_info_text(int item,char *p)
{
    uint32_t w=0,h=0;
    switch(item){
    case OI_I_MACHINE: osd_cat(p,FRF_MENU_MODEL); break;
    case OI_I_CPU: osd_cat(p,frf_cpu_interpreter>1?"68040, interpreted (Emu68)":"68040 JIT (Emu68)"); break;
    case OI_I_CHIP: p=osd_cat(p,frf_chipset_name[frf_machine_now.chipset]); p=osd_cat(p,stormaga_is_ntsc_p132()?", NTSC, ":", PAL, "); osd_cat(p,frf_chip_name[frf_machine_now.chip]); break;
    case OI_I_SCREEN: osd_cat(p,osd_rtg_screen()?"RTG (Picasso96)":"Amiga"); break;
    case OI_I_HDMI: {                                            /* what the port really sends, measured */
        extern const char *p135_hdmi_state; extern uint32_t p138_lost,p138_done,p138_out_hz,bcm2712_hdmi_port,bcm2712_hdmi_seen;
        extern int p138_text(uint32_t *,uint32_t *);
        const int held=p138_text(&w,&h);
        p=osd_num(p,(int)w); p=osd_cat(p,"x"); p=osd_num(p,(int)h); p=osd_cat(p," ");
        if(p138_out_hz){ p=osd_num(p,(int)p138_out_hz); p=osd_cat(p," Hz "); }
        p=osd_cat(p,bcm2712_hdmi_port?"HDMI1 ":"HDMI0 ");
        if(!held){ p=osd_cat(p,p138_lost?"lost ":p135_hdmi_state); p=osd_cat(p," "); }
        p=osd_num(p,(int)bcm2712_hdmi_seen); p=osd_cat(p,"/"); p=osd_num(p,(int)p138_lost); p=osd_cat(p,"/"); p=osd_num(p,(int)p138_done);
        break; }
    case OI_I_PPC: {
        extern int frf_ppc_state(uint64_t *,uint32_t *);
        static uint64_t t0,idle0; static uint32_t busy;
        uint64_t idle=0,t,f; uint32_t units=0; const int st=frf_ppc_state(&idle,&units);
        if(st<2){ osd_cat(p,st?"Waiting":"Off"); break; }
        __asm__ volatile("mrs %0, CNTPCT_EL0; mrs %1, CNTFRQ_EL0":"=r"(t),"=r"(f));
        if(t-t0>f/2){ const uint64_t d=t-t0,q=idle-idle0; busy=q>=d?0:(uint32_t)((d-q)*100u/d); t0=t; idle0=idle; }
        p=osd_cat(p,"On, "); p=osd_num(p,(int)busy); p=osd_cat(p,"% busy, "); p=osd_num(p,(int)units); osd_cat(p," blocks");
        break; }
    case OI_I_CORE2: {                          /* while core 3 is the PowerPC's: does core 2 manage its other work? */
        extern volatile uint32_t p136_step_us,p130_late,p78_audio_underruns;
        if(!frf_ppc_on()){ osd_cat(p,"on core 3"); break; }
        p=osd_cat(p,"on core 2, "); p=osd_num(p,(int)p136_step_us); p=osd_cat(p," us, "); p=osd_num(p,(int)p130_late); p=osd_cat(p," late, "); p=osd_num(p,(int)p78_audio_underruns); osd_cat(p," gaps");
        break; }
    case OI_I_CLOCK: if(hud_mhz<0)osd_cat(p,"-"); else { p=osd_num(p,hud_mhz); osd_cat(p," MHz"); } break;
    case OI_I_TEMP: if(hud_temp<0)osd_cat(p,"-"); else { p=osd_num(p,hud_temp); osd_cat(p," C"); } break;
    case OI_I_POWER: osd_cat(p,(hud_thr&1)?"Voltage too low":(hud_thr&6)?"Slowed down":(hud_thr&8)?"Hot":(hud_thr&0x10000)?"OK now, was too low":"OK"); break;
    default: *p=0;
    }
}

#define THERMAL_CLOCK 0xb0cu
/* ---- opening, keys */
static int mx=-1,my,win_dx,win_dy;
static void osd_set_open(int on)
{
    uint32_t a,b,c,d;
    if(on && !stormaga_hdmi_size_p132(&a,&b,&c,&d))return;      /* nothing it could be shown on: keep off the keys */
    osd_open=on; osd_dirty=1; osd_calm(); osd_press=G_NONE;
    if(on){
        static int font_asked;
        if(!font_asked){
            font_asked=1;
            kprintf("[FRF OSD] Topaz %s\n",osd_font_from_rom((const uint8_t*)UINT64_C(0xffffff9000f80000),0xf80000u,0x80000u)?"from the Kickstart ROM":"not in this ROM");
        }
        osd_saved=0;
    }else{ osd_help=0; fl_open=0; }
}
void frf5_menu_toggle(void){ if(osd_open)osd_set_open(0); else osd_show(strap_seen?-1:OSD_CAT_START); }     /* F12 at power-on: what there is to choose */
/* The USB code is left alone and passes on Amiga keys only: no F11, F12 or Pause here. Should it ever: */
#define KEY_PAUSE 0x7C
#define KEY_F11 0x7D
#define KEY_F12 0x7E
enum { M_SHIFT=3,M_CAPS=4,M_CTRL=8,M_LALT=16,M_RALT=32,M_LAMIGA=64,M_RAMIGA=128 };       /* raw keys 0x60 to 0x67 */
/* a key pressed in the menu and let go after it closed is still the menu's */
static uint32_t held[4]; static uint8_t mods;
static int held_take(int c){ const uint32_t b=1u<<(c&31); uint32_t *w=&held[(c>>5)&3]; const int mine=(*w&b)!=0; *w&=~b; return mine; }
int frf5_key(uint8_t raw)
{
    const int code=raw&0x7f,up=raw>>7;
    if(code>=0x60 && code<=0x67){                               /* Shift, Ctrl, Alt, Amiga: always the Amiga's, too */
        const uint8_t b=(uint8_t)(1u<<(code&7)); mods=up?(uint8_t)(mods&~b):(uint8_t)(mods|b);
        if(!up && (mods&(M_CTRL|M_LAMIGA|M_RAMIGA))==(M_CTRL|M_LAMIGA|M_RAMIGA))amiga_reset();
        return 0;
    }
    if(up)return held_take(code) || (code>=KEY_PAUSE && code<=KEY_F12);
    const int shift=(mods&M_SHIFT)!=0,ctrl=(mods&M_CTRL)!=0,lalt=(mods&M_LALT)!=0; int mine=1;
    if(code==KEY_PAUSE || (code==KEY_F12 && shift && !ctrl && !lalt)){ if(!frf_off)frf_pause(!frf_paused); }
    else if(code==KEY_F12 || (code==0x58 && ctrl && !shift && !lalt)){ if(!frf_off)frf5_menu_toggle(); }
    else if(code==KEY_F11){ if(ctrl && lalt)amiga_reset(); }
    else if(ctrl && (mods&1u) && code>=0x50 && code<=0x53)(void)slot_insert(0,code-0x50);
    else if(osd_open)switch(code){
        case 0x4C: case 0x7A: menu_step(-1); break;             /* cursor, or the mouse wheel */
        case 0x4D: case 0x7B: menu_step(+1); break;
        case 0x4F: menu_adjust(-1); break;
        case 0x4E: menu_adjust(+1); break;
        case 0x44: case 0x43: case 0x40: menu_choose(); break;
        case 0x41: if(fl_open){ fl_parent(); break; }           /* fall through */
        case 0x45: menu_leave(); break;
        default: break;
    }
    else mine=0;
    if(mine){ held[(code>>5)&3]|=1u<<(code&31); osd_dirty=1; }
    return mine;
}

/* ---- the window's place on the screen, and the mouse in it */
static struct { uint32_t x,y,w,h,s,sw,sh; } win;               /* s 0: does not fit */
static void place(void)
{
    uint32_t fw=0,fh=0,dw,dh; win.s=0;
    if(!stormaga_hdmi_size_p132(&fw,&fh,&dw,&dh))return;
    uint32_t k=0; while(k<4u && MW*(k+1u)*100u<=fw*97u && 2u*MH*(k+1u)*100u<=fh*97u)k++;
    if(!k)return;
    win.s=k; win.w=MW*k; win.h=2u*MH*k; win.sw=fw; win.sh=fh;
    const int ex=(int)(fw-win.w),ey=(int)(fh-win.h);
    win.x=(uint32_t)within(ex/2+win_dx,0,ex); win.y=(uint32_t)within(ey/2+win_dy,0,ey);
}
int frf5_mouse(int dx,int dy,unsigned b)
{
    static unsigned prev; static int mine,grab_x,grab_y;
    b&=3u;
    if(!osd_open){
        if(frf_paused){ mine=0; prev=b; return 1; }
        if(mine && b)return 1;
        mine=0; prev=b; return 0;
    }
    if(!mine)prev=b;                                            /* held since before it opened: not a click in it */
    mine=1; place(); if(!win.s)return 1;
    if(mx<0){ mx=(int)win.sw/2; my=(int)win.sh/2; }
    mx=within(mx+dx*(int)win.s,0,(int)win.sw-2); my=within(my+dy*(int)win.s,0,(int)win.sh-2);
    if(stormaga_hdmi_window_only_p140() && stormaga_hdmi_rtg_p132()){       /* the mouse is seen in the window only */
        mx=within(mx,(int)win.x,(int)(win.x+win.w)-8); my=within(my,(int)win.y,(int)(win.y+win.h)-8);
    }
    const unsigned edge=b^prev; prev=b;
    const int x=mx<(int)win.x?-1:(mx-(int)win.x)/(int)win.s,y=my<(int)win.y?-1:(my-(int)win.y)/(int)(2u*win.s);
    if(edge&1u){
        osd_dirty=1;
        if(b&1u){ osd_mouse_down(x,y); grab_x=mx-win_dx; grab_y=my-win_dy; } else osd_mouse_up(x,y);
    }else if((b&1u) && (dx||dy)){ osd_dirty=1; if(osd_press==G_TITLE){ win_dx=mx-grab_x; win_dy=my-grab_y; } else osd_mouse_drag(x,y); }
    if((edge&b&2u) && osd_open){ osd_dirty=1; menu_leave(); }
    return 1;
}

/* ---- drawing, CPU2: into the one of two pictures that is not shown */
static uint8_t ink[2][MW*MH] __attribute__((aligned(16))),line_ink[2][HUD_W*HUD_H] __attribute__((aligned(16)));
static struct frf5_over over_box; static volatile uint32_t over_seq; static int ink_front,line_front;
static void over_publish(void)
{
    struct frf5_over o; const uint32_t q=over_seq;
    for(unsigned i=0;i<sizeof o;i++)((uint8_t*)&o)[i]=0;
    place();
    if(osd_open && win.s){
        o.v[0]=(struct frf5_view){ ink[ink_front],MW,MH,win.x,win.y,win.s,2u*win.s,(uint8_t)(osd_glass!=0),1 };
        o.ptr_x=mx<0?(int)win.sw/2:mx; o.ptr_y=mx<0?(int)win.sh/2:my; o.ptr_scale=2u*win.s;
    }
    if((hud_on || frf_paused) && win.s)o.v[1]=(struct frf5_view){ line_ink[line_front],HUD_W,HUD_H,win.sw-HUD_W*win.s-16u,16u,win.s,2u*win.s,0,1 };
    __atomic_store_n(&over_seq,q+1u,__ATOMIC_RELEASE); __atomic_thread_fence(__ATOMIC_SEQ_CST);
    over_box=o; __atomic_store_n(&over_seq,q+2u,__ATOMIC_RELEASE);
}
static uint32_t ring32(const volatile uint8_t *b){ return (uint32_t)b[0]<<24|(uint32_t)b[1]<<16|(uint32_t)b[2]<<8|b[3]; }
static void sample(void)                                        /* the numbers the USB worker gets from the firmware */
{
    static uint64_t from; static uint32_t frames; const uint64_t t=now_ticks(),f=tick_rate();
    if(t-from>=f){ hud_fps=from && t-from<3u*f?(int)((uint64_t)(p130_frames-frames)*f/(t-from)):-1; from=t; frames=p130_frames; }
    volatile pi5_usb_ring_v130_t *r=frf_usb_p31_started()?frf_usb_p31_ring():0;
    if(!r)return;
    const uint8_t q=r->b[0xb00u]; pi5_usb_ring_barrier_v130();
    const uint32_t c=ring32(&r->b[0xb04u]),m=ring32(&r->b[THERMAL_CLOCK]),th=ring32(&r->b[0xb10u]); const uint8_t ok=r->b[0xb01u];
    pi5_usb_ring_barrier_v130(); if((q&1u) || r->b[0xb00u]!=q)return;
    hud_temp=ok&1u?(int)((c+500u)/1000u):-1; hud_mhz=ok&(1u<<((THERMAL_CLOCK-0xb04u)/4u))?(int)(m/1000000u):-1; hud_thr=ok&8u?th:0u;
}
int frf5_busy(void){ return osd_open || frf_paused || frf_off || osd_dirty || file_drive>=0 || hf_step || frf_files.busy; }
void frf5_service(void)
{
    static uint64_t file_at,draw_at,move_at; static int was; static int seen_x,seen_y; const uint64_t t=now_ticks(),f=tick_rate();
    /* P133: this runs inside the loop that keeps the chipset on time. Asking for USB drives means a dozen slow reads: only
     * with the file list open or a file on its way. */
    if((fl_open || file_drive>=0 || frf_files.busy || hf_step) && t-file_at>=f/20000u){ file_at=t; frf_files_service(); if(fl_service(file_service()))osd_dirty=1; }
    if(frf_off){ off_service(); if(!osd_open){ osd_show(-1); } }
    if(frf_paused && !pause_held && t-draw_at>f/20u)stormaga_kick68_p132();
    const int on=osd_open || hud_on || frf_paused;
    if(!on){ if(was){ was=0; over_publish(); } return; }
    if(!was || osd_dirty || t-draw_at>f/5u){
        was=1; osd_dirty=0; draw_at=t; sample();
        if(osd_open){ const int b=1-ink_front; const struct canvas c={ink[b],MW,MH}; osd_draw(&c); __atomic_thread_fence(__ATOMIC_RELEASE); ink_front=b; }
        if(hud_on || frf_paused){ const int b=1-line_front; const struct canvas c={line_ink[b],HUD_W,HUD_H}; hud_draw(&c); __atomic_thread_fence(__ATOMIC_RELEASE); line_front=b; }
        over_publish();
    }else if((mx!=seen_x || my!=seen_y) && t-move_at>f/200u){ move_at=t; seen_x=mx; seen_y=my; over_publish(); }
}

/* ---- CPU3 */
void frf5_over_take(struct frf5_over *o)
{
    for(unsigned n=0;n<100u;n++){
        const uint32_t q=__atomic_load_n(&over_seq,__ATOMIC_ACQUIRE); if(q&1u)continue;
        const struct frf5_over t=over_box; __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if(__atomic_load_n(&over_seq,__ATOMIC_ACQUIRE)==q){ *o=t; return; }
    }
}
int frf5_over_row(const struct frf5_over *o,uint32_t *row,uint32_t w,uint32_t y)
{
    int did=0;
    for(unsigned i=0;i<2u;i++){
        const struct frf5_view *v=&o->v[i];
        if(!v->on || y<v->y || y>=v->y+v->h*v->sy || v->x+v->w*v->sx>w)continue;
        const uint8_t *p=v->px+(y-v->y)/v->sy*v->w; uint32_t *d=row+v->x; did=1;
        for(uint32_t x=0;x<v->w;x++){
            const uint32_t c=cv_rgb[p[x]<PEN_COUNT?p[x]:0]&0xffffffu;
            for(uint32_t k=0;k<v->sx;k++,d++)
                *d=v->glass?((((c&0xff00ffu)*160u+(*d&0xff00ffu)*96u)>>8)&0xff00ffu)|((((c>>8)&0xffu)*160u+((*d>>8)&0xffu)*96u)&0xff00u):c;
        }
    }
    if(o->ptr_scale && (int)y>=o->ptr_y && y<(uint32_t)o->ptr_y+PTR_N*o->ptr_scale){
        const int r=(int)((y-(uint32_t)o->ptr_y)/o->ptr_scale); did=1;
        for(uint32_t x=0;x<PTR_W*o->ptr_scale && (uint32_t)o->ptr_x+x<w;x++){ const uint32_t c=osd_ptr_pixel((int)(x/o->ptr_scale),r); if(c)row[(uint32_t)o->ptr_x+x]=c&0xffffffu; }
    }
    return did;
}
