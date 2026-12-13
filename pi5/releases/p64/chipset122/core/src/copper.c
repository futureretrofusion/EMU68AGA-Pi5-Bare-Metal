/* AGA-STORM — Copper koprocesor.
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Model: jedan pristup memoriji na dva colour clocka. MOVE = 2 pristupa,
 * WAIT i SKIP = 2 pristupa plus 2-ciklusna odgoda usporedbe. Usporedbe zrake
 * koriste poziciju *sljedećeg* copper ciklusa, kao hardware. Ciklus koji je
 * već uzeo bitplane DMA nije dostupan copperu.
 *
 * Klasični UAE copper - update_copper i njegova stanja, kako stoje u E-UAE
 * custom.c - preveden u C: stanja i polja, čitanje, WAIT, SKIP, čekanje
 * blittera i idle test. WAIT/SKIP usporedne vrijednosti i usporedba zrake su
 * kao u WinUAE custom.cpp (coppercomp). Timing ciklusa, i što radi COPJMP
 * koji napiše sam copper, izmjereni su iz WinUAE DMA zapisa; restart ili CPU
 * COPJMP uzima svoj pointer na prvom fetchu, kao WinUAE-ov copper
 * (getstrobecopip), u mom vlastitom kodu.
 *   E-UAE custom.c:    Copyright 1995-2002 Bernd Schmidt,
 *                      Copyright 1995 Alessandro Bissacco,
 *                      Copyright 2000-2004 Toni Wilen
 *   WinUAE custom.cpp: Copyright 1995-2002 Bernd Schmidt,
 *                      Copyright 1995 Alessandro Bissacco,
 *                      Copyright 2000-2025 Toni Wilen
 * Promijenjeno u odnosu na UAE/WinUAE kod za AGA-STORM 2026.
 * UAE i WinUAE su GPL, kao i ovaj file.
 */
#include "internal.h"
/* P26: hardware-observational Copper fetch telemetry. CPU2 is sole
 * writer; host diagnostic reads on that same CPU after complete lines.
 * No timing, DMA state or Copper instruction semantics are changed. */
uint32_t frf_cop_reads_v26=0u;
uint32_t frf_cop_reloads_v26=0u;
uint32_t frf_cop_first_addr_v26=0u;
uint32_t frf_cop_first_pair_v26=0u;
uint32_t frf_cop_last_addr_v26=0u;


void cop_reset(aga_t *a)
{
    memset(&a->cop, 0, sizeof a->cop);
    a->cop.state = COP_stop;
    frf_cop_reads_v26=0u;
    frf_cop_reloads_v26=0u;
    frf_cop_first_addr_v26=0u;
    frf_cop_first_pair_v26=0u;
    frf_cop_last_addr_v26=0u;
}

void cop_write_lc(aga_t *a, int which, int high, uint16_t v)
{
    uint32_t *lc = (which == 1) ? &a->cop.cop1lc : &a->cop.cop2lc;
    if (high) *lc = (*lc & 0x0000FFFF) | ((uint32_t)(v & 0x01FF) << 16);
    else      *lc = (*lc & 0xFFFF0000) | (v & 0xFFFE);
}

void cop_strobe(aga_t *a, int which)
{
    copper_t *c = &a->cop;
    c->ignore_next = 0;
    if (c->in_move) {
        /* Piše ga sam copper: hardware je već dohvatio sljedeću
           instrukcijsku riječ, pa se izvrši točno još jedna instrukcija sa
           stare liste prije nego skok stupi na snagu (WinUAE zapisi:
           Castlevania linija 52 i Turrican 2 linija 194 oboje pokazuju
           COPJMP2, pa još jedna instrukcija pročitana sa stare liste, pa
           nova lista). Izvršiti tu instrukciju slomi svaku listu koja
           završava WAIT terminatorom nakon skoka, pa se dohvaća i odbacuje. */
        c->strobe = which;
        c->ignore_next = 1;       /* ta instrukcija se dohvaća ali ne izvršava */
        return;
    }
    /* Piše ga CPU: stupa na snagu odmah, nakon jednog idle ciklusa. Sam
       pointer se čita na prvom fetchu (c->reload), kao u WinUAE, što je
       važno kad je copper DMA isključen - vidi cop_vsync. */
    c->pc = (which == 1) ? c->cop1lc : c->cop2lc;
    c->reload = which;
    c->state = COP_strobe_delay;
    c->strobe = 0;
}

void cop_vsync(aga_t *a)
{
    /* Vertikalni blank restarta copper na COP1LC. */
    if (a->cop.cop1lc != a->dbg_coprs_last) {   /* dijagnostika: nova početna točka */
        uint32_t k = a->dbg_coprs_n++ & 7;
        a->dbg_coprs_addr[k] = a->cop.cop1lc;
        a->dbg_coprs_frame[k] = (uint32_t)a->frame;
        a->dbg_coprs_last = a->cop.cop1lc;
    }
    aga_dbg_event(a, 8, (uint16_t)a->cop.cop1lc, 0);
    a->cop.strobe = 0;
    /* Restart je strobe: COP1LC se čita kad copper sljedeći put FETCHA, ne
       sada (WinUAE COPJMP(1, true) samo postavlja startstrobe; pointer
       dolazi iz getstrobecopip() kad se dogodi prvi copper DMA ciklus). S
       uključenim copper DMA to je dva colour clocka kasnije i ništa ne
       mijenja. S isključenim, fetch čeka da se DMA vrati - a dotad je
       program možda pokazao COP1LC negdje drugdje. OutRun AGA (system-wide)
       isključi sav DMA, napiše BPLCON0 $0211, pokaže COP1LC na svoju listu
       i opet uključi DMA. Ako se pointer ovdje zakvači, ostao je OS copinit
       od prijašnjeg vertikalnog blanka, i copinitov drugi MOVE (BPLCON0
       $0200) se izvršio čim se DMA vratio: ni jedan bitplane nikad, dovraga, samo
       copper cesta i nebo. */
    a->cop.pc = a->cop.cop1lc;
    a->cop.reload = 1;
    a->cop.state = COP_read1;
    a->cop.ignore_next = 0;
    a->cop.delay = 2;
}

void cop_start_line(aga_t *a)
{
    /* Prvi ciklus koji linija nudi copperu je 2, ne 0: WinUAE DMA zapisi
       pokazuju copper pristupe na 2,4,..,226 (113 po liniji), nikad na 0.
       Start na 0 dao je copperu jedan pristup više po liniji, što se
       pokazalo kao drift od jedne instrukcijske riječi po liniji kad god
       dugi copper run nije bio prekinut WAIT-om (vidi
       docs/VALIDATION-FINDINGS.md). */
    a->cop.last_hpos = 1;
}

void cop_blitter_done(aga_t *a)
{
    if (a->cop.state == COP_bltwait) a->cop.state = COP_read1;
}

static int cop_reg_allowed(const aga_t *a, uint32_t reg)
{
    if (a->cop.danger) return 1;              /* AGA + CDANG: sve */
    return reg >= 0x80;
}

static inline int beam_reached(const aga_t *a, int hpos)
{
    int vp = a->vpos & a->cop.vmask;
    int hp = hpos & a->cop.hmask;
    if (vp > a->cop.vcmp) return 1;
    if (vp == a->cop.vcmp && hp >= a->cop.hcmp) return 1;
    return 0;
}

/* Gdje se WAIT na ovoj liniji budi: prvi parni colour clock od c_hpos čiji
   ciklus prije dosegne usporedbu (preko kraja linije ako ni jedan ne
   dosegne). Do tada svaki copper slot samo usporedi zraku i nađe je
   prekratkom; cck_step broji te slotove kao idle umjesto da zove cop_sync za
   svaki, kao što radi za WAIT na kasnijoj liniji. Ništa ne pomiče copper
   u međuvremenu osim strobe ili novi WAIT, koji napuste COP_wait ili zaborave
   buđenje; vrijedi samo za ovaj prolaz ove linije (line_no se nikad ne
   ponavlja, a zraka vraćena prije wake_from ga opet nađe). RGB2RTG 0.75 (od
   istog autora): Jim Powerov copper čeka mjesto na gotovo svakoj liniji. */
static void cop_wait_wake(aga_t *a, int c_hpos)
{
    copper_t *c = &a->cop;
    int h = c_hpos;
    while (h <= a->maxhpos + 1 && !(h - 2 >= 0 && beam_reached(a, h - 2)))
        h += 2;
    c->wake_ok = 1;
    c->wake_seq = a->line_no;
    c->wake_from = c_hpos;
    c->wake_h = h;
}

static void decode_compare(aga_t *a)
{
    copper_t *c = &a->cop;
    c->vcmp = (c->i1 & (c->i2 | 0x8000)) >> 8;
    c->hcmp = c->i1 & c->i2 & 0xFE;
    c->vmask = ((c->i2 >> 8) & 0x7F) | 0x80;
    c->hmask = c->i2 & 0xFE;
    c->blitwait = (c->i2 & 0x8000) ? 0 : 1;
}

/* Pomakni copper do colour clocka `until` (isključivo).
 *
 * Timing model (kalibriran prema WinUAE DMA zapisima): copper koristi parne
 * cikluse. Čitanje planirano za ciklus c dogodi se samo ako je ciklus c sam
 * slobodan od bitplane DMA, a WAIT je zadovoljen kad je pozicija zrake c-2
 * dosegnuta; prvo čitanje se onda dogodi na sljedećem slobodnom parnom
 * ciklusu. */
void cop_sync(aga_t *a, int until)
{
    copper_t *c = &a->cop;
    int c_hpos = c->last_hpos;

    if (until > a->maxhpos) until = a->maxhpos;
    if (c_hpos >= until) return;

    if (!aga_dma_enabled(a, DMAF_COPEN) || c->state == COP_stop) {
        c->last_hpos = until;
        return;
    }
    if (c->state == COP_wait && (a->vpos & c->vmask) < c->vcmp) {
        c->last_hpos = until;
        return;
    }
    if (c->state == COP_bltwait) {
        if (a->blt.busy) { c->last_hpos = until; return; }
        c->state = COP_read1;
    }

    c_hpos = (c_hpos + 1) & ~1;
    while (c_hpos < until) {
        int prev = c_hpos - 2;
        if (c->delay > 0) {
            c->delay--;
            c_hpos += 2;
            continue;
        }
        switch (c->state) {
        case COP_strobe_delay:
            c->state = COP_read1;
            break;
        case COP_read1:
            if (pf_is_bpl_slot(a, c_hpos)) break;                 /* slot zauzeo bitplane DMA */
            if (c->reload) {                                      /* strobeov pointer, čita se sada */
                c->pc = (c->reload == 1) ? c->cop1lc : c->cop2lc;
                c->reload = 0;
                ++frf_cop_reloads_v26;
            }
            aga_trace_at(a, c_hpos, AGA_DMA_COPPER, 0x8C, c->pc);
            if(!frf_cop_first_addr_v26 && c->pc==c->cop1lc &&
               c->cop1lc!=0u)frf_cop_first_addr_v26=c->pc;
            frf_cop_last_addr_v26=c->pc;
            c->i1 = chip_rd16(a, c->pc);
            ++frf_cop_reads_v26;
            c->pc += 2;
            c->state = COP_read2;
            break;
        case COP_read2:
            if (pf_is_bpl_slot(a, c_hpos)) break;
            aga_trace_at(a, c_hpos, AGA_DMA_COPPER,
                         (uint16_t)((c->i1 & 1) ? 0x8C : (c->i1 & 0x1FE)), c->pc);
            c->i2 = chip_rd16(a, c->pc);
            ++frf_cop_reads_v26;
            if(frf_cop_first_addr_v26 &&
               !frf_cop_first_pair_v26 &&
               c->pc==frf_cop_first_addr_v26+2u)
                frf_cop_first_pair_v26=((uint32_t)c->i1<<16)|c->i2;
            frf_cop_last_addr_v26=c->pc;
            c->pc += 2;
            if (c->ignore_next) {
                c->ignore_next = 0;
                if (c->strobe) {
                    /* odbačena instrukcija nakon COPJMP kojeg je copper napisao */
                    c->pc = (c->strobe == 1) ? c->cop1lc : c->cop2lc;
                    c->strobe = 0;
                    c->reload = 0;
                }
                c->state = COP_read1;
                break;
            }
            if (c->i1 & 1) {
                c->state = (c->i2 & 1) ? COP_skip_in2 : COP_wait_in2;
            } else {
                uint32_t reg = c->i1 & 0x1FE;
                if (cop_reg_allowed(a, reg)) {
                    c->in_move = 1;
                    if (reg == 0x100) {             /* dijagnostika: copperovi vlastiti BPLCON0 upisi */
                        a->dbg_cop_bc0_n++;
                        a->dbg_cop_bc0_pc = c->pc - 4;
                        a->dbg_cop_bc0_val = c->i2;
                        a->dbg_cop_bc0_frame = (uint32_t)a->frame;
                        aga_dbg_event(a, 7, c->i2, 0);
                    }
                    if (reg == 0x088 || reg == 0x08A) aga_dbg_event(a, 9, (uint16_t)reg, 0);
                    aga_custom_wput(a, reg, c->i2);
                    c->in_move = 0;
                    c->state = COP_read1;
                } else {
                    c->state = COP_stop;   /* nedopušten pristup: copper staje do sljedećeg strobea/vblanka */
                    c->last_hpos = until;
                    return;
                }
            }
            break;
        case COP_wait_in2:
            decode_compare(a);
            if (c->i1 == 0xFFFF && c->i2 == 0xFFFE) {
                c->state = COP_stop;
                c->last_hpos = until;
                return;
            }
            c->state = COP_wait;
            c->wake_ok = 0;
            if ((a->vpos & c->vmask) < c->vcmp) {
                c->last_hpos = until;
                return;
            }
            /* Usporedba se dogodi na SLJEDEĆEM copper ciklusu, ne ovom, a taj
               ciklus može biti na sljedećoj liniji - s brojačem linija koji
               nosi. Alien Breed: Tower Assault čeka preko linije 255 na
               uobičajen način: WAIT linija $FF, pa WAIT linija $20, što znači
               liniju $120 nakon što brojač prijeđe 255. Usporedba u istom
               ciklusu, dok linija još čita $FF, učinila je "liniju $20"
               istinitom odmah ($FF je preko $20): moduli za donji panel
               napisani su 32 linije prerano i svaka linija odatle čitala je s
               pogrešne adrese - pojas šuma iznad donjeg panela. WinUAE zapisi
               pokazuju da čita te dvije riječi na kraju linije $FF a sljedeću
               instrukciju tek na liniji $120. */
            break;
        case COP_wait:
            /* a ni buđenja u njemu: WinUAE-ov copper ostavi WAIT u ciklusu
               koji može iskoristiti, pa nakon WAIT h=$40 čita sljedeći MOVE
               na $48 gdje je moj čitao na $44 ($40 je kratak, $44 je
               buđenje). Prečac buđenja (custom.c cck_step, wake_h) ostaje
               donja granica. Shadow of the Beast postavlja COLOR00 iz WAIT-a
               na svakom rubu display windowa na svakoj liniji, i njegov pojas
               neba ispao je 8 lores piksela lijevo (iz RGB2RTG, EMM #2061:
               copper slotovi različiti od WinUAE na ovom korpusu - SOTB 221
               prema 1, boot 51 prema 1, Castlevania t1/t2 59 prema 1, Reshoot
               title 269 prema 133, nijedan gori). */
            if (pf_is_bpl_slot(a, c_hpos)) break;
            if (prev >= 0 && beam_reached(a, prev)) {
                if (c->blitwait && a->blt.busy) {
                    c->state = COP_bltwait;
                    c->last_hpos = until;
                    return;
                }
                c->state = COP_read1;
                c->wake_ok = 0;
                /* WAIT koji je već zadovoljen kad linija počinje budi copper
                   jedan slot kasnije nego match usred linije: WinUAE-ovo prvo
                   čitanje je tada na ciklusu 6 (Castlevania linije 52/57,
                   Raptor linija 34, agatest linija 10), gdje buđenje usred
                   linije čita na sljedećem slobodnom parnom ciklusu. */
                if (c_hpos <= 2) c->delay = 1;
            } else if (!c->wake_ok || c->wake_seq != a->line_no || c_hpos < c->wake_from)
                cop_wait_wake(a, c_hpos);
            break;
        case COP_skip_in2:
            decode_compare(a);
            if (prev >= 0 && beam_reached(a, prev) && !(c->blitwait && a->blt.busy))
                c->ignore_next = 1;
            c->state = COP_read1;
            break;
        default:
            c->state = COP_stop;
            break;
        }
        c_hpos += 2;
    }
    c->last_hpos = until;
}
