/* SPDX-License-Identifier: GPL-2.0-only
 * ADF files on a USB drive, for the menu. The menu (core 3) asks, the USB core
 * reads; nothing on either side waits. While `busy` everything in here is the
 * USB core's, else the menu's. Read only. */
#ifndef FRF_FILES_H
#define FRF_FILES_H
#include <stdint.h>
#define FRF_FILES_MAX  1200
#define FRF_FILES_NAME 60
#define FRF_FILES_DEEP 8
enum { FK_VOLUME, FK_DIR, FK_ADF };
enum { FE_NONE, FE_NO_DRIVE, FE_NO_FS, FE_READ, FE_DAMAGED, FE_DEEP };
enum { FQ_NONE, FQ_SCAN, FQ_ENTER, FQ_UP, FQ_LOAD };
struct frf_file { char name[FRF_FILES_NAME]; uint32_t cluster, size; uint8_t kind, contig; };
struct frf_files {
    volatile uint8_t busy, asked, error, loaded;    /* loaded: the image of the last FQ_LOAD is complete */
    volatile uint32_t media;                        /* goes up when a drive comes or goes */
    volatile uint32_t done;                         /* bytes of the image so far */
    uint32_t what; uint8_t *image;                  /* of the question */
    int n, depth, volumes, other;                   /* entries; 0 = the top of a volume; .adf files of another size */
    char path[96];
    struct frf_file f[FRF_FILES_MAX];
};
extern struct frf_files frf_files;
int  frf_files_ask(int question, uint32_t index, uint8_t *image);       /* 0: busy */
const char *frf_files_error_text(int e);
void frf_files_service(void);                                           /* USB core */
/* the drives, frf_tinyusb_msc_bridge.c */
uint32_t frf_msc_unit_sectors(unsigned unit);
int  frf_msc_host_read(unsigned unit, uint32_t lba, uint32_t n);        /* up to 16 sectors; 0: not now */
int  frf_msc_host_poll(const uint8_t **data);                           /* 0 not yet, 1 there, -1 failed */
uint32_t frf_msc_media(void);
#endif
