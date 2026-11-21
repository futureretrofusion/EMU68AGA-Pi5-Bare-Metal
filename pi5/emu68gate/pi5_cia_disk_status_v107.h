/* Pi5-only CIA-A drive pin refresh: original AGA sensor state, not fabricated */
#ifndef PI5_CIA_DISK_STATUS_V107_H
#define PI5_CIA_DISK_STATUS_V107_H
#include <stdint.h>
#include "../chipset119/bridge.h"
#include "pi5_cia_v61.h"
typedef struct {
 uint32_t refreshes, select_edges;
 uint8_t last_pin, last_raw, last_prb, last_selected;
} pi5_cia_disk_status_v107_t;
uint8_t pi5_cia_disk_refresh_v107(pi5_cia_disk_status_v107_t *s,
   pi5_aga119_t *aga, pi5_cia_v61_t *cia, uint8_t *shadow);
#endif
