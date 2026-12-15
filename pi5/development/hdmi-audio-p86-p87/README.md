# Pi 5 Emu68 + StormAGA — HDMI audio P86 / P87 development snapshot

**Private development branch. Not a release or a standalone firmware image.**

## Hardware status (15 December 2026)

- **P86**: Pi 5 boots from its existing Amiga RDB hard drive, native VideoCore5 RTG works, and **HDMI audio is audible on hardware**. Tester reports **slight jitter**. This is the last sound-proven baseline.
- **P87**: Source compiled and passed host consistency checks, but **P87 has not been flashed or hardware-tested**. Only counters and the ARM OSD were extended. The HDMI MAI register setup, audio sampling parameters, ring-buffer policy, JIT, RTG and chipset scheduling remain unchanged.
- Previous HDMI debug: P84 rejected a malformed AVI read (state 0x18), corrected in P85/P86. The Pi 5 firmware currently uses a 1920x1080 canvas; frame-buffer size alone does not establish wire timing.

## Contents

These are **selected source snapshots** from the existing Pi 5 Emu68 working tree, not a duplicated 205 MB development folder:

- `src/stormaga/stormaga_hdmi_audio_pi5.c`: HDMI/MAI, AVI mode selection, PCM ring buffer and P87 diagnostics.
- `src/stormaga/ps_stormaga_protocol.c`: CPU2 chipset scheduler and Paula mixer call, P87 returned-frame counters.
- `src/stormaga/stormaga_hdmi_pi5.c`: firmware canvas, native VideoCore5 presentation and F12 OSD telemetry.
- `src/stormaga/p78_hdmi_pcm.h`, `stormaga_hdmi_pi5.h`, `stormaga_usb_worker_p31.h`: relevant interfaces.
- `src/aarch64/start.c`, `p68_adapter/bridge.c`, `CMakeLists.txt`: matching startup and integration snapshots.
- `usb/`: P81 ARM hotkeys and USB worker sources that predate P86 and remain part of its build.

**Integration caveat:** the original working tree depends on upstream Emu68, the StormAGA donor adapter/archive and other local Pi 5 sources not duplicated in this folder. The included CMakeLists has local donor paths and is not portable unchanged. This folder is a reviewable development snapshot, not a claim of an out-of-the-box GitHub build.

## P87 jitter test

On the P87 F12 OSD, compare counters 60 seconds apart, keeping the same audible workload:

| Field | Interpretation |
| --- | --- |
| `LINES` | CPU2 completed PAL scanlines (~15,600/s) |
| `PCM` | **Actual** frames returned by the Paula pull, not its requested maximum |
| `FULL16` | Number of calls returning all 16 requested frames |
| `BUF` | Current ring occupancy, sampled by CPU3 |
| `UND` | Buffer exhaustion/re-prime events |
| `DROP` | Ring-full dropped PCM frames |
| `WR` / `FR` | HDMI MAI FIFO-word writes and completed stereo frames |

At 48 kHz over 15,600 lines, normal production is about 48,000 frames. An unconditional 16 frames/line would be 249,600 frames and would produce drops; whether the donor returns 16 or only available PCM is **not yet established**. The current underflow policy re-primes at 1,024 frames, potentially causing a perceptible gap. Do not change that threshold or the CPU2 request size until the counts identify the actual failure.

Astra 6.2 recommended **measuring first** rather than changing HDMI/CTS timing now that audible output works.

## Verification

- P86 working-on-hardware SD kernel: `emu68-pi5-p86-astra-avi-mai-audio-TEST.img`; SHA-256 `55f09b5cc53edb52470b94111bbfdfb62b3be1ac17ef96c2a508070d1c1aaa19`.
- P87 locally compiled diagnostic kernel: `emu68-pi5-p87-audio-jitter-counters-TEST.img`; SHA-256 `9b69866c10cb8d43f4f9eef371eb413d4791a3e8df6e212c563c25277aafc692`.
- Neither kernel file, ROM, SD card partition, donor binary, or backup image is committed here. Hardware validation remains outstanding for P87.
- Existing P86 installation is intentionally not modified by this GitHub source commit.

The main branch is unchanged; develop and test P87 on this separate branch before any release promotion.
