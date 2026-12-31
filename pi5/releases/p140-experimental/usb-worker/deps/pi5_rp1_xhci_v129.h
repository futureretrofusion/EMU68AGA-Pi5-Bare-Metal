/* SPDX-License-Identifier: MIT
 * Raspberry Pi 5 native RP1 USB host preparation, v1.29.
 *
 * The Pi5 has two independent RP1 USB3 xHCI controllers, NOT the
 * Pi4 VL805. Firmware's pciex4_reset=0 may preserve RP1 PCIe setup.
 * These are controller-geometry and descriptor parsers only.
 * A real PCIe/BAR/DMA bring-up is required before a mouse can work.
 * No blind MMIO, controller reset, DMA, or fake HID reports here.
 */
#ifndef PI5_RP1_XHCI_V129_H
#define PI5_RP1_XHCI_V129_H
#include <stdint.h>
#include <stddef.h>

/* Candidate BCM2712 CPU-visible RP1 PCIe window reported by Pi5 BSP.
 * Do NOT dereference until actual FDT/PCIe BAR mapping and
 * initialized link have been independently confirmed on hardware. */
#define PI5_RP1_USB0_CANDIDATE UINT64_C(0x1f00200000)
#define PI5_RP1_USB1_CANDIDATE UINT64_C(0x1f00300000)
#define PI5_RP1_USB_BLOCK_BYTES UINT32_C(0x100000)
#define PI5_RP1_XHCI_CAP_CAPLENGTH  UINT32_C(0x00)
#define PI5_RP1_XHCI_CAP_HCSPARAMS1 UINT32_C(0x04)
#define PI5_RP1_XHCI_CAP_HCSPARAMS2 UINT32_C(0x08)
#define PI5_RP1_XHCI_CAP_HCCPARAMS1 UINT32_C(0x10)
#define PI5_RP1_XHCI_CAP_DBOFF      UINT32_C(0x14)
#define PI5_RP1_XHCI_CAP_RTSOFF     UINT32_C(0x18)
#define PI5_RP1_XHCI_OP_PORTSC1     UINT32_C(0x400)
#define PI5_RP1_USB_MAX_PORTS 16u

typedef struct {
    uint64_t cpu_addr;
    uint32_t cap_length;
    uint32_t hciversion;
    uint32_t maxslots;
    uint32_t maxintrs;
    uint32_t maxports;
    uint32_t maxscratchpads;
    uint32_t ctxbytes;
    uint32_t op_offset, runtime_offset, doorbell_offset;
    uint32_t portsc1;
} pi5_rp1_xhci_info_v129_t;

/* Source MUST refuse out-of-range/no-link accesses, and must be
 * **read-only**. Return 0 on a valid register read, else <0.
 * This injectable design allows tests without touching RP1 hardware. */
typedef int (*pi5_rp1_xhci_read32_v129)(
    void *ctx,uint64_t absolute_cpu_address,uint32_t *value);

int pi5_rp1_xhci_probe_readonly_v129(
   uint64_t cpu_base, pi5_rp1_xhci_read32_v129 reader, void *context,
   pi5_rp1_xhci_info_v129_t *out);

/* Generic USB HID boot-mouse descriptor parser. This does NOT
 * enumerate the USB device. It validates a real USB configuration
 * descriptor obtained by a future native xHCI EP0 transport and
 * extracts the interrupt-IN endpoint needed by that transport. */
typedef struct {
    uint8_t interface_num,protocol,endpoint,interval;
    uint16_t max_packet;
} pi5_rp1_hid_mouse_iface_v129_t;
int pi5_rp1_hid_mouse_config_v129(const uint8_t *config,size_t bytes,
                        pi5_rp1_hid_mouse_iface_v129_t *out);
#endif
