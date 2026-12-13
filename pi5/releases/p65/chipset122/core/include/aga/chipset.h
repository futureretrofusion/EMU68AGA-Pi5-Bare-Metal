/* AGA-STORM — prenosivi AGA chipset core, javni API.
 * SPDX-License-Identifier: GPL-2.0-only
 *
 * Core je single-threaded po dizajnu: sve entry pointove treba zvati s
 * držanim chipset lockom (host build: bez locka; Emu68 build: spinlock koji
 * dijele CPU trap handler na coreu 0 i chipset loop na coreu 3).
 *
 * Koordinate:
 *   hpos  colour clock unutar linije, 0..226 (PAL)  (1 cck = 2 lores piksela);
 *         NTSC linije izmjenjuju 0..227 (duga, VPOSR LOL) i 0..226
 *   vpos  linija unutar framea, 0..311 (+1 s LOF)
 *   Izlazni framebuffer je u hires pikselima (4 po cck) i pokriva lores
 *   stupce piksela [AGA_OUT_LEFT_LORES, AGA_OUT_LEFT_LORES + AGA_OUT_W/2) i
 *   linije [AGA_OUT_TOP, AGA_OUT_TOP + AGA_OUT_H).
 */
#ifndef AGA_CHIPSET_H
#define AGA_CHIPSET_H

#include <stdint.h>
#include <stddef.h>
#include "aga/regs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AGA_MAX_PLANES     8
#define AGA_MAX_SPRITES    8
#define AGA_MAX_DRIVES     2
#define AGA_OUT_LEFT_LORES 0x50            /* prvi vidljivi lores stupac piksela */
#define AGA_OUT_W          800             /* hires piksela po izlaznoj liniji (400 lores) */
#define AGA_OUT_TOP        0x1A            /* prva vidljiva linija (PAL) */
#define AGA_OUT_H          286             /* linije 0x1A..0x137 */
#define AGA_PAGES          3               /* izlaznih stranica najviše (aga_set_pages) */
#define AGA_MAX_HPOS       228
#define AGA_MAX_VPOS       314
#define AGA_LINE_CHANGES   512             /* najviše zapisanih promjena registara po liniji */
#define AGA_PLANE_WORDS    40              /* uint64 riječi planar podataka po planeu po liniji (2560 bitova) */
#define AGA_MAX_BLOCKS     128             /* najviše fetch blokova po liniji (fetchstart 2 cck) */

typedef struct aga aga_t;

typedef struct aga_hooks {
    /* Passthrough za registre koje poslužuje pravi chipset (JOYxDAT, POTx,
       SERDATR...). Može biti NULL: tada core vraća/upija defaulte. `reg` je
       offset 0x000..0x1FE. */
    uint16_t (*ext_read)(void *user, uint32_t reg);
    void     (*ext_write)(void *user, uint32_t reg, uint16_t value);
    /* Zove se kad god se promijeni razina prioriteta prekida koju traži
       virtualna Paula. */
    void     (*ipl_changed)(void *user, int ipl);
    /* Zove se na početku vertikalnog blanka: framebuffer gotovog framea je
       spreman. */
    void     (*frame_done)(void *user);
    void     *user;
    /* Zove se nakon što se svaka linija nacrta - ne za linije woven framea -
       dok je linija još u coreovom vlastitom (cached) bufferu, AGA_OUT_W
       piksela: y je njezin redak u frameu, page framebuffer u koji je otišla
       (redoslijed aga_set_framebuffers). Može biti NULL. Posljednje, pa ga
       positional initializer polja iznad ostavlja NULL. */
    void     (*line_done)(void *user, int y, int page, const uint32_t *line);
} aga_hooks_t;

typedef struct aga_config {
    int ntsc;               /* 0 = PAL (default), 1 = NTSC */
    int blit_immediate;     /* 1 = blitovi se dovrše na BLTSIZE upis (default) */
    int collisions;         /* 1 = uvijek izračunaj CLXDAT; 0 (default) = samo dok ga program čita */
    int render;             /* 0 = preskoči crtanje piksela (samo headless timing) */
    int weave;              /* 1 = interlaced frameovi tkani, oba fielda odjednom (aga_set_weave) */
    int bright;             /* svjetlina slike u postocima; 0 ili 100 = paletina vlastita */
    int gamma;              /* gama slike: 0 Exact (paletina vlastita), 1 CRT, 2 Lighter */
} aga_config_t;

/* ---- životni ciklus ------------------------------------------------------- */
aga_t   *aga_create(uint8_t *chipram, uint32_t chipram_size, const aga_config_t *cfg);
void     aga_destroy(aga_t *a);
void     aga_set_hooks(aga_t *a, const aga_hooks_t *hooks);
void     aga_reset(aga_t *a);

/* Chipset osobnost. Off (default) je AGA. On predstavlja ECS Denise igri:
   BPLCON3 i BPLCON4 se čitaju kao svoje reset vrijednosti, pa je COLORxx upis
   jedna cijela 12-bitna boja bez LOCT-a i bez colour banke, a sprites uzimaju
   boje 16-31. Neke ECS igre ispadnu šesnaestinu svjetline na AGA chipsetu
   jer je BPLCON3-ov LOCT bit postavljen dok učitavaju paletu, što svaku boju
   stavlja u niske nibbleove. Moj AGA je ovdje vjeran - WinUAE-ov COLOR_WRITE
   radi isto; pisac je bio graphics.library u AA modu nakon WHDLoadovog
   SetChipRev, što agaboot sad stubira. Preživi aga_reset(), jer sandbox
   resetira na ulazu. Program koji dobije ECS a ispadne da crta za AGA ipak
   dobije AGA (playfield.c ecs_says_aga), osim ako je bio prisiljen:
   aga_get_ecs() tada opet čita 0. */
void     aga_set_ecs(aga_t *a, int on);
void     aga_set_ecs_forced(aga_t *a, int on);   /* korisnikov "always ECS": nikad se ne odustaje */
int      aga_get_ecs(const aga_t *a);
/* Što je ECS Denise vidjela od AGA u ovoj sesiji, za kernel log: bit 0 AGA
   fetch (FMODE, osam planeova), bit 1 AGA boja (LOCT, banka, BPLCON4), bit 2
   24-bitni parovi boja u dvije banke, bit 3 24-bitni parovi u banci 0 uzeti
   na AGA način; bit 7 korisnikov "always ECS". */
unsigned aga_ecs_signs(const aga_t *a);
/* Zaboravi te znakove: što je OS nacrtao prije nego je igra preuzela stroj -
   WHDLoadov splash, od AA graphics.library - ne govori ništa o igri. Vraća
   što je zaboravljeno (aga_ecs_signs bitovi 0-2). */
unsigned aga_ecs_forget_signs(aga_t *a);

/* Flicker fixer. Uključen, interlaced frame (BPLCON0 LACE) crta se u dvije
   stranice uzete kao JEDAN frame dvostruke visine: njegov field na svakom
   drugom retku - dugi field na parnim retcima, onaj koji CRT crta povrh - a
   field prije njega na retcima između, pa mirna slika stoji mirna i oštra,
   kako je pokazuje flicker fixer. Prvi woven frame stavlja svaku liniju na
   oba retka. Treba da dvije stranice budu jedan blok, kao što coreove
   vlastite i one koje dobije aga_set_framebuffers jesu. Preživi
   aga_reset(). */
void     aga_set_weave(aga_t *a, int on);
/* 1 kad je zadnji gotovi frame nacrtan woven: frame je tada prva stranica s
   2 x AGA_OUT_H redaka, a *row (ako nije NULL) kaže koji su retci njegov
   vlastiti field - 0 parni (dugi field), 1 neparni. */
int      aga_frame_woven(const aga_t *a, int *row);
/* Zadnji gotovi frame kao field interlaced ekrana (BPLCON0 LACE), woven ili
   ne: 1 dugi field (parne linije), 2 kratki, koji CRT crta pola linije niže;
   0 nije interlaced. */
int      aga_frame_field(const aga_t *a);
/* Svjetlina u postocima, 100 = off, i Gamma (aga_set_gamma): svaka prikazana
   boja prolazi kroz jednu tablicu po kanalu (aga_tone_build) - za
   scanlineove, koji zatamnjuju sliku. Paleta koju igra čita natrag nije
   dirana. Preživi aga_reset(). */
void     aga_set_brightness(aga_t *a, int percent);
/* 0 Exact, 1 CRT (tamniji srednji tonovi 1084S), 2 Lighter: vidi
   aga_tone_build. Preživi aga_reset() također. */
void     aga_set_gamma(aga_t *a, int gamma);
/* Tablica kroz koju kanal prolazi za svjetlinu i gamu: lut[v] za v 0..255,
   RGB2RTG-ova krivulja - gama, pa gain do koljena i odatle glatki zavoj u
   bijelo, da skoro-bijele ostanu razdvojene gdje je pravi gain odrezao sve
   iznad 255 / gain. Vraća 1 kad nije identiteta. Samo integer: vrti se i u
   68k trapu (kontrolna riječ). */
int      aga_tone_build(uint8_t lut[256], int percent, int gamma);
/* PAL (0) ili NTSC (1) od sljedećeg aga_reset() - standard u kojem igra
   kreće, jer sandbox resetira na ulazu. Igra se ipak može sama prebaciti
   BEAMCON0. aga_is_ntsc: standard na snazi sada. Postavka je od tog reseta i
   chipov PAL/NTSC strap: VPOSR-ov ID čita $33 za NTSC, $23 za PAL, što god
   BEAMCON0 rekao. */
void     aga_set_ntsc(aga_t *a, int on);
int      aga_is_ntsc(const aga_t *a);

/* ---- CPU strana: pristup custom registrima -------------------------------- */
/* addr može biti puna adresa (0xDFFxxx) ili offset (0..0x1FF). size = 1, 2 ili 4. */
uint32_t aga_read(aga_t *a, uint32_t addr, int size);
void     aga_write(aga_t *a, uint32_t addr, uint32_t value, int size);
/* Word-granular primitives koje koriste copper i pristupnici iznad. Čitanje
   je 68k-ovo čitanje i ima svoje side effecte: CLXDAT se čisti, COPJMP1/2
   restarta copper. Dijagnostika čita aga_peek_reg ili R registre. */
uint16_t aga_custom_rget(aga_t *a, uint32_t reg);
void     aga_custom_wput(aga_t *a, uint32_t reg, uint16_t value);

/* ---- chipset strana: pomicanje vremena ------------------------------------ */
void     aga_run_cycles(aga_t *a, int cck);    /* pomakni zraku za N colour clocks */
void     aga_run_line(aga_t *a);               /* pomakni na početak sljedeće linije */
void     aga_run_frame(aga_t *a);              /* pomakni na početak sljedećeg framea */

/* ---- status / izlaz -------------------------------------------------------- */
/* 1 kad native display treba pokazati: zadnji frame je imao bitplane podatke
   unutar display windowa, ili AGA kontrolni registar (0xDFF1F2) tako kaže.
   AGA kontrolni registar: bit 0 = 1 RTG sprijeda (sakrij native), 0 native
   sprijeda; bit 15 = 1 koristi registar umjesto automatske detekcije. */
int      aga_native_active(const aga_t *a);
int      aga_last_frame_display_lines(const aga_t *a);
int      aga_last_frame_had_data(const aga_t *a);   /* bilo koji bitplane fetch različit od nule u zadnjem frameu */
/* display window na linijama zadnjeg framea sa slikom: hires pikseli
   [x0, x1) i linije y0..y1 AGA_OUT_W x AGA_OUT_H framea (x može ležati
   izvan njega); 0 kad ni jedna linija nije imala prozor */
int      aga_last_frame_window(const aga_t *a, int *x0, int *x1, int *y0, int *y1);
uint32_t aga_blit_count(const aga_t *a);            /* blitova pokrenutih od reseta */
void     aga_audio_stats(const aga_t *a, uint32_t *on, uint32_t *words, uint32_t *nz);  /* po 4 svaki */
void     aga_audio_set_mask(aga_t *a, int mask);    /* bit n: miksaj kanal n */
/* Mikser glasova (1.118): svaki Paulin glas na svom gainu u lijevo i desno
   (Q8, 256 puno) - pan i level - na oba izlaza. Off: 0 i 3 lijevo, 1 i 2
   desno na punom, miks do bita kao prije. Reset ga isključi; host ga opet
   postavi. */
void     aga_audio_set_voices(aga_t *a, int on, const int32_t gl[4], const int32_t gr[4]);
/* Što svaki glas svira, za scopeove i tracker view Sound monitora: na svakom
   izlaznom samplu miksa (brzina aga_audio_pull) jedna riječ - glas 0 u
   gornjem bajtu do glasa 3 u donjem, svaki svoj sample puta svoj volume / 64
   (signed, -128..127; 0 kad se ne čuje). Vraća riječi od zadnjeg poziva
   (najstarije ispuštene kad ih je došlo više od max), a registre svakog
   glasa sada u info. */
typedef struct aga_voice {
    uint32_t lc;                   /* AUDxLC */
    uint16_t len, per;             /* AUDxLEN, AUDxPER */
    uint8_t  vol;                  /* AUDxVOL, 0-64 */
    uint8_t  flags;                /* AGA_VOICE_* */
} aga_voice_t;
#define AGA_VOICE_DMA   1          /* njegov DMA je uključen */
#define AGA_VOICE_PLAYS 2          /* Paulina state machine ga vrti */
#define AGA_VOICE_HEARD 4          /* ne modulira drugi glas */
#define AGA_VOICE_MIXED 8          /* nije maskiran (aga_audio_set_mask) */
int      aga_audio_voices(aga_t *a, uint32_t *out, int max, aga_voice_t info[4]);
void     aga_audio_triggers(const aga_t *a, uint32_t *out, int *count);  /* 32 x 6 */
void     aga_audio_volstats(const aga_t *a, uint32_t *wr, uint32_t *nz, uint32_t *dmaoff);
void     aga_audio_wrapstats(const aga_t *a, uint32_t *wrap, uint32_t *irq);
void     aga_audio_wrapinfo(const aga_t *a, uint32_t *out, int *count);  /* 32 x 4 */
void     aga_audio_vols(const aga_t *a, uint32_t *vol, uint32_t *volmax, uint32_t *audible);
int      aga_blit_pending(aga_t *a);                /* blit čeka da javi da je gotov */
uint32_t aga_blit_duration(aga_t *a);              /* colour clocks koliko bi pravi blitter uzeo za njega */
uint32_t aga_peek_blit_irq(const aga_t *a, int i); /* 0 gotov, 1 progutanih prekida, 2 frame zadnjeg */
void     aga_blit_set_nohold(aga_t *a, int on);   /* A/B: bez držanih dovršetaka (1.102 ponašanje) */
void     aga_blit_complete(aga_t *a);               /* hostov timer kaže da je prošlo dovoljno vremena */
/* Windowed prezentacija: kontrolni registar bit 1 postavljen, pravokutnik iz
   registara 0xDFF1F4 (x), 0xDFF1F6 (y), 0xDFF1F8 (w), 0xDFF1FA (h) u RTG
   screen pikselima. Vraća 1 ako je windowed. */
int      aga_window_mode(const aga_t *a, int *x, int *y, int *w, int *h);
int      aga_get_ipl(const aga_t *a);
int      aga_get_vpos(const aga_t *a);
int      aga_get_hpos(const aga_t *a);
int      aga_frame_count(const aga_t *a);
int      aga_lines_per_frame(const aga_t *a);
uint32_t aga_last_frame_cck(const aga_t *a);   /* colour clocks zadnjeg cijelog framea (HDMI sync) */
int      aga_cycles_per_line(const aga_t *a);     /* ove linije: NTSC linije izmjenjuju 227 i 228 */
/* Zadnji gotovi frame, AGA_OUT_W x AGA_OUT_H, 0x00RRGGBB. */
const uint32_t *aga_framebuffer(const aga_t *a);
/* Frame koji se sada crta (za live scanout, linija `vpos` gotova nakon aga_run_line). */
uint32_t *aga_framebuffer_live(aga_t *a);
void      aga_set_framebuffers(aga_t *a, uint32_t *f0, uint32_t *f1);   /* crtaj u pozivateljeve stranice */
/* Treća stranica pozivateljeva, i kroz koliko stranica frameovi kruže: 2,
   ili 3 kad se f2 postavi - od sljedećeg kraja framea. S tri, frame prije
   zadnjeg ostaje cijeli dok se sljedeći crta (hostov Frame blend ga pokazuje
   uz zadnji). Woven frame ipak uzima prve dvije kao jednu. */
void      aga_set_framebuffer3(aga_t *a, uint32_t *f2);
void      aga_set_pages(aga_t *a, int n);
int       aga_frame_page(const aga_t *a);      /* stranica zadnjeg gotovog framea, 0..AGA_PAGES-1 */
int       aga_live_page(const aga_t *a);       /* ...i one koja se crta */

/* ---- audio ---------------------------------------------------------------- */
/* Izvuci `frames` stereo 16-bitnih sampleova na `rate` Hz. Vraća proizvedenih frameova. */
int      aga_audio_pull(aga_t *a, int16_t *lr, int frames, int rate);
/* Paulini stepovi, za HDMI-jevu band-limited Paulu (arm/aga_blep.h): razina
   svakog kanala - njegov sample puta njegov volume, 0 dok je tih, maskiran
   ili modulira drugi - od colour clocka na kojem se mijenja, brojeno od
   boota. Logira se samo dok je uključeno (razina kanala se tada logira
   iznova). aga_audio_steps uzima sve što je tamo, redom kojim su nastali, i
   kaže colour clock do kojeg je svaki step unutra: kasniji dolaze na njemu
   ili poslije. */
typedef struct aga_step { uint64_t t; int16_t level; uint8_t ch, pad[5]; } aga_step_t;
#define AGA_STEP_RING 8192
void     aga_audio_steps_on(aga_t *a, int on);
int      aga_audio_steps(aga_t *a, aga_step_t *out, int max, uint64_t *now);

/* ---- virtualni floppy drives (ADF images) --------------------------------- */
/* Dok je i jedan virtualni disk umetnut, DSK* registri se emuliraju (pravi
   drives su nedostupni); inače se prosljeđuju na ext_write/ext_read. */
int      aga_disk_insert(aga_t *a, int drive, const uint8_t *adf, uint32_t size, int wprot); /* kopira; 0 = ok */
void     aga_disk_eject(aga_t *a, int drive);
int      aga_disk_inserted(const aga_t *a, int drive);
int      aga_disk_active(const aga_t *a);
const uint8_t *aga_disk_image(const aga_t *a, int drive, uint32_t *size, int *dirty);
/* drive control linije: zrcali CIA-B PRB upise; zamjenjuje CIA-A PRA bitove
   2-5 kad vrati 1 */
void     aga_disk_cia_prb(aga_t *a, uint8_t prb);
int      aga_disk_cia_pra(aga_t *a, uint8_t *bits);
uint8_t  aga_disk_cia_prb_mask(const aga_t *a);   /* SELx bitovi koje treba držati visoko na pravoj CIA */

/* ---- ubacivanje stanja (snapshots) ---------------------------------------- */
void     aga_set_color(aga_t *a, int index, uint32_t rgb);          /* unos palete 0..255 */
/* Učitaj WinUAE-style custom register image (256 x u16, offsets 0..0x1FE) kao
   stanje na početku framea: write-only registri se pišu, strobeovi preskaču,
   SET/CLR registri učitavaju apsolutno. Zraka se resetira na liniju 0. */
void     aga_load_registers(aga_t *a, const uint16_t *regs);

/* ---- DMA slot trace (buildaj core s -DAGA_TRACE) -------------------------- */
/* Jedan unos po (linija, colour clock) framea koji se crta, složen kao
   [AGA_MAX_VPOS][AGA_MAX_HPOS]. type 0 znači da je slot bio slobodan. Kodovi
   odgovaraju onima koje WinUAE piše u svoje profile DMA zapise, pa se trace
   može direktno diffati prema snimci (tools/tracecmp.py). */
#define AGA_DMA_FREE     0
#define AGA_DMA_REFRESH  1
#define AGA_DMA_CPU      2
#define AGA_DMA_COPPER   3
#define AGA_DMA_AUDIO    4
#define AGA_DMA_BLITTER  5
#define AGA_DMA_BITPLANE 6
#define AGA_DMA_SPRITE   7
#define AGA_DMA_DISK     8

typedef struct aga_slot {
    uint8_t  type;
    uint16_t reg;      /* registar kojem pristup pripada */
    uint32_t addr;     /* chip adresa čitana ili pisana */
} aga_slot_t;

/* NULL osim ako je core buildan s AGA_TRACE. Vrijedi do sljedećeg framea. */
const aga_slot_t *aga_dma_trace(const aga_t *a);

/* ---- debug ---------------------------------------------------------------- */
/* Lock-free čitanje zrake: VPOSR/VHPOSR ravno iz vpos/hpos, bez mutexa. To
   su najvrući registri koje igra dira (svaka kratka odgoda je čekanje zrake),
   a serijalizirati ih prema chipset threadu košta više od čitanja. */
int      aga_is_beam_reg(uint32_t reg);
uint32_t aga_peek_beam(const aga_t *a, uint32_t reg, int size);
/* isto, plus colour clocks protekli od zadnjeg koraka chipset threada, pa
   čekanje zrake vidi svaku poziciju a ne samo višekratnike koraka; same_line:
   nikad preko kraja trenutne linije */
uint32_t aga_peek_beam_at(const aga_t *a, uint32_t reg, int size, uint32_t add_cck, int same_line);
/* dvije polovice toga: zraka kao jedna riječ (vpos, hpos, LOF, LOL iz istog
   trenutka), pa vrijednost registra iz nje - da pozivatelj može uzeti riječ
   PRIJE nego pročita clock prema kojem mjeri add_cck */
uint32_t aga_beam_word(const aga_t *a);
uint32_t aga_beam_value(const aga_t *a, uint32_t bw, uint32_t reg, int size, uint32_t add_cck, int same_line);
uint16_t aga_peek_reg(const aga_t *a, uint32_t reg);
uint16_t aga_peek_dmacon(const aga_t *a);   /* živi DMACON, ne akumulacija */
uint32_t aga_peek_dmacon_log(const aga_t *a, int i);  /* zadnjih 8 upisa, najstariji prvi */
uint32_t aga_peek_beamcon0_log(const aga_t *a, int i); /* zadnjih 8, najstariji prvi */
uint32_t aga_peek_audirq(const aga_t *a, int i);     /* audio prekidi po izvoru */
uint32_t aga_peek_copdbg(const aga_t *a, int i);     /* povijest restarta coppera, copperovi BPLCON0 upisi */
void     aga_dbg_event_cpu(aga_t *a, uint32_t reg, uint16_t value);   /* 68k upis registra, za event log */
uint32_t aga_peek_evlog(const aga_t *a, int i);      /* 0: broj, pa A,B parovi */
uint32_t aga_peek_fetch_stat(const aga_t *a, int i);  /* 0 linije, 1 nema window, 2 nema DMA,
                                                         3 nema planeova, 4 previše, 5 dohvaćeno */
void     aga_set_frame_skip(aga_t *a, int on);   /* preskoči crtanje cijelih frameova dok host zaostaje */
void     aga_set_frame_rate(aga_t *a, int fps);  /* crtaj fps frameova u sekundi, ravnomjerno raspoređenih; 0 = svi */
int      aga_last_frame_skipped(const aga_t *a); /* frame koji je zadnji završio nije nacrtan */
int      aga_frame_src_rate(const aga_t *a);     /* 50 PAL, 60 NTSC */
uint32_t aga_frames_skipped(const aga_t *a);
void     aga_set_render(aga_t *a, int on);   /* 0 = samo timing, bez piksela: za ploču bez video izlaza */   /* zadnja vrijednost napisana u registar */
uint32_t aga_peek_color(const aga_t *a, int index);     /* 24-bitni unos palete 0..255 */
uint32_t aga_peek_bplpt(const aga_t *a, int plane);
uint32_t aga_peek_copper_pc(const aga_t *a);
/* P26 read-only Copper fetch evidence; keys 0..11.
 * 0 actual word fetches, 1 actual reloads, 2 actual Copper PC,
 * 3 state (0 stop, 1 read1, 2 read2, 4 wait, 6 blitter-wait),
 * 4 last fetched raw instruction words, 5 pending reload,
 * 6 first fetched address, 7 first fetched instruction pair,
 * 8 last fetched word address, 9 recent Copper BPLCON0 move count,
 * 10 program COP1LC, 11 current Copper WAIT target v/h. */
uint32_t aga_peek_copper_diag_v26(const aga_t *a, int key);

void     aga_set_log(aga_t *a, void (*log)(void *user, const char *msg), void *user);

#ifdef __cplusplus
}
#endif
#endif /* AGA_CHIPSET_H */
