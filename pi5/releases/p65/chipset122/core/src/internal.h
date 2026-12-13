/* AGA-STORM — privatno stanje chipset corea.
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Mnoga imena slijede UAE-ova (sprite, audio, fetch i copper stanje). Copper
 * stanja i polja su klasičnog UAE coppera (E-UAE custom.c), GET_PLANES je
 * UAE-ov macro (E-UAE include/custom.h) a GET_RES slijedi WinUAE
 * include/custom.h.
 *   E-UAE custom.c:          Copyright 1995-2002 Bernd Schmidt,
 *     Copyright 1995 Alessandro Bissacco, Copyright 2000-2004 Toni Wilen
 *   E-UAE include/custom.h:  (c) 1995 Bernd Schmidt
 *   WinUAE include/custom.h: (c) 1995 Bernd Schmidt
 * Promijenjeno u odnosu na UAE/WinUAE kod za AGA-STORM 2026.
 * UAE i WinUAE su GPL, kao i ovaj file.
 */
#ifndef AGA_INTERNAL_H
#define AGA_INTERNAL_H

#include <stdint.h>
#include <string.h>
#include "aga/chipset.h"

/* ---- pristup chip RAMu (big-endian) -------------------------------------- */
static inline uint16_t chip_rd16(const aga_t *a, uint32_t addr);
static inline uint32_t chip_rd32(const aga_t *a, uint32_t addr);
static inline uint64_t chip_rd64(const aga_t *a, uint32_t addr);
static inline void     chip_wr16(aga_t *a, uint32_t addr, uint16_t v);

/* CLXDAT čitanje drži detekciju kolizija uključenom ovoliko frameova (2 s PAL) */
#define CLX_FRAMES 100

#define RES_LORES 0
#define RES_HIRES 1
#define RES_SHRES 2

/* copper stanja */
enum {
    COP_stop = 0,
    COP_read1,          /* dohvati prvu riječ */
    COP_read2,          /* dohvati drugu riječ */
    COP_wait_in2,       /* WAIT: 2 ciklusa odgode prije usporedbe */
    COP_wait,           /* čeka poziciju zrake */
    COP_skip_in2,
    COP_bltwait,        /* čeka blitter */
    COP_strobe_delay,   /* COPJMP napisan: restart nakon fetch ciklusa */
};

typedef struct copper {
    uint32_t cop1lc, cop2lc;
    uint32_t pc;
    uint16_t i1, i2;
    int      state;
    int      vcmp, hcmp, hmask, vmask, blitwait;
    int      danger;            /* COPCON CDANG */
    int      enabled_line;      /* copper DMA aktivan na ovoj liniji */
    int      strobe;            /* pending COPJMP1/2 koji je napisao sam copper (1/2), 0 = ništa */
    int      strobe_count;      /* instrukcija još do dovršetka prije nego stupi na snagu */
    int      in_move;           /* cop_sync izvršava MOVE (aga_custom_wput u toku) */
    int      reload;            /* 1/2: uzmi pc iz COP1LC/COP2LC na sljedećem fetchu (vblank, CPU COPJMP) */
    int      ignore_next;
    int      delay;             /* idle koraka prije sljedećeg pristupa */
    int      last_hpos;         /* copper sinkroniziran do ovog hposa (parni) */
    /* WAIT na svojoj vlastitoj liniji: colour clock na kojem se budi
       (cck_step prije njega ne dira copper) - poznat za liniju wake_seq
       (line_no), od colour clocka wake_from (cop_wait_wake) */
    int      wake_ok;
    uint32_t wake_seq;
    int      wake_from, wake_h;
} copper_t;

typedef struct blitter {
    uint16_t con0, con1, afwm, alwm;
    uint32_t apt, bpt, cpt, dpt;
    int16_t  amod, bmod, cmod, dmod;
    uint16_t adat, bdat, cdat, ddat;
    uint16_t sizev, sizeh;        /* pending BLTSIZV vrijednost / linije */
    int      busy, zero;
    uint32_t irq_cck;       /* colour clocks do javljanja da je blit gotov */
    uint32_t dur_cck;       /* koliko pravi blitter treba za ovaj blit */
    uint32_t fin_count;     /* blitova javljenih gotovima (BLIT dignut) */
    uint32_t acked_fin;     /* fin_count na zadnjem INTREQ čišćenju BLITa */
    uint32_t lost, lost_frame;  /* acknowledgeovi koji su progutali dva dovršetka */
    uint32_t read_fin;      /* fin_count kad je CPU zadnji put čitao INTREQR */
    int      read_valid;    /* ...i od tada nije potvrdio BLIT */
    int      no_hold;       /* A/B testovi: bez ponovnog dizanja, točno 1.102 (drži se preko aga_reset) */
    uint32_t held_count;    /* dovršeci opet dignuti nakon što ih je acknowledge zbrisao */
    int      line_mode;
    uint16_t bhold;               /* preloadan B */
    uint16_t aold, bold;          /* prethodne riječi A i B shiftera: 0 kad blit kreće */
} blitter_t;

typedef struct sprite {
    uint32_t pt;
    uint16_t pos, ctl;
    uint64_t data, datb;          /* do 64 bita (FMODE) */
    int      armed;               /* DATA napisan od CTL */
    int      dmastate;            /* 1 = dohvaća data linije */
    int      dmacycle;            /* WinUAE: 1/2 = sljedeći DMA slot dohvaća prvu/drugu riječ */
    int      dmadata;             /* riječi dohvaćene na ovoj liniji su DATA/DATB, ne POS/CTL */
    int      vstart, vstop, xpos; /* xpos u shres pikselima (4 po lores pikselu) */
    int      attach;
} sprite_t;

/* Stanje spritea od jednog trenutka linije nadalje, logirano kad copper ili
   CPU prepiše sprite dok je zraka na liniji (spr_build_line) */
typedef struct sprev {
    int      sx;                  /* sprline (shres) pozicija od koje vrijedi */
    int      xpos;
    uint64_t data, datb;
    uint8_t  n, armed;
} sprev_t;
#define AGA_SPR_EVENTS 128

typedef struct audio_channel {
    uint32_t lc, pt;              /* lokacija (zakvačena) i trenutni pointer */
    uint16_t len, lencnt;
    uint16_t per, percnt;
    uint16_t vol;
    uint16_t dat;                 /* AUDxDAT zadnje napisan */
    int      dmaen;
    int      state;               /* Paulina state machine 0..5 */
    int      dat_written;
    int8_t   cur_sample;          /* sample koji se sada izlazi */
    int      intreq2;             /* pending stanje prekida (po HRM) */
    /* resampling akumulator */
    int32_t  acc;
} audio_channel_t;

/* Jedna promjena registra zabilježena unutar linije za renderer. Boja ulazi
   kao LC_COLOR + njezin indeks palete (0..255), izvan custom registara
   ($000-$1FE). Kao COLOR00 + index * 2, 256 boja uzimalo je $180-$37E, a s
   njima svaki registar od $180 na više: copperov DIWHIGH ($1E4) usred
   displaya crtao je ostatak svoje linije u boji 50, postavljenoj na DIWHIGH
   vrijednost (našao review, 2026-10-05; test_linechange.c). */
#define LC_COLOR 0x400
typedef struct linechange {
    uint16_t hpos;                /* colour clock */
    uint16_t reg;                 /* offset registra, ili LC_COLOR + indeks boje */
    uint32_t value;               /* za boju: raširena 24-bitna vrijednost; ostali sirovi */
} linechange_t;

/* virtualni floppy drives (disk.c) */
#define DSK_WORDS_PER_LINE 2          /* DD: 32 us po MFM riječi, ~2 riječi po scan liniji */
typedef struct disk_drive {
    uint8_t  *image;                  /* ADF image (kopija) */
    uint32_t  size;
    int       inserted, wprot, dirty;
    int       sectors;                /* 11 (DD) ili 22 (HD) po tracku */
    int       cyl, side, motor, changed;
    uint32_t  id_shift;
    uint16_t *mfm;                    /* trenutni track, MFM riječi */
    int       mfm_words, mfm_track, mfm_valid;
    int       pos;                    /* riječ pod glavom */
} disk_drive_t;

typedef struct disk {
    disk_drive_t drv[AGA_MAX_DRIVES];
    int      selected;                /* virtualni drive odabran preko CIA-B PRB, -1 nijedan */
    uint8_t  prb;                     /* zadnja CIA-B PRB vrijednost */
    uint16_t dsklen, dsksync, dskdat, dskbytr;
    int      dsklen_armed;            /* prvi od dva viđena DMAEN upisa */
    uint32_t dskpt;
    int      dma_active, dma_write, dma_left, synced, wordequal;
} disk_t;

typedef struct playfield {
    /* vrijednosti registara */
    uint32_t bplpt[AGA_MAX_PLANES];
    uint16_t bplcon0, bplcon1, bplcon2, bplcon3, bplcon4;
    int ecs_mode;                  /* ECS Denise semantika: bez LOCT, bez colour banke;
                                      čisti se kad program pokaže da je ipak AGA
                                      (playfield.c ecs_says_aga) */
    int ecs_forced;                /* korisnikov "always ECS": nikad se tako ne čisti */
    int aga_fetch_seen;            /* u ECS modu: FMODE različit od nule ili osam planeova */
    int aga_colour_seen;           /* ... i upis boje pod LOCT ili bankom, ili BPLCON4 */
    int aga_pair_bank;             /* u ECS modu: 24-bitni parovi boja u dvije banke, jedna nije banka 0 */
    uint8_t pair_banks;            /* banke u kojima su viđeni 24-bitni parovi, bit n banka n */
    uint32_t aga_pairs;            /* u ECS modu: 24-bitni parovi uzeti na AGA način (banka 0) */
    /* u ECS modu, po AGA indeksu boje: zadnji upis bio je onaj visokog nibbla
       (LOCT clear) odmah nakon BPLCON3 upisa koji je očistio LOCT, njegova
       12-bitna vrijednost i kad je došao (pf_now: colour clocks od reseta) */
    uint8_t  col_hi_pending[256];
    uint16_t col_hi_val[256];
    uint32_t col_hi_when[256];
    int      loct_clear_seen;      /* BPLCON3 upis s LOCT clear, na loct_clear_when */
    uint32_t loct_clear_when;
    int16_t  bpl1mod, bpl2mod;
    uint16_t diwstrt, diwstop, diwhigh;
    int      diwhigh_written;
    uint16_t ddfstrt, ddfstop;
    uint16_t fmode;
    uint16_t bpldat[AGA_MAX_PLANES];
    /* izvedeno */
    int      res;                 /* 0 lores, 1 hires, 2 shres */
    int      planes;              /* traženi planeovi iz BPLCON0 */
    int      fm;                  /* fetch mode 0,1,2 */
    int      fetchunit, fetchstart, fetchstart_shift, maxplanes;
    int      plfstrt, plfstop;    /* efektivni DDF start/stop (cck) */
    int      diw_hstart, diw_hstop;   /* superhires koordinate (DIW jedinice, 4 po lores) */
    int      diw_vstart, diw_vstop;
    /* fetch stanje po liniji */
    int      vdiw;                /* window, kako ga fetch vidi: flip-flop,
                                     gejtan vertikalnim blankingom */
    int      vdiw_ff;             /* sam flip-flop: postavljen na DIWSTRT liniji,
                                     očišćen na DIWSTOP */
    int      fetch_active;        /* dohvaća na ovoj liniji */
    int      fetch_cycle;         /* cck od plfstrt */
    int      fetch_last_hpos;     /* fetch sinkroniziran do ovog hposa */
    int      fetch_total;         /* ukupno fetch ciklusa za ovu liniju */
    int      fetch_start_h;       /* hpos prvog fetch ciklusa ove linije (-1 = nije krenuo) */
    int      fetch_done;          /* fetch završio ovu liniju (moduli dodani) */
    int      mod_added;           /* moduli su dodani za ovu liniju */
    unsigned mod_planes;          /* bit n: plane n+1 dohvaćen je u zadnjem bloku linije,
                                     pa uzima svoj modulo */
    uint64_t slot_used[4];        /* bit h: bitplane DMA dohvatio na colour clocku h */
    int      line_plfleft;       /* hpos gdje je prvi blok postao vidljiv (-1 ništa) */
    int      line_blocks;         /* broj dohvaćenih blokova */
    int      line_res, line_fm;   /* zakvačeno na fetch startu */
    int      line_planes;         /* najviše planeova koje je linija dohvatila, za crtanje
                                     (BPLCON0 usred linije ga može podići, nikad spustiti;
                                     0 dok linija nije ništa dohvatila) */
    int      blocks_dirty;        /* blokova blockdata napisanih ove linije: čisti se na sljedećoj */
    int      line_bpl1dat;        /* CPU ili copper napisao BPL1DAT ove linije: Denise
                                     na njoj pokazuje sprites (render_segment) */
    int      line_delay1, line_delay2;         /* native-pixel odgode (neparni/parni planeovi) */
    int      line_bplcon0;
    /* planar podaci linije: bit i planea p = native piksel (ishodište bloka) + i, MSB prvi */
    uint64_t bits[AGA_MAX_PLANES][AGA_PLANE_WORDS];
    /* sirovi dohvaćeni podaci po bloku i scroll odgode važeće kad je blok dovršen */
    uint64_t blockdata[AGA_MAX_BLOCKS][AGA_MAX_PLANES];
    int16_t  blockdelay1[AGA_MAX_BLOCKS], blockdelay2[AGA_MAX_BLOCKS];
    /* chunky index bufferi za trenutnu liniju (native rezolucija), neparni i parni
       planeovi odvojeno jer ih pri prikazu pomiču različite BPLCON1 odgode */
    uint8_t  idx_odd[AGA_PLANE_WORDS * 64 + 64];
    uint8_t  idx_even[AGA_PLANE_WORDS * 64 + 64];
    int      line_delayoffset;    /* UAE delay offset za neporavnate fetch startove (lores px) */
} playfield_t;

struct aga {
    aga_config_t cfg;
    aga_hooks_t  hooks;
    uint8_t     *chip;
    uint32_t     chipmask;
    void       (*log)(void *, const char *);
    void        *log_user;

    /* zraka */
    int hpos, vpos, lof, maxhpos, maxvpos, ntsc;
    int lol;                    /* ova linija je duga (NTSC, 228 cck): maxhpos je uključuje */
    uint32_t frame_cck;         /* colour clocks ovog framea dosad, liniju po liniju */
    uint32_t last_frame_cck;    /* ...i zadnjeg cijelog framea (HDMI sync, aga_last_frame_cck) */
    uint32_t beam_word;         /* vpos, hpos, LOF, LOL kao JEDNA riječ za čitatelje na drugim coreovima (beam_publish) */
    int ntsc_strap;             /* Alicin PAL/NTSC strap, VPOSR-ov ID: cfg.ntsc na resetu */
    int vblank_end;
    int vertb_hold;             /* linija 0: VERTB još nije dignut, prvo copperov setup blok */
    int sprite_vblank;          /* linija na kojoj sprite DMA restarta (UAE sprite_vblank_endline) */
    int frame;
    int lof_toggle;
    uint32_t line_no;           /* linija od reseta, za "unutar dvije linije" */

    /* generički registri */
    uint16_t regs[256];
    uint16_t dmacon, intena, intreq, adkcon;
    uint32_t ecs_upgrades;         /* ECS Denise odustao za AGA (ecs_says_aga) */
    uint32_t color_aga[256];       /* u ECS modu: paleta kako bi je držala AGA Lisa */
    uint16_t clxcon, clxcon2, clxdat;
    uint16_t beamcon0;
    uint16_t copcon;
    int      ipl;

    copper_t   cop;
    blitter_t  blt;
    sprite_t   spr[AGA_MAX_SPRITES];
    int        sprite_width;       /* 16/32/64 */
    int        sprres;             /* sprite rezolucija 0..2 */
    audio_channel_t aud[4];
    playfield_t pf;

    /* paleta: 256 x 24-bit */
    uint32_t color[256];

    /* lista promjena po liniji */
    linechange_t changes[AGA_LINE_CHANGES];
    int          nchanges;

    /* sprite line buffer, u shres pikselima relativno na lores piksel 0 (DIW
       koord.): bitovi 0-3 boja (unutar 16), bit 4 attached, bitovi 5-6 par,
       bit 7 prisutan */
    uint8_t  sprline[AGA_OUT_W * 2 + 512];
    int      sprline_lo, sprline_hi;  /* dio koji je napisan od zadnjeg čišćenja */
    int      sprline_valid;

    /* Detekcija kolizija (CLXDAT). Računa se samo dok program čita CLXDAT -
       većina nikad ne čita, a košta vrijeme na svakom pikselu - ili uvijek s
       cfg.collisions. sprclx ima iste piksele kao sprline ali drži svaki
       sprite odvojeno: bit n = sprite n ima tu piksel. */
    int      clx_frames;           /* frameova preostalo, svako CLXDAT čitanje opet naoruža */
    uint8_t  sprclx[AGA_OUT_W * 2 + 512];
    int      sprclx_valid;

    /* spriteovi prepisani tijekom trenutne linije (vidi spr_build_line) */
    sprev_t  sprev[AGA_SPR_EVENTS];
    int      nsprev, sprev_full;
    unsigned spr_touched;          /* bit n: copper ili CPU napisao sprite n ove linije */
    /* zadnji DMACON upisi, da se nađe ko gasi display: vrijednost u bitovima
       0-15, bit 16 postavljen kad je to učinio copper, frame u 17-31 */
    uint32_t dma_log[8];
    uint32_t dma_log_head;
    /* zašto linija nije dohvatila bitplane podatke: broji se gdje se odluka
       donosi, jedan bucket po razlogu */
    uint32_t dbg_fetch[6];
    /* audio prekidi po izvoru: DAT upis na idle kanal, wrap buffera, prva
       riječ DMA starta, manual riječ, play-out nakon DMA off */
    uint32_t dbg_audirq[5];
    /* gdje je copper restartao na svakom vertikalnom blanku (zadnjih osam
       PROMJENA, s frameom), i njegove vlastite upise u BPLCON0 */
    uint32_t dbg_coprs_addr[8], dbg_coprs_frame[8], dbg_coprs_n, dbg_coprs_last;
    uint32_t dbg_cop_bc0_n, dbg_cop_bc0_pc, dbg_cop_bc0_val, dbg_cop_bc0_frame;
    /* event log (aga_dbg_event): 16 prije triggera, pa 32 poslije, zaustavljeno */
    uint32_t ev_pre[16][2], ev_pre_n, ev_log[48][2], ev_log_n;
    int      ev_trig;
    /* zadnji BEAMCON0 upisi, isto pakiranje kao dma_log: samotan upis s PAL
       bitom clear pretvori 313-linijski frame u 263-linijski */
    uint32_t bc0_log[8];
    uint32_t bc0_log_head;
    /* sprite rezolucija duž linije: vrijednost na početku, pa svaka promjena s
       pozicijom zrake na kojoj se dogodila (SPR_NOW jedinice) */
    int      sprres_line0;
    int      nsprres_ev;
    int      sprres_ev_sx[16];
    int8_t   sprres_ev_res[16];
    uint8_t  spv[AGA_MAX_SPRITES][AGA_OUT_W * 2 + 512];   /* replay: 2-bitni pikseli svakog spritea */

    /* izlaz */
    /* Kamo idu gotove linije. Defaultno dva framea ispod; ARM strana ih pokaže
       na HVS-ove vlastite stranice umjesto toga (aga_set_framebuffers) i
       označi ih external, što dodaje alpha bajt koji HVS traži. Linije se prvo
       crtaju u linebuf - renderer sprema piksel po piksel, a external stranica
       je uncached memorija, gdje je jedan streaming copy po liniji ispravan a
       800 raspršenih storeova nije. */
    uint32_t *fb[AGA_PAGES];       /* fb[2]: treća stranica, za aga_set_pages(3) */
    int      fb_external;
    int      fb_pages, fb_pages_req;  /* stranice kroz koje frameovi kruže (2 ili 3), i tražene */
    int      fb_done;              /* stranica zadnjeg gotovog framea */
    uint32_t linebuf[AGA_OUT_W];
    uint32_t fb_store[2][AGA_OUT_W * AGA_OUT_H];
    int      fb_cur;               /* indeks framea koji se crta */
    /* Flicker fixer (aga_set_weave). weave_now: frame koji se crta je woven,
       njegove linije na retcima 2y + weave_row dviju stranica kao jedan frame;
       weave_fill: to je prvi woven, svaka linija na oba retka, pa retci
       između ne pokazuju staru sliku. weave_done i weave_done_row: isto za
       zadnji gotovi frame, za aga_frame_woven. */
    int      weave_now, weave_fill, weave_row;
    int      weave_done, weave_done_row;
    /* frame koji se crta, i zadnji gotovi: interlaced field, 1 dugi i 2
       kratki, ili 0 - za aga_frame_field */
    int      field_now, field_done;
    /* Svjetlina i Gamma (aga_set_brightness, aga_set_gamma): s tone_on svaki
       kanal svake prikazane boje prolazi kroz bright_lut. color_b je paleta
       kroz nju, držana uz a->color; ponovno sagrađena cijela kad je
       bright_dirty. */
    uint8_t  bright_lut[256];
    int      tone_on;
    uint32_t color_b[256];
    int      bright_dirty;
    /* Frame skip. skip_req je hostova želja, zakvačena na svakom kraju framea
       u frame_skip za cijeli sljedeći frame: njegove linije se ne crtaju i
       stranice se nakon njega ne zamijene, pa stranica na ekranu ostaje na
       ekranu a sljedeći crtani frame ide na onu koja nije. Nikad dok se
       računaju kolizije (dolaze iz renderera), nikad više od SKIP_RUN_MAX
       frameova u nizu. */
    int      skip_req;
    int      frame_skip;
    int      skip_run;
    /* Zadana frame rate (aga_set_frame_rate, iz RGB2RTG 0.80): frameova u
       sekundi za crtanje, 0 = svi. Na svakom kraju framea rate_acc +=
       rate_want, a sljedeći frame se crta kad dosegne source rate (50 ili
       60), koji se onda oduzme - pa se svaka rate od 1 naviše raspoređuje
       ravnomjerno (30 od 50: crtaj 3, drži 2). Dok je zadan, catch-up skip
       stoji po strani (rate bi lutao), a laced frameovi se svi crtaju. */
    int      rate_want;
    int      rate_acc;
    int      last_skipped;         /* frame koji je zadnji završio nije nacrtan */
    uint32_t frames_skipped;
    int      frame_done_count;
    uint32_t blit_count;           /* blitova pokrenutih od reseta (dijagnostika) */
    uint32_t aud_on[4];            /* audio DMA uključen, po kanalu (dijagnostika) */
    uint32_t aud_words[4];         /* sample riječi dohvaćeno, po kanalu (dijagnostika) */
    uint32_t aud_nz[4];            /* |sample * vol| akumulirano: što stvarno stiže u miks */
    uint32_t aud_volmax[4];        /* najglasniji AUDxVOL ikad postavljen na ovom kanalu */
    uint32_t aud_volwr[4];         /* AUDxVOL upisa viđeno, po kanalu */
    uint32_t aud_volnz[4];         /* ...od kojih je tražilo volume različit od nule */
    uint32_t aud_dmaoff[4];        /* puta koliko je igra isključila DMA ovog kanala */
    uint32_t aud_wrap[4];          /* puta koliko se sample zaLoopao natrag na AUDxLC */
    uint32_t aud_irq[4];           /* puta koliko je INTF_AUDx dignut za njega */
    /* Na što se VRTI natrag, sampleano na svakom 512. wrapu - loopovi se vrte
       desetke tisuća puta, pa se ne može svaki ispitati. */
    uint32_t aud_wrapinfo[32][4];  /* chan, lc, len, peak loop buffera */
    uint32_t aud_wrapinfo_head;
    uint32_t aud_audible[4];       /* stepovi s sampleom različitim od nule I volumeom različitim od nule */
    /* Zadnjih 32 puta kad je DMA kanala uključen, sa svime što odlučuje hoće
       li ispustiti zvuk: 9 od svakih 10 startova na kanalu efekata daju
       tišinu, i jedna od te četiri vrijednosti mora reći zašto. */
    uint32_t aud_trig[32][6];      /* chan, lc, len, per, vol, prva sample riječ */
    uint32_t aud_trig_head;
    int      aud_mask;             /* bit n: miksaj kanal n. 0 = još nije postavljeno = svi */
    int      vmix_on;              /* voice mixer (1.118): vlastiti lijevi i desni gain svakog glasa */
    int32_t  vgl[4], vgr[4];       /* ... Q8: 256 puno. Off: 0 i 3 lijevo, 1 i 2 desno, kako ih Paula spaja */
    int      pf_data_nonzero;      /* bitplane fetch u ovom frameu vratio je podatke različite od nule */
    int      last_frame_data;      /* isto, za zadnji gotovi frame */
    int      display_lines;        /* linije s bitplane podacima u frameu koji se crta */
    int      last_display_lines;   /* isto za zadnji gotovi frame */
    /* gdje je display window bio na tim linijama, u hires pikselima framea
       [x0, x1) i linijama y0..y1 - x može biti ispod 0 ili preko AGA_OUT_W,
       window otvoren izvan framea; x0 > x1 kad ih nije bilo. Za HDMI slikinu
       Size Auto (aga_last_frame_window), RGB2RTG-ova ideja */
    int      win_x0, win_x1, win_y0, win_y1;
    int      last_win_x0, last_win_x1, last_win_y0, last_win_y1;
    uint16_t aga_ctrl;             /* AGA kontrolni registar 0xDFF1F2 (native/RTG prekidač, windowed) */
    uint16_t aga_win[4];           /* 0xDFF1F4..0xDFF1FA: window x, y, w, h na RTG ekranu */

    /* audio izlaz */
    int      audio_rate;
    int32_t  audio_frac;

    /* virtualni floppy (alociran odvojeno: preživi aga_reset) */
    disk_t  *dsk;

#ifdef AGA_TRACE
    aga_slot_t *trace[2];       /* [AGA_MAX_VPOS][AGA_MAX_HPOS], double buffered */
    int      trace_cur;         /* onaj koji se piše */
#endif
};

/* Zraka kao jedna riječ za lock-free čitanja s drugih coreova
   (aga_beam_value): bitovi 16-26 vpos, 0-8 hpos, 30 LOL, 31 LOF.
   Čitano polje po polje, vpos i hpos mogli bi doći iz dva različita trenutka.
   Na kraju linije 255 hpos pročitan za lead i onaj pročitan za vrijednost
   trenutak kasnije razdvojio je korak corea: vrijednost je prešla u liniju
   256 a sljedeće čitanje bilo je opet na 255 - V8 1 pa 0, kraj framea
   nasred framea za program koji čeka na V8. Desert Dream vrtio je svoj frame
   kod dvaput u takvim frameovima, drugi put na liniji 255: ekran koji se još
   prikazivao bio je očišćen pod zrakom (donji dio mu je treptao), a kasnija
   scena koja broji svoje točke dolje jednom po frameu zavrtjela se ispod nule
   i crtala cijelu svoju tablicu točaka svaki frame. Piše se jednom po colour
   clocku nakon knjigovodstva linije i framea, pa se dugi render na kraju
   linije, s hposom na 227, nikad ne vidi. */
static inline void beam_publish(aga_t *a)
{
    uint32_t w = ((uint32_t)(a->vpos & 0x7FF) << 16) | ((uint32_t)a->hpos & 0x1FF)
               | (a->lol ? 1u << 30 : 0) | (a->lof ? 1u << 31 : 0);
    __atomic_store_n(&a->beam_word, w, __ATOMIC_RELAXED);   /* jedna riječ: sama po sebi cijela */
}

/* Zabilježi DMA slot. Potpuno se ne kompajlira osim ako je AGA_TRACE definiran. */
static inline void aga_trace_at(aga_t *a, int hpos, uint8_t type, uint16_t reg, uint32_t addr)
{
#ifdef AGA_TRACE
    aga_slot_t *buf = a->trace[a->trace_cur];
    if (buf && a->vpos >= 0 && a->vpos < AGA_MAX_VPOS && hpos >= 0 && hpos < AGA_MAX_HPOS) {
        aga_slot_t *s = &buf[a->vpos * AGA_MAX_HPOS + hpos];
        s->type = type; s->reg = reg; s->addr = addr;
    }
#else
    (void)a; (void)hpos; (void)type; (void)reg; (void)addr;
#endif
}

/* Duljina kratke linije: svaka PAL linija, i NTSC linije bez LOL.
   Usporedba s "krajem linije" koristi je, pa registar daje isti odgovor na
   kojoj god vrsti linije bio napisan: DDFSTOP $E4 je i preko zadnjeg colour
   clocka duge NTSC linije ($E3) (calcdiw). */
static inline int aga_short_line(const aga_t *a) { return a->maxhpos - a->lol; }

/* custom.c */
void aga_intreq_set(aga_t *a, uint16_t bits);
void aga_update_ipl(aga_t *a);
void aga_record_change(aga_t *a, uint32_t reg, uint32_t value);
int  aga_dma_enabled(const aga_t *a, uint16_t mask);
void aga_logf(aga_t *a, const char *fmt, ...);

/* copper.c */
void cop_reset(aga_t *a);
void cop_start_line(aga_t *a);
void cop_sync(aga_t *a, int hpos);
void cop_vsync(aga_t *a);
void cop_write_lc(aga_t *a, int which, int high, uint16_t v);
void cop_strobe(aga_t *a, int which);
void cop_blitter_done(aga_t *a);

/* blitter.c */
void blt_reset(aga_t *a);
void blt_write(aga_t *a, uint32_t reg, uint16_t v);
int  aga_blit_pending(aga_t *a);
void aga_blit_complete(aga_t *a);
uint16_t blt_dmaconr_bits(const aga_t *a);

/* playfield.c */
void pf_reset(aga_t *a);
void pf_write(aga_t *a, uint32_t reg, uint16_t v, int hpos);
void pf_start_line(aga_t *a);
void pf_sync(aga_t *a, int hpos);
void pf_finish_line(aga_t *a);     /* dohvati ostatak, nacrtaj liniju u framebuffer */
void pf_vsync(aga_t *a);
void pf_color_write(aga_t *a, int num, uint16_t v, int hpos);
uint16_t pf_con3(const playfield_t *p);
uint16_t pf_con4(const playfield_t *p);
int  pf_is_bpl_slot(aga_t *a, int hpos);   /* 1 ako bitplane fetch zauzima ovaj ciklus */
int  pf_bpl_running(aga_t *a, int hpos);   /* 1 dok traje bitplane fetch window linije (WinUAE bprun) */

/* sprites.c */
void spr_reset(aga_t *a);
void spr_write(aga_t *a, uint32_t reg, uint16_t v);
void spr_dma_slot(aga_t *a, int hpos);
void aga_dbg_event(aga_t *a, int type, uint16_t value, int trigger);
void spr_build_line(aga_t *a, int clx);   /* napuni a->sprline (i a->sprclx ako clx) za trenutnu liniju */
void spr_vsync(aga_t *a);
void spr_start_line(aga_t *a);
void spr_expand_res(aga_t *a);

/* disk.c */
void dsk_create(aga_t *a);
void dsk_destroy(aga_t *a);
void dsk_reset(aga_t *a);
int  dsk_read(aga_t *a, uint32_t reg, uint16_t *v);     /* 1 = obrađeno (virtualni disk prisutan) */
int  dsk_write(aga_t *a, uint32_t reg, uint16_t v);
void dsk_line_tick(aga_t *a);

/* audio.c */
void aud_reset(aga_t *a);
void aud_clock(aga_t *a);    /* sample clock opet, nakon PAL <-> NTSC */
void aud_write(aga_t *a, uint32_t reg, uint16_t v);
void aud_dma_slot(aga_t *a, int hpos);
void aud_dmacon_changed(aga_t *a, uint16_t old, uint16_t new_);
void aud_line_tick(aga_t *a);

/* ---- inline helperi ------------------------------------------------------- */
/* 0x00RRGGBB boja kroz tablicu svjetline i game (bright_lut) */
static inline uint32_t bright_rgb(const aga_t *a, uint32_t c)
{
    return ((uint32_t)a->bright_lut[(c >> 16) & 255] << 16) | ((uint32_t)a->bright_lut[(c >> 8) & 255] << 8)
           | a->bright_lut[c & 255];
}

static inline uint16_t chip_rd16(const aga_t *a, uint32_t addr)
{
    addr &= a->chipmask;
    return (uint16_t)((a->chip[addr] << 8) | a->chip[(addr + 1) & a->chipmask]);
}
static inline uint32_t chip_rd32(const aga_t *a, uint32_t addr)
{
    return ((uint32_t)chip_rd16(a, addr) << 16) | chip_rd16(a, addr + 2);
}
static inline uint64_t chip_rd64(const aga_t *a, uint32_t addr)
{
    return ((uint64_t)chip_rd32(a, addr) << 32) | chip_rd32(a, addr + 4);
}
static inline void chip_wr16(aga_t *a, uint32_t addr, uint16_t v)
{
    addr &= a->chipmask;
    a->chip[addr] = (uint8_t)(v >> 8);
    a->chip[(addr + 1) & a->chipmask] = (uint8_t)v;
}

#define GET_RES(con0)     (((con0) & BPLCON0_SHRES) ? RES_SHRES : ((con0) & BPLCON0_HIRES) ? RES_HIRES : RES_LORES)
#define GET_PLANES(con0)  (((((con0) >> 12) & 7) | (((con0) & BPLCON0_BPU3) >> 1)))

#endif /* AGA_INTERNAL_H */
