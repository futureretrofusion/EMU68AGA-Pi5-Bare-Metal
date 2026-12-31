/* AGA-STORM — custom chip register file, beam counters, DMA/interrupt control.
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Uglavnom moje. Iz WinUAE custom.cpp: setclr i CLXDAT čitanje (kopirano);
 * nekoliko kratkih redaka prevedeno (DMACON maska, VPOSW i njegov LOL reset,
 * duljina framea s LOF, NTSC-ove duge i kratke linije, COPJMP strobe na
 * čitanju, copper idle test); pozicije refresh slota i read-back defaulti.
 *   WinUAE custom.cpp: Copyright 1995-2002 Bernd Schmidt,
 *     Copyright 1995 Alessandro Bissacco, Copyright 2000-2025 Toni Wilen
 * Promijenjeno u odnosu na UAE/WinUAE kod za AGA-STORM 2026.
 * UAE i WinUAE su GPL, kao i ovaj file.
 */
#include <stdlib.h>
#include <stdio.h>
#include <stdarg.h>
#include "internal.h"
#include "tone_tab.h"

/* --------------------------------------------------------------------------
 * logiranje
 * ------------------------------------------------------------------------ */
#ifdef AGA_PISTORM
extern void vkprintf(const char *format, va_list args);
void aga_logf(aga_t *a, const char *fmt, ...)
{
    va_list ap;
    (void)a;
    va_start(ap, fmt);
    vkprintf(fmt, ap);
    va_end(ap);
}
#else
void aga_logf(aga_t *a, const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    if (!a->log) return;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    a->log(a->log_user, buf);
}
#endif

void aga_set_log(aga_t *a, void (*log)(void *user, const char *msg), void *user)
{
    a->log = log;
    a->log_user = user;
}

/* --------------------------------------------------------------------------
 * životni ciklus
 * ------------------------------------------------------------------------ */
/* P132, from the Pi 3/4 core (RC26): 0 AGA, 1 ECS, 2 OCS. Kept outside struct aga, whose layout other objects share. */
int aga_machine_p132;
/* Alice, the ECS Agnus 8372A, the OCS one: what VPOSR says they are */
static inline uint32_t agnus_id(uint32_t ntsc)
{
    static const uint16_t pal[3] = { VPOSR_ID_AGA_PAL, 0x2000, 0x0000 };
    return pal[aga_machine_p132] | (ntsc ? 0x1000u : 0u);
}
aga_t *aga_create(uint8_t *chipram, uint32_t chipram_size, const aga_config_t *cfg)
{
    aga_t *a = (aga_t *)calloc(1, sizeof *a);
    if (!a) return NULL;
    dsk_create(a);
#ifdef AGA_TRACE
    a->trace[0] = (aga_slot_t *)calloc((size_t)AGA_MAX_VPOS * AGA_MAX_HPOS, sizeof(aga_slot_t));
    a->trace[1] = (aga_slot_t *)calloc((size_t)AGA_MAX_VPOS * AGA_MAX_HPOS, sizeof(aga_slot_t));
#endif
    if (cfg) a->cfg = *cfg;
    else { a->cfg.blit_immediate = 1; a->cfg.render = 1; }
    a->chip = chipram;
    a->fb[0] = a->fb_store[0];
    a->fb[1] = a->fb_store[1];
    a->fb_pages = a->fb_pages_req = 2;
    a->fb_done = 1;
    /* chipram_size mora biti potencija dvojke */
    a->chipmask = chipram_size - 1;
    a->ntsc = a->cfg.ntsc;
    aga_reset(a);
    return a;
}

void aga_destroy(aga_t *a)
{
    dsk_destroy(a);
#ifdef AGA_TRACE
    free(a->trace[0]);
    free(a->trace[1]);
#endif
    free(a);
}

void aga_set_hooks(aga_t *a, const aga_hooks_t *hooks)
{
    if (hooks) a->hooks = *hooks;
    else memset(&a->hooks, 0, sizeof a->hooks);
}

/* NTSC linije izmjenjuju duge (228 colour clocks) i kratke (227) - VPOSR-ov
   LOL - liniju po liniju i preko frameova, osim BEAMCON0 LOLDIS (WinUAE
   prebacuje lol na kraju svake linije na isti način). Izmjereno na A1200 u
   NTSC-u (RGB2RTG 981a3c7): hpos $E3 samo na linijama s LOL, 263 linije, i
   LOL linije 1 prebacuje se iz framea u frame. PAL linije su sve 227. */
static inline int line_toggles(const aga_t *a)
{
    return a->ntsc && !(a->beamcon0 & BEAMCON0_LOLDIS);
}

static void set_line_length(aga_t *a)
{
    if (!line_toggles(a))
        a->lol = 0;
    a->maxhpos = (a->ntsc ? AGA_NTSC_HPOS : AGA_PAL_HPOS) + a->lol;
}

static void set_geometry(aga_t *a)
{
    if (a->ntsc) {
        a->maxvpos = AGA_NTSC_VPOS;
        a->vblank_end = AGA_VBLANK_END_NTSC;
        a->sprite_vblank = AGA_SPRITE_VBLANK_NTSC;
    } else {
        a->maxvpos = AGA_PAL_VPOS;
        a->vblank_end = AGA_VBLANK_END_PAL;
        a->sprite_vblank = AGA_SPRITE_VBLANK_PAL;
    }
    set_line_length(a);
}

/* RGB2RTG-ova Gamma i Brightness (0.75-dev47, njegov tools/mktone.py), jedna
   tablica: svaki kanal kroz gamu (tone_tab.h, u 1/65536), pa svjetlina g -
   gain do koljena na x0 = 2/g - 1 i iznad njega parabola s istim nagibom tamo
   i nikakvim na bijelom, koja završava na bijelom:
   y = g x0 + g d - a d^2, d = x - x0, a = g / (2 (1 - x0)). Raste cijelim
   putem, pa skoro-bijele ostaju razdvojene; pravi gain (do 1.115) odrezao je
   svaku vrijednost od 255 / g do bijelog - na 150% od 170. Samo integer. */
int aga_tone_build(uint8_t lut[256], int percent, int gamma)
{
    const uint32_t *gt = tone_gamma[gamma >= 0 && gamma < TONE_GAMMAS ? gamma : 0];
    int64_t pct = percent > 100 ? (percent > 200 ? 200 : percent) : 100;
    int64_t G = pct * 65536 / 100;                          /* gain, 1/65536 */
    int64_t X0 = 200 * 65536 / pct - 65536;                 /* koljeno: 2/g - 1 */
    int64_t A = X0 < 65536 ? G * 65536 / (2 * (65536 - X0)) : 0;
    int ident = 1;
    for (int v = 0; v < 256; v++) {
        int64_t x = gt[v], y;
        if (x <= X0) y = G * x >> 16;
        else {
            int64_t d = x - X0;
            y = (G * X0 >> 16) + (G * d >> 16) - (A * (d * d >> 16) >> 16);
        }
        int64_t o = (y * 255 + 32768) >> 16;
        lut[v] = (uint8_t)(o < 0 ? 0 : o > 255 ? 255 : o);
        if (lut[v] != v) ident = 0;
    }
    return !ident;
}

/* tablica za cfg.bright i cfg.gamma; paleta kroz nju se obnavlja na sljedećoj
   liniji */
static void bright_build(aga_t *a)
{
    a->tone_on = aga_tone_build(a->bright_lut, a->cfg.bright, a->cfg.gamma);
    a->bright_dirty = 1;
}

void aga_reset(aga_t *a)
{
    uint8_t *chip = a->chip;
    uint32_t mask = a->chipmask;
    aga_config_t cfg = a->cfg;
    aga_hooks_t hooks = a->hooks;
    void (*log)(void *, const char *) = a->log;
    void *log_user = a->log_user;
    disk_t *dsk = a->dsk;
    int ecs = a->pf.ecs_mode || aga_machine_p132, ecs_forced = a->pf.ecs_forced || aga_machine_p132;    /* chipset osobnost: vidi ispod */
    int nohold = a->blt.no_hold; /* test prekidač postavljen prije ulaza koji me resetira */
    uint32_t *fb0 = a->fb[0], *fb1 = a->fb[1], *fb2 = a->fb[2]; int fbx = a->fb_external;
    int fbn = a->fb_pages_req;
#ifdef AGA_TRACE
    aga_slot_t *tr0 = a->trace[0], *tr1 = a->trace[1];
#endif

    memset(a, 0, sizeof *a);
    a->blt.no_hold = nohold;
    a->dsk = dsk;
    a->fb[0] = fb0 ? fb0 : a->fb_store[0];
    a->fb[1] = fb1 ? fb1 : a->fb_store[1];
    a->fb[2] = fb2;
    a->fb_external = fbx;
    a->fb_pages = 2;                     /* opet od stranice 0; tri od sljedećeg kraja framea */
    a->fb_pages_req = fbn;
    a->fb_done = 1;
#ifdef AGA_TRACE
    a->trace[0] = tr0;
    a->trace[1] = tr1;
#endif
    dsk_reset(a);
    a->chip = chip;
    a->chipmask = mask;
    a->cfg = cfg;
    a->hooks = hooks;
    a->log = log;
    a->log_user = log_user;
    a->ntsc = cfg.ntsc;
    a->ntsc_strap = cfg.ntsc;
    a->beamcon0 = a->ntsc ? 0 : BEAMCON0_DISPLAYPAL;
    a->win_x0 = a->win_y0 = a->last_win_x0 = a->last_win_y0 = 1 << 20;        /* još nema windowa */
    a->win_x1 = a->win_y1 = a->last_win_x1 = a->last_win_y1 = -(1 << 20);
    set_geometry(a);
    bright_build(a);

    a->lof = 1;
    a->hpos = 0;
    a->vpos = 0;
    beam_publish(a);

    /* Koji chipset predstavljam svojstvo je igre koja će krenuti, ne stanja
       chipseta, pa mora preživjeti memset iznad - sandbox bira mod i ONDA
       ulazi, a ulazak me resetira. pf_reset to čuva i preko svog memseta,
       ali samo čita što je ovdje, pa ova linija uopće omogućuje ECS
       prekidač. */
    a->pf.ecs_mode = ecs;
    a->pf.ecs_forced = ecs_forced;

    cop_reset(a);
    blt_reset(a);
    pf_reset(a);
    spr_reset(a);
    aud_reset(a);
    for (int i = 0; i < 256; i++) a->color[i] = 0;
    aga_update_ipl(a);
    pf_start_line(a);
    cop_start_line(a);
}

/* --------------------------------------------------------------------------
 * helperi
 * ------------------------------------------------------------------------ */
int aga_dma_enabled(const aga_t *a, uint16_t mask)
{
    return (a->dmacon & DMAF_DMAEN) && (a->dmacon & mask);
}

void aga_record_change(aga_t *a, uint32_t reg, uint32_t value)
{
    if (a->nchanges < AGA_LINE_CHANGES) {
        linechange_t *c = &a->changes[a->nchanges++];
        c->hpos = (uint16_t)a->hpos;
        c->reg = (uint16_t)reg;
        c->value = value;
    }
}

static const uint8_t intlevel[15] = {
    1, 1, 1, 2,        /* TBE DSKBLK SOFT PORTS */
    3, 3, 3,           /* COPER VERTB BLIT */
    4, 4, 4, 4,        /* AUD0..3 */
    5, 5,              /* RBF DSKSYN */
    6,                 /* EXTER */
    0
};

/* Pi5 CPU0 guest ACK and CPU2 chipset events can occur concurrently.
 * Sample the live register pair, not a possibly stale published IPL. */
static int p53_live_ipl(const aga_t *a)
{
    const uint16_t ena=__atomic_load_n(&a->intena,__ATOMIC_ACQUIRE);
    if(!(ena&INTF_INTEN))return 0;
    const uint16_t pending=__atomic_load_n(&a->intreq,__ATOMIC_ACQUIRE)&ena&0x3fffu;
    for(int i=13;i>=0;--i)if(pending&(1u<<i))return intlevel[i];
    return 0;
}
void aga_update_ipl(aga_t *a)
{
    const int ipl=p53_live_ipl(a);
    const int prior=__atomic_exchange_n(&a->ipl,ipl,__ATOMIC_ACQ_REL);
    if(ipl!=prior && a->hooks.ipl_changed)a->hooks.ipl_changed(a->hooks.user,ipl);
}
static void p53_atomic_setclr(uint16_t *reg,uint16_t v)
{
    if(v&0x8000u)__atomic_fetch_or(reg,(uint16_t)(v&0x7fffu),__ATOMIC_ACQ_REL);
    else __atomic_fetch_and(reg,(uint16_t)~(v&0x7fffu),__ATOMIC_ACQ_REL);
}

void aga_intreq_set(aga_t *a, uint16_t bits)
{
    __atomic_fetch_or(&a->intreq,(uint16_t)(bits&0x7fffu),__ATOMIC_ACQ_REL);
    aga_update_ipl(a);
}

static void setclr(uint16_t *reg, uint16_t v)
{
    if (v & 0x8000) *reg |= v & 0x7FFF;
    else            *reg &= ~(v & 0x7FFF);
}

/* --------------------------------------------------------------------------
 * čitanja registara
 * ------------------------------------------------------------------------ */
static uint16_t ext_read(aga_t *a, uint32_t reg, uint16_t dflt)
{
    if (a->hooks.ext_read) return a->hooks.ext_read(a->hooks.user, reg);
    return dflt;
}

uint16_t aga_custom_rget(aga_t *a, uint32_t reg)
{
    reg &= 0x1FE;
    switch (reg) {
    case BLTDDAT:  return a->blt.ddat;
    case DMACONR:  return (a->dmacon & 0x07FF) | blt_dmaconr_bits(a);
    case VPOSR: {
        /* ID je chipov PAL/NTSC strap, što god BEAMCON0 od njega napravio:
           PAL Alice prebačen na NTSC još čita $23, NTSC $33 (WinUAE postavlja
           bit iz svoje NTSC postavke, ne iz BEAMCON0) */
        uint16_t v = (agnus_id(a->ntsc_strap));
        v |= (a->lof ? 0x8000 : 0);
        v |= a->lol ? VPOSR_LOL : 0;
        v |= (a->vpos >> 8) & 7;
        return v;
    }
    case VHPOSR:   return (uint16_t)(((a->vpos & 0xFF) << 8) | (a->hpos & 0xFF));
    case DSKDATR: { uint16_t v; if (dsk_read(a, reg, &v)) return v; return ext_read(a, reg, 0); }
    case JOY0DAT:  return ext_read(a, reg, 0);
    case JOY1DAT:  return ext_read(a, reg, 0);
    case CLXDAT: {
        /* čitaj i čisti; bit 15 je neiskorišten i čita se kao 1 (WinUAE).
           Program koji ga čita želi kolizije: računaj ih za sljedeće
           frameove */
        uint16_t v = a->clxdat | 0x8000;
        a->clxdat = 0;
        a->clx_frames = CLX_FRAMES;
        return v;
    }
    case ADKCONR:  return a->adkcon;
    case POT0DAT:  return ext_read(a, reg, 0);
    case POT1DAT:  return ext_read(a, reg, 0);
    case POTGOR:   return ext_read(a, reg, 0xFF00);
    case SERDATR:  return ext_read(a, reg, 0x3000);   /* TBE | TSRE */
    case DSKBYTR: { uint16_t v; if (dsk_read(a, reg, &v)) return v; return ext_read(a, reg, 0); }
    case INTENAR:  return __atomic_load_n(&a->intena,__ATOMIC_ACQUIRE)&0x7fffu;
    case INTREQR:  return __atomic_load_n(&a->intreq,__ATOMIC_ACQUIRE)&0x7fffu;
    case DENISEID: return aga_machine_p132 == 1 ? 0xfffcu : aga_machine_p132 ? 0xffffu : DENISEID_LISA;
    case HHPOSR:   return 0;
    case COPINS:   return 0;
    case COPJMP1:
    case COPJMP2:
        /* Chipset strobea COPJMP na svakom pristupu, na čitanju kao i na
           upisu (WinUAE custom_wget_1). Bubble Bobble započinje svoju copper
           listu s MOVE.W $DFF088,D0 (našao RGB2RTG bc4c93d). Ovdje dolazi
           samo 68k: dijagnostika koja želi vrijednosti registara bez side
           effecta čita aga_peek_reg. Vrijednost je zadnja na busu; ovdje 0,
           kao za ostale write-only registre. */
        cop_strobe(a, reg == COPJMP1 ? 1 : 2);
        return 0;
    default:
        /* write-only registri se čitaju kao zadnja vrijednost na data busu; ovdje 0 */
        return 0;
    }
}

uint32_t aga_read(aga_t *a, uint32_t addr, int size)
{
    uint32_t reg = addr & 0x1FF;
    switch (size) {
    case 1: {
        uint16_t w = aga_custom_rget(a, reg & 0x1FE);
        return (reg & 1) ? (w & 0xFF) : (w >> 8);
    }
    case 2:
        return aga_custom_rget(a, reg);
    default:
        return ((uint32_t)aga_custom_rget(a, reg) << 16) | aga_custom_rget(a, reg + 2);
    }
}

/* --------------------------------------------------------------------------
 * upisi registara
 * ------------------------------------------------------------------------ */
static void DMACON_write(aga_t *a, uint16_t v)
{
    a->dma_log[a->dma_log_head & 7] =
        (uint32_t)v | (a->cop.in_move ? 0x10000u : 0)
        | ((uint32_t)(a->frame & 0x7FFF) << 17);
    a->dma_log_head++;
    uint16_t old = a->dmacon;
    uint16_t nv = old;
    setclr(&nv, v & 0x87FF);
    nv &= 0x07FF;
    a->dmacon = nv;
    if ((old ^ nv) & (DMAF_AUDEN | DMAF_DMAEN))
        aud_dmacon_changed(a, old, nv);
    /* audio DMA bitove glue može zrcaliti na pravu Paulu */
    if (a->hooks.ext_write && (v & (DMAF_AUDEN | DMAF_DMAEN)))
        a->hooks.ext_write(a->hooks.user, DMACON, v);
    if (!(old & DMAF_COPEN) && (nv & DMAF_COPEN) && (nv & DMAF_DMAEN)) {
        /* copper DMA uključen: nastavlja odakle je */
    }
    /* BLTPRI nema učinka s immediate blitterom */
}

static void INTENA_write(aga_t *a, uint16_t v)
{
    p53_atomic_setclr(&a->intena,v);
    /* glue zrcali izvore pravog hardwarea (PORTS/EXTER) na pravu Paulu */
    if (a->hooks.ext_write) a->hooks.ext_write(a->hooks.user, INTENA, v);
    aga_update_ipl(a);
}

static void INTREQ_write(aga_t *a, uint16_t v)
{
    if (!(v & 0x8000) && (v & INTF_BLIT)) {
        /* jedan acknowledge za dva gotova blita: prekid je progutan */
        if (a->blt.fin_count - a->blt.acked_fin >= 2) { a->blt.lost++; a->blt.lost_frame = (uint32_t)a->frame; }
        a->blt.acked_fin = a->blt.fin_count;
    }
    p53_atomic_setclr(&a->intreq,v&0xbfffu);
    /* BLIT acknowledge čisti sve dovršetke koje nađe, kao na hardwareu. Dva
       pokušaja da se zaštiti program koji pokrene sljedeći blit prije nego
       potvrdi zadnji (Synergyjev chunky-to-planar lanac, koji je tako izgubio
       dovršetak na termički prigušenom CM4) slomila su Banshee u roku od 20
       sekundi: držanje dovršetka natrag do sljedećeg acknowledgea, i ponovno
       dizanje dovršetka koji je došao nakon programa zadnjeg INTREQR čitanja.
       Banshee ostavlja BLIT na čekanju i potvrđuje u bulku, pa je u svakom
       slučaju dobio dodatne BLIT prekide i njegovi background-restore
       blitovi su nestali - crni pravokutnici preko mora. Brojači iznad još
       kažu kad je acknowledge nešto progutao. */
    if (a->hooks.ext_write && !(v & 0x8000) && (v & (INTF_PORTS | INTF_EXTER))) {
        /* proslijedi čišćenja zrcaljenih prekidnih bitova pravog hardwarea */
        a->hooks.ext_write(a->hooks.user, INTREQ, v & (INTF_PORTS | INTF_EXTER));
    }
    aga_update_ipl(a);
}

void aga_custom_wput(aga_t *a, uint32_t reg, uint16_t v)
{
    reg &= 0x1FE;
    a->regs[reg >> 1] = v;

    if (reg >= COLOR00 && reg < COLOR00 + 64) {
        pf_color_write(a, (reg - COLOR00) >> 1, v, a->hpos);
        return;
    }
    if (reg >= BLTCON0 && reg <= BLTADAT) {
        blt_write(a, reg, v);
        return;
    }
    if (reg >= AUD0LCH && reg < AUD0LCH + 4 * 16) {
        aud_write(a, reg, v);
        return;
    }
    if (reg >= SPR0PTH && reg < SPR0POS + 8 * 8) {
        spr_write(a, reg, v);
        return;
    }
    if ((reg >= BPL1PTH && reg < BPL1PTH + 8 * 4) || (reg >= BPLCON0 && reg <= CLXCON2 && reg != CLXCON2)
        || (reg >= BPL1DAT && reg < BPL1DAT + 16) || reg == DIWSTRT || reg == DIWSTOP
        || reg == DDFSTRT || reg == DDFSTOP || reg == DIWHIGH || reg == FMODE) {
        pf_write(a, reg, v, a->hpos);
        return;
    }

    switch (reg) {
    case DSKPTH: case DSKPTL: case DSKLEN: case DSKDAT: case DSKSYNC:
        if (dsk_write(a, reg, v)) break;
        /* fall through */
    case SERDAT: case SERPER: case POTGO: case JOYTEST:
        if (a->hooks.ext_write) a->hooks.ext_write(a->hooks.user, reg, v);
        break;
    case REFPTR: break;
    case VPOSW:
        a->lof = (v & 0x8000) ? 1 : 0;
        /* Upis resetira LOL što god kaže njegov bit 7: ova linija postaje
           kratka i linije se odatle nastave izmjenjivati (WinUAE VPOSW, koje
           to ima od svakog NTSC Agnusa i od ECS/AGA u NTSC-u) */
        if (a->lol) {
            a->lol = 0;
            set_line_length(a);
        }
        a->vpos = (a->vpos & 0xFF) | ((v & 7) << 8);
        beam_publish(a);
        break;
    case VHPOSW:
        a->vpos = (a->vpos & 0x700) | (v >> 8);
        beam_publish(a);
        break;
    case COPCON:
        a->copcon = v;
        a->cop.danger = (v & 2) ? 1 : 0;
        break;
    case STREQU: case STRVBL: case STRHOR: case STRLONG: break;
    case COP1LCH: cop_write_lc(a, 1, 1, v); break;
    case COP1LCL: cop_write_lc(a, 1, 0, v); break;
    case COP2LCH: cop_write_lc(a, 2, 1, v); break;
    case COP2LCL: cop_write_lc(a, 2, 0, v); break;
    case COPJMP1: cop_strobe(a, 1); break;
    case COPJMP2: cop_strobe(a, 2); break;
    case COPINS: break;
    case DMACON: DMACON_write(a, v); break;
    case CLXCON:
        a->clxcon = v;
        a->clxcon2 &= ~(0x40 | 0x80);  /* upis CLXCONa čisti CLXCON2 sprite bitove */
        break;
    case CLXCON2: a->clxcon2 = v; break;
    case INTENA: INTENA_write(a, v); break;
    case INTREQ: INTREQ_write(a, v); break;
    case ADKCON:
        setclr(&a->adkcon, v);
        if (a->hooks.ext_write) a->hooks.ext_write(a->hooks.user, reg, v);
        break;
    case BEAMCON0:
        if (aga_machine_p132 == 2) break;        /* OCS has none */
        a->bc0_log[a->bc0_log_head & 7] =
            (uint32_t)v | (a->cop.in_move ? 0x10000u : 0)
            | ((uint32_t)(a->frame & 0x7FFF) << 17);
        a->bc0_log_head++;
        /* Registar prima vrijednost odmah, frame NE mijenja veličinu dok
           sljedeći ne krene: Agnus zakvači timing na vrhu framea, i WinUAE
           radi isto (init_hz iz vsync handlera). Worms: The Director's Cut
           piše BEAMCON0 dvaput u jednom frameu, prvo s PAL bitom clear pa s
           postavljenim; promjena geometrije na prvom od tih ostavila me u
           NTSC-u - 263 linije - dok je igra nastavila čekati PAL raster liniju
           koja više nije mogla doći, i ekran je ostao crn zauvijek. */
        a->beamcon0 = v;
        break;
    case HTOTAL: case HSSTOP: case HBSTRT: case HBSTOP: case VTOTAL: case VSSTOP:
    case VBSTRT: case VBSTOP: case HSSTRT: case VSSTRT: case HCENTER:
    case SPRHSTRT: case SPRHSTOP: case BPLHSTRT: case BPLHSTOP: case HHPOSW:
    case BPLHMOD: case SPRHPTH: case SPRHPTL: case BPLHPTH: case BPLHPTL:
    case NOOP:
        break;
    case 0x1F2:              /* AGA-STORM kontrolni registar (nije Amiga registar) */
        a->aga_ctrl = v;
        break;
    case 0x1F4: a->aga_win[0] = v; break;   /* window x (RTG screen pikseli) */
    case 0x1F6: a->aga_win[1] = v; break;   /* window y */
    case 0x1F8: a->aga_win[2] = v; break;   /* širina windowa */
    case 0x1FA: a->aga_win[3] = v; break;   /* visina windowa */
    default:
        break;
    }
}

void aga_write(aga_t *a, uint32_t addr, uint32_t value, int size)
{
    uint32_t reg = addr & 0x1FF;
    switch (size) {
    case 1:
        /* bajt upisi u custom registre pišu bajt u obje polovice (bus ponašanje) */
        aga_custom_wput(a, reg & 0x1FE, (uint16_t)((value & 0xFF) | ((value & 0xFF) << 8)));
        break;
    case 2:
        aga_custom_wput(a, reg, (uint16_t)value);
        break;
    default:
        aga_custom_wput(a, reg, (uint16_t)(value >> 16));
        aga_custom_wput(a, reg + 2, (uint16_t)value);
        break;
    }
}

/* --------------------------------------------------------------------------
 * zraka
 * ------------------------------------------------------------------------ */
static void end_of_line(aga_t *a)
{
    cop_sync(a, a->maxhpos);
    pf_sync(a, a->maxhpos);
    pf_finish_line(a);
    aud_line_tick(a);
    dsk_line_tick(a);
    a->nchanges = 0;
}

const aga_slot_t *aga_dma_trace(const aga_t *a)
{
#ifdef AGA_TRACE
    return a->trace[a->trace_cur ^ 1];   /* frame koji je upravo dovršen */
#else
    (void)a;
    return 0;
#endif
}

/* najviše ovoliko frameova preskočenih u nizu, pa se jedan nacrta: stroj
   koji zaostaje sekundama ipak pokazuje 12 frameova u sekundi, ne mirnu
   sliku */
#define SKIP_RUN_MAX 3

static void end_of_frame(aga_t *a)
{
    /* frame koji sada počinje je onaj koji dobije novi timing */
    {
        int want_ntsc = (a->beamcon0 & BEAMCON0_DISPLAYPAL) ? 0 : 1;
        if (want_ntsc != a->ntsc) { a->ntsc = want_ntsc; set_geometry(a); aud_clock(a); }
    }
    a->frame++;
    a->frame_done_count++;
    a->last_display_lines = a->display_lines;
    a->display_lines = 0;
    a->last_win_x0 = a->win_x0; a->last_win_x1 = a->win_x1;
    a->last_win_y0 = a->win_y0; a->last_win_y1 = a->win_y1;
    a->win_x0 = a->win_y0 = 1 << 20;
    a->win_x1 = a->win_y1 = -(1 << 20);
    a->last_frame_data = a->pf_data_nonzero;
    a->pf_data_nonzero = 0;
    if (a->clx_frames > 0) a->clx_frames--;
    if (a->frame_skip) {
        /* ništa novo nije nacrtano: ostavi gotovu stranicu gdje jest */
        a->frames_skipped++;
    } else {
        /* kruži stranicama: dvije, ili tri za hostov Frame blend
           (aga_set_pages) - promjena od ovog kraja framea */
        a->fb_done = a->fb_cur;
        a->fb_pages = a->fb_pages_req == 3 && a->fb[2] ? 3 : 2;
        a->fb_cur = a->fb_cur + 1 < a->fb_pages ? a->fb_cur + 1 : 0;
#ifdef AGA_TRACE
        a->trace_cur ^= 1;
        if (a->trace[a->trace_cur])
            memset(a->trace[a->trace_cur], 0, (size_t)AGA_MAX_VPOS * AGA_MAX_HPOS * sizeof(aga_slot_t));
#endif
    }
    a->last_skipped = a->frame_skip;              /* frame koji je upravo završio */
    int src_rate = a->ntsc ? 60 : 50;
    if (a->rate_want > 0 && a->rate_want < src_rate && !(a->pf.bplcon0 & BPLCON0_LACE)
        && !(a->cfg.collisions || a->clx_frames > 0)) {
        a->rate_acc += a->rate_want;
        if (a->rate_acc >= src_rate) { a->rate_acc -= src_rate; a->frame_skip = 0; }
        else a->frame_skip = 1;
        a->skip_run = 0;
    } else if (a->skip_req && !a->rate_want && a->skip_run < SKIP_RUN_MAX && !(a->cfg.collisions || a->clx_frames > 0)) {
        a->frame_skip = 1;
        a->skip_run++;
    } else {
        a->frame_skip = 0;
        a->skip_run = 0;
    }
    /* Flicker fixer: gotov frame, za hosta - pa frame koji sada počinje,
       woven ako je interlaced (LOF je već svoj: line loop ga je prebacio
       prije nego me je zvao) */
    a->weave_done = a->weave_now;
    a->weave_done_row = a->weave_row;
    a->field_done = a->field_now;
    {
        int woven = a->cfg.weave && a->cfg.render && (a->pf.bplcon0 & BPLCON0_LACE)
                    && a->fb[1] == a->fb[0] + AGA_OUT_W * AGA_OUT_H;
        a->weave_fill = woven && !a->weave_now;
        a->weave_now = woven;
        a->weave_row = a->lof ? 0 : 1;
        a->field_now = (a->pf.bplcon0 & BPLCON0_LACE) ? (a->lof ? 1 : 2) : 0;
    }
    if (a->hooks.frame_done) a->hooks.frame_done(a->hooks.user);
}

/* Najdulje što vertikalni blank prekid čeka copper (vidi ispod); 0 ga diže na
   početku linije 0 opet, kako je bilo prije */
#ifndef VERTB_HOLD_MAX_LINES
#define VERTB_HOLD_MAX_LINES 8
#endif

static void start_of_line(aga_t *a, int vsync)
{
    if (vsync) {
        /* početak vertikalnog blanka: kraj framea, ne prolazak brojača linija
           kroz 0 - nakon obavijanja s 2047 frame ide dalje (WinUAE: VERTB i
           COPJMP1 samo s kraja framea; RGB2RTG 0.76-dev71, EMM #2179). VERTB
           se i na pravom Agnusu diže ovdje, ali pravi 68k tada treba daleko
           dulje od coppera da bilo kamo stigne: copper odradi setup blok na
           vrhu svoje liste (pointeri, moduli, paleta) u prvim colour clocks
           linije, davno prije nego ijedan interrupt handler može dotaknuti tu
           listu. Emu68 odgovara u mikrosekundama, na drugom coreu, dok ovaj
           copper radi Amiginim tempom - pa bi handler koji prepiše listu mogao
           to učiniti POD copperom. Roguecraft DX mijenja svoje ekrane iz svog
           vertikalnog blank handlera, pišući svaki bitplane pointer kao dvije
           riječi: copper je čitao nove visoke riječi sa starim niskim,
           dohvatio pet planeova s pogrešnih mjesta, i cijeli frameovi treptali
           su s pomaknutim HUD komadima i zbrkanom bojom (2026-09-28). Zato
           VERTB čeka dok copper nije idle - blokiran na WAIT-u za kasniju
           liniju, zaustavljen, isključen, ili čeka blitter - i nikad preko
           VERTB_HOLD_MAX_LINES. Vidi cck_step. */
        a->vertb_hold = 1;
        cop_vsync(a);
        spr_vsync(a);
        pf_vsync(a);
    }
    pf_start_line(a);
    cop_start_line(a);
    spr_start_line(a);
    a->sprline_valid = 0;
    a->sprclx_valid = 0;
}

static inline void cck_step(aga_t *a)
{
    int h = a->hpos;
    /* copper: jedan pristup na dva colour clocka (parni ciklusi). Samo kad
       može djelovati: čekajući kasniju liniju, zaustavljen, s copper DMA off
       ili čekajući zauzet blitter, cop_sync bi se vratio odmah - nakon što
       zabilježi cikluse koje je dobio, što se ovdje radi umjesto toga. To je
       bilo 36,000 poziva po frameu u Reshoot Proxima 3, petina posla chipset
       corea, bez ikakvog učinka. */
    if (!(h & 1)) {
        copper_t *c = &a->cop;
        int idle = (a->dmacon & (DMAF_DMAEN | DMAF_COPEN)) != (DMAF_DMAEN | DMAF_COPEN)
                || c->state == COP_stop
                || (c->state == COP_wait && (a->vpos & c->vmask) < c->vcmp)
                || (c->state == COP_bltwait && a->blt.busy);
        /* ... i WAIT na ovoj liniji prije colour clocka na kojem se budi
           (cop_wait_wake; RGB2RTG 0.75: Jim Power čeka mjesto na gotovo
           svakoj liniji). Nije idle za VERTB hold ispod: copper je tamo još
           nasred posla svoje linije. */
        int skip = idle || (c->state == COP_wait && c->wake_ok && c->wake_seq == a->line_no &&
                            h >= c->wake_from && h < c->wake_h && !c->delay);
        if (skip) { if (c->last_hpos < h + 1) c->last_hpos = h + 1; }
        else cop_sync(a, h + 1);
        if (a->vertb_hold && (idle || a->vpos >= VERTB_HOLD_MAX_LINES)) {
            a->vertb_hold = 0;
            aga_intreq_set(a, INTF_VERTB);
        }
    }
    /* sprite DMA slotovi 0x15..0x34 */
    if (h >= 3 && h <= 9 && (h & 1)) aga_trace_at(a, h, AGA_DMA_REFRESH, REFPTR, 0);
    if (h >= 0x19 && h < 0x19 + 4 * AGA_MAX_SPRITES && ((h - 0x19) & 1) == 0) spr_dma_slot(a, h);   /* na neparnima ne radi ništa */
    /* audio DMA slotovi 0x0D,0x0F,0x11,0x13 */
    if (h >= 0x0D && h <= 0x13 && (h & 1)) aud_dma_slot(a, h);
}

void aga_run_cycles(aga_t *a, int cck)
{
    while (cck-- > 0) {
        cck_step(a);
        a->hpos++;
        if (a->hpos >= a->maxhpos) {
            a->frame_cck += (uint32_t)a->maxhpos;   /* duljina ove linije, duga ili kratka */
            end_of_line(a);
            a->hpos = 0;
            /* Brojač linija je 11 bitova i frame završava samo gdje je JEDNAK
               zadnjoj liniji (WinUAE: vpos &= 2047, pa vpos == maxvpos + lof
               ili maxvpos_long). Brojač stavljen preko toga - s VPOSW ovdje,
               gdje se veličina framea mijenja samo na njegovom početku - broji
               dalje do 2047, obavi se i završi na zadnjoj liniji nakon toga,
               bez vertikalnog blanka i bez copper restarta između: do 130 ms.
               Prije je završavao frame odmah. Iz RGB2RTG 0.76-dev71 (EMM
               #2179), gdje je programabilna zraka isključena ispod PAL-ove
               zadnje linije stigla tamo; njegovi dijelovi za tu zraku su samo
               RGB2RTG-ovi. */
            a->vpos = (a->vpos + 1) & 0x7FF;
            a->line_no++;
            int lines = a->maxvpos + (a->lof ? 1 : 0), vsync = 0;
            if (a->vpos == lines || a->vpos == a->maxvpos + 1) {
                a->vpos = 0;
                vsync = 1;
                a->last_frame_cck = a->frame_cck;
                a->frame_cck = 0;
                /* LOF se prebacuje samo u interlaceu i inače se zadrži, kao
                   na chipu (WinUAE custom.cpp: lof_store se prebacuje pod
                   BPLCON0 LACE, bez else). Program koji izađe iz interlacea
                   na kratkom frameu, ili napiše VPOSW s LOF clear, od tada
                   vrti 312-linijske PAL frameove; core je forsirao 313 od
                   svoje prve verzije (RGB2RTG 0.76-dev72, 551c1ea: Exit
                   Planet Dust part 2) */
                if (a->pf.bplcon0 & BPLCON0_LACE) a->lof ^= 1;
                end_of_frame(a);
            }
            if (line_toggles(a))
                a->lol ^= 1;
            set_line_length(a);
            start_of_line(a, vsync);
        }
        beam_publish(a);
    }
}

void aga_run_line(aga_t *a)
{
    /* barem jedan: VPOSW koji završi dugu liniju na njezinom zadnjem colour
       clocku ostavi hpos NA novom kraju, a korak nakon njega zatvori liniju */
    int left = a->maxhpos - a->hpos;
    aga_run_cycles(a, left > 0 ? left : 1);
}

void aga_run_frame(aga_t *a)
{
    int target = a->frame + 1;
    while (a->frame < target) aga_run_line(a);
}

/* --------------------------------------------------------------------------
 * status
 * ------------------------------------------------------------------------ */
int aga_last_frame_display_lines(const aga_t *a) { return a->last_display_lines; }
int aga_last_frame_had_data(const aga_t *a)      { return a->last_frame_data; }
int aga_last_frame_window(const aga_t *a, int *x0, int *x1, int *y0, int *y1)
{
    *x0 = a->last_win_x0; *x1 = a->last_win_x1;
    *y0 = a->last_win_y0; *y1 = a->last_win_y1;
    return a->last_win_x0 <= a->last_win_x1;
}
uint32_t aga_blit_count(const aga_t *a)          { return a->blit_count; }
int aga_native_active(const aga_t *a)
{
    if (a->aga_ctrl & 0x0002) return 1;               /* windowed: uvijek prezentiraj frame */
    if (a->aga_ctrl & 0x8000) return !(a->aga_ctrl & 1);
    return a->last_display_lines > 0;
}
int aga_window_mode(const aga_t *a, int *x, int *y, int *w, int *h)
{
    if (x) *x = a->aga_win[0];
    if (y) *y = a->aga_win[1];
    if (w) *w = a->aga_win[2];
    if (h) *h = a->aga_win[3];
    return (a->aga_ctrl & 0x0002) ? 1 : 0;
}
int aga_get_ipl(const aga_t *a)          { return p53_live_ipl(a); }
int aga_get_vpos(const aga_t *a)         { return a->vpos; }
int aga_get_hpos(const aga_t *a)         { return a->hpos; }
int aga_frame_count(const aga_t *a)      { return a->frame; }
int aga_lines_per_frame(const aga_t *a)  { return a->maxvpos + (a->lof ? 1 : 0); }
/* Duljina zadnjeg cijelog framea u colour clocks, svaka linija brojena kako
   je tekla: 313 x 227 = 71051 za PAL, 70824 za 312-linijski PAL frame,
   NTSC-ove duge i kratke linije, programabilne zrake vlastite. 0 prije
   prvog. */
uint32_t aga_last_frame_cck(const aga_t *a) { return a->last_frame_cck; }
int aga_cycles_per_line(const aga_t *a)  { return a->maxhpos; }   /* ove linije: 227, ili 228 s LOL */
const uint32_t *aga_framebuffer(const aga_t *a) { return a->fb[a->fb_done]; }
int aga_frame_page(const aga_t *a) { return a->fb_done; }
int aga_live_page(const aga_t *a) { return a->fb_cur; }
uint32_t *aga_framebuffer_live(aga_t *a) { return a->fb[a->fb_cur]; }
/* Lock-free čitanje zrake.
 *
 * VPOSR i VHPOSR su daleko najvrući registri koje pravi Amiga program čita:
 * svaka kratka odgoda je čekanje zrake. Izmjereno na hardwareu s AGA WHDLoad
 * igrom koja se učitava, 2,173,700 čitanja u sekundi - 43,000 po frameu - iz
 * desetak različitih dvostrukih instrukcijskih loopova u ROM-u i u fast RAMu
 * odjednom. Uzimanje chipset mutexa za svako od njih natjeralo bi stroj da
 * provede sve vrijeme u trap putu, i ispalilo bi dva milijuna cross-core SEV-
 * ova u sekundi na core koji stvarno vrti chipset.
 *
 * Ništa ovdje ne treba lock - ali vpos i hpos moraju doći iz istog trenutka,
 * pa se čitaju kao JEDNA riječ koju chipset thread objavi nakon svakog colour
 * clocka (beam_publish). Najgore što čitatelj u utrci dobije je pozicija
 * nekoliko colour clockova stara, što se ne razlikuje od čitanja registra
 * trenutak prije. Čitani kao dva polja, čitatelj bi mogao dobiti liniju iz
 * jednog trenutka i poziciju na njoj iz drugog, a zraka bi onda otišla liniju
 * natrag između dva čitanja (beam_publish ima priču).
 */
int aga_is_beam_reg(uint32_t reg) { reg &= 0x1FE; return reg == VPOSR || reg == VHPOSR; }

/* add_cck: colour clocks protekli od zadnjeg koraka chipset threada.
 *
 * Loop pomiče zraku CHUNK_CCK po koraku, pa bez ovoga hpos poprima samo
 * vrijednosti 8 razmaknute. Čekanje zrake testira TOČNU vodoravnu poziciju -
 * `move.b $dff007,d0 / cmp.b d1,d0 / bne` - a 7 ciljeva od 8 nikad se ne
 * proizvede. Faza luta za maxhpos mod CHUNK_CCK svake linije, pa loop ipak
 * jednom uhvati svoju vrijednost, ali samo svakih nekoliko linija: svako
 * kratko čekanje zrake u stroju tiho postane nekoliko linija dugo.
 *
 * Pomak chipseta za jedan clock po koraku to bi popravio i koštao core 3
 * osam puta više posla. Interpolacija na mjestu čitanja košta dijeljenje, a
 * tempo je prema istom clocku, pa je odgovor točan.
 *
 * same_line: nikad preko kraja linije na kojoj je snimka. Program koji čeka
 * da zraka napusti liniju Y i onda crta preko podataka linije Y očekuje
 * liniju Y na ekranu, a ovdje se linija crta kad je core DOVRŠI (Nexus 7
 * Gouraud scena držala je odrezanu liniju dok se lead tamo nije zaustavio).
 * Limit se mjeri na istoj snimci kao i vrijednost: glue je prije uzimao hpos
 * za to odvojeno, a kad je core zakoračio između, vrijednost je prešla u
 * sljedeću liniju a čitanje nakon nje bilo je vraćeno - vidi beam_publish.
 */
uint32_t aga_beam_word(const aga_t *a)
{
    return __atomic_load_n(&a->beam_word, __ATOMIC_ACQUIRE);
}

uint32_t aga_beam_value(const aga_t *a, uint32_t bw, uint32_t reg, int size, uint32_t add_cck, int same_line)
{
    uint32_t vpos = (bw >> 16) & 0x7FF, hpos = bw & 0x1FF;
    int lol = (bw >> 30) & 1, lof = (int)(bw >> 31);
    if (add_cck) {
        /* liniju po liniju: NTSC izmjenjuje 228 i 227 colour clocks, pa jedno
           dijeljenje duljinom linije više ne kaže gdje je zraka */
        uint32_t base = a->ntsc ? AGA_NTSC_HPOS : AGA_PAL_HPOS;
        uint32_t maxv = (uint32_t)a->maxvpos + (lof ? 1 : 0);
        if (!maxv) maxv = 313;
        uint32_t cur = base + (uint32_t)lol;      /* duljina ove linije (maxhpos) */
        if (same_line) {
            if (hpos + 1 >= cur) add_cck = 0;     /* između linija: crta se SADA */
            else if (hpos + add_cck >= cur) add_cck = cur - 1 - hpos;
        }
        hpos += add_cck;
        if (hpos < cur) {
            /* još na ovoj liniji */
        } else if (!line_toggles(a)) {
            /* ova linija prva, na svojoj duljini: BEAMCON0 LOLDIS napisan na
               dugoj NTSC liniji ostavi je 228 clockova, linije nakon nje 227 */
            hpos -= cur;
            vpos++;
            lol = 0;
            vpos += hpos / base;
            hpos %= base;
        } else {
            /* prvo cijeli parovi linija (jedna duga, jedna kratka: LOL je gdje
               je bio), pa najviše dvije pojedinačne linije */
            uint32_t pairs = hpos / (2 * base + 1);
            hpos -= pairs * (2 * base + 1);
            vpos += 2 * pairs;
            while (hpos >= base + (uint32_t)lol) {
                hpos -= base + (uint32_t)lol;
                vpos++;
                lol ^= 1;
            }
        }
        if (vpos >= maxv) vpos %= maxv;
    }
    uint16_t vposr  = (uint16_t)((agnus_id(a->ntsc_strap))
                                 | (lof ? 0x8000 : 0) | (lol ? VPOSR_LOL : 0) | ((vpos >> 8) & 7));
    uint16_t vhposr = (uint16_t)(((vpos & 0xFF) << 8) | (hpos & 0xFF));
    uint16_t w = ((reg & 0x1FE) == VPOSR) ? vposr : vhposr;
    switch (size) {
    case 1:  return (reg & 1) ? (w & 0xFF) : (w >> 8);
    case 4:  return ((uint32_t)vposr << 16) | vhposr;   /* longword na $DFF004 */
    default: return w;
    }
}

uint32_t aga_peek_beam_at(const aga_t *a, uint32_t reg, int size, uint32_t add_cck, int same_line)
{
    return aga_beam_value(a, aga_beam_word(a), reg, size, add_cck, same_line);
}

uint32_t aga_peek_beam(const aga_t *a, uint32_t reg, int size)
{
    return aga_beam_value(a, aga_beam_word(a), reg, size, 0, 0);
}

uint16_t aga_peek_reg(const aga_t *a, uint32_t reg) { return a->regs[(reg & 0x1FE) >> 1]; }
uint16_t aga_peek_dmacon(const aga_t *a) { return a->dmacon; }
uint32_t aga_peek_fetch_stat(const aga_t *a, int i) { return a->dbg_fetch[i & 7]; }
uint32_t aga_peek_audirq(const aga_t *a, int i) { return (unsigned)i < 5 ? a->dbg_audirq[i] : 0; }
/* Dijagnostika: jedan uređeni log događaja koji odlučuju sudbinu BPLCON0.
   A = type<<24 | frame; B = value<<16 | vpos<<7 | hpos>>1. Tipovi: 1 CPU
   BPLCON0, 2 CPU COP1LC, 3 CPU COP2LC, 4 CPU COPJMP1, 5 CPU COPJMP2, 6 CPU
   DMACON, 7 copper BPLCON0, 8 copper restart (COP1LC niska riječ), 9 copper
   COPJMP. Prvi CPU BPLCON0 s bitplaneovima (trigger) zamrzne 16 događaja
   prije njega i log onda uzima još 32. */
void aga_dbg_event(aga_t *a, int type, uint16_t value, int trigger)
{
    uint32_t ea = ((uint32_t)type << 24) | ((uint32_t)a->frame & 0xFFFFFF);
    uint32_t eb = ((uint32_t)value << 16) | (((uint32_t)a->vpos & 0x1FF) << 7) | (((uint32_t)a->hpos >> 1) & 0x7F);
    if (!a->ev_trig) {
        uint32_t k = a->ev_pre_n++ & 15;
        a->ev_pre[k][0] = ea; a->ev_pre[k][1] = eb;
        if (trigger) {
            uint32_t n = a->ev_pre_n < 16 ? a->ev_pre_n : 16;
            for (uint32_t i = 0; i < n; i++) {           /* najstariji prvi, trigger zadnji */
                uint32_t j = (a->ev_pre_n - n + i) & 15;
                a->ev_log[i][0] = a->ev_pre[j][0]; a->ev_log[i][1] = a->ev_pre[j][1];
            }
            a->ev_log_n = n;
            a->ev_trig = 1;
        }
    } else if (a->ev_log_n < 48) {
        a->ev_log[a->ev_log_n][0] = ea; a->ev_log[a->ev_log_n][1] = eb;
        a->ev_log_n++;
    }
}
void aga_dbg_event_cpu(aga_t *a, uint32_t reg, uint16_t value)
{
    switch (reg & 0x1FE) {
    case 0x100: aga_dbg_event(a, 1, value, (value & 0x7010) != 0); break;
    case 0x080: case 0x082: aga_dbg_event(a, 2, value, 0); break;
    case 0x084: case 0x086: aga_dbg_event(a, 3, value, 0); break;
    case 0x088: aga_dbg_event(a, 4, value, 0); break;
    case 0x08A: aga_dbg_event(a, 5, value, 0); break;
    case 0x096: aga_dbg_event(a, 6, value, 0); break;
    default: break;
    }
}
uint32_t aga_peek_evlog(const aga_t *a, int i)
{
    if (i == 0) return a->ev_log_n;
    i--;
    return (i >= 0 && i < 96) ? a->ev_log[i >> 1][i & 1] : 0;
}

/* i 0-7: adrese restarta, 8-15: njihovi frameovi, 16: koliko, 17-20: copper
   BPLCON0 n/pc/val/frame */
uint32_t aga_peek_copdbg(const aga_t *a, int i)
{
    if (i < 8)  return a->dbg_coprs_addr[(a->dbg_coprs_n - 1 - (uint32_t)i) & 7];   /* 0 = najnoviji */
    if (i < 16) return a->dbg_coprs_frame[(a->dbg_coprs_n - 1 - (uint32_t)(i - 8)) & 7];
    switch (i) {
    case 16: return a->dbg_coprs_n;
    case 17: return a->dbg_cop_bc0_n;
    case 18: return a->dbg_cop_bc0_pc;
    case 19: return a->dbg_cop_bc0_val;
    case 20: return a->dbg_cop_bc0_frame;
    default: return 0;
    }
}
uint32_t aga_peek_beamcon0_log(const aga_t *a, int i)
{
    uint32_t n = a->bc0_log_head < 8 ? 0 : a->bc0_log_head;
    return a->bc0_log[(n + (unsigned)i) & 7];
}
uint32_t aga_peek_dmacon_log(const aga_t *a, int i)
{
    uint32_t n = a->dma_log_head < 8 ? 0 : a->dma_log_head;
    return a->dma_log[(n + (unsigned)i) & 7];
}
uint32_t aga_peek_color(const aga_t *a, int index) { return a->color[index & 255]; }
uint32_t aga_peek_bplpt(const aga_t *a, int plane) { return a->pf.bplpt[plane & 7]; }
uint32_t aga_peek_copper_pc(const aga_t *a) { return a->cop.pc; }
uint32_t aga_peek_copper_diag_v26(const aga_t *a,int key)
{
    extern uint32_t frf_cop_reads_v26;
    extern uint32_t frf_cop_reloads_v26;
    extern uint32_t frf_cop_first_addr_v26;
    extern uint32_t frf_cop_first_pair_v26;
    extern uint32_t frf_cop_last_addr_v26;
    if(!a)return 0;
    switch(key) {
    case 0:return frf_cop_reads_v26;
    case 1:return frf_cop_reloads_v26;
    case 2:return a->cop.pc;
    case 3:return (uint32_t)a->cop.state;
    case 4:return ((uint32_t)a->cop.i1<<16)|a->cop.i2;
    case 5:return (uint32_t)a->cop.reload;
    case 6:return frf_cop_first_addr_v26;
    case 7:return frf_cop_first_pair_v26;
    case 8:return frf_cop_last_addr_v26;
    case 9:return a->dbg_cop_bc0_n;
    case 10:return a->cop.cop1lc;
    case 11:return ((uint32_t)(a->cop.vcmp&0xffff)<<16)|
                    (uint32_t)(a->cop.hcmp&0xffff);
    default:return 0;
    }
}


void aga_set_render(aga_t *a, int on)
{
    a->cfg.render = on ? 1 : 0;
}

/* Flicker fixer, svjetlina i početni standard: sve se drži u cfg, koji preživi
   aga_reset (vidi chipset.h) */
void aga_set_weave(aga_t *a, int on) { a->cfg.weave = on ? 1 : 0; }
int aga_frame_woven(const aga_t *a, int *row)
{
    if (row) *row = a->weave_done_row;
    return a->weave_done;
}
int aga_frame_field(const aga_t *a) { return a->field_done; }
void aga_set_brightness(aga_t *a, int percent)
{
    a->cfg.bright = percent < 100 ? 100 : percent > 200 ? 200 : percent;
    bright_build(a);
}
void aga_set_gamma(aga_t *a, int gamma)
{
    a->cfg.gamma = gamma >= 0 && gamma < TONE_GAMMAS ? gamma : 0;
    bright_build(a);
}
/* What the whole machine has, from the next aga_reset() on; with ECS and OCS no program gets AGA. */
void aga_set_machine(aga_t *a, int m)
{
    aga_machine_p132 = m < 0 || m > 2 ? 0 : m;
    aga_set_ecs(a, 0);
}
void aga_set_chip_size(aga_t *a, uint32_t size) { a->chipmask = size - 1; }
void aga_set_ntsc(aga_t *a, int on) { a->cfg.ntsc = on ? 1 : 0; }
int aga_is_ntsc(const aga_t *a) { return a->ntsc; }

/* Crtaj u ove dvije stranice umjesto coreovih vlastitih frameova: ARM strana
   preda HVS stranice pa se gotov frame pokazuje, ne kopira. */
void aga_set_framebuffers(aga_t *a, uint32_t *f0, uint32_t *f1)
{
    a->fb[0] = f0; a->fb[1] = f1; a->fb_external = 1;
}
void aga_set_framebuffer3(aga_t *a, uint32_t *f2) { a->fb[2] = a->fb_external ? f2 : NULL; }
void aga_set_pages(aga_t *a, int n) { a->fb_pages_req = n == 3 ? 3 : 2; }

/* Traži da se frameovi preskaču (ništa nacrtano, ništa novo pokazano) dok host
   zaostaje za realnim vremenom. Stupa na snagu na sljedećem kraju framea. */
void aga_set_frame_skip(aga_t *a, int on) { a->skip_req = on ? 1 : 0; }
void aga_set_frame_rate(aga_t *a, int fps)
{
    if (fps < 0) fps = 0;
    if (fps > 63) fps = 63;
    if (fps != a->rate_want) a->rate_acc = 0;
    a->rate_want = fps;
}
int aga_last_frame_skipped(const aga_t *a) { return a->last_skipped; }
int aga_frame_src_rate(const aga_t *a) { return a->ntsc ? 60 : 50; }
uint32_t aga_frames_skipped(const aga_t *a) { return a->frames_skipped; }
