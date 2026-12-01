/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal (the fm1-base template this began as) and monster (the cats) */
/* POCKET CATULATOR (it was MOGGY while it was being made): a synth that only makes cat noises. This header is the app's half of the contract with the platform
 * (device/unity.c, host/plat_host.c). The sound is cat_engine.c; the screens and controls are app.c. */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "POCKET CATULATOR"
#define APP_BIG_FONT FONT_M              /* the splash's name: in FONT_L it is 256 pixels wide, in this 190 */
#define APP_TAGLINE "IT ONLY MAKES CAT NOISES"
#define APP_SPLASH_RGB RGB(240, 150, 60)
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */
#define APP_TOUCH                        /* velocity from the keys (lib/touch.h) */
#define APP_CANVAS_PX (240u * 184u)      /* the picture between the tabs and the foot is drawn whole */

/* the store: the cats (the settings), the panel calibration (the platform's) and Bluetooth's slot (unused: no
 * Bluetooth in this firmware; the slot is kept so the map matches the starter's), and their flash offsets */
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_BLE, OBJ_NOBJ };
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xDE000u}

/* the contract: the platform calls these */
void app_init(void);                     /* boot: the engine, then the saved cats (or the eight it comes with) */
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);   /* audio interrupt: n stereo frames, 24-bit */
void app_panic(void);                    /* silence now (before an update rewrites the flash) */
void app_ui_init(void);                  /* the first screen, after the splash */
void app_frame(void);                    /* the UI: input and a redraw, about 60 times a second */
void app_input_only(void);               /* between frames: input only */
void app_say(const char *a, const char *b);   /* a short message on the screen and to a screen reader */

/* the host simulator's checks (host/plat_host.c "expect"): screen, cat, who, zone, amt0..amt4, amount, call, tin0, tin1,
 * fill0, fill1, room, far, door, off (bits), nudge0..nudge4, octave, dirty, voices, playing, mouth (0..100),
 * purring, hissing, wheel, breed, line (the breed's red line), and an ear: fp_new, fp_keep, fp_diff, fp_loud,
 * fp_bright, fp_zc, fp_ms (app.c fp_take) */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
#define APP_HOST_REBOOT                  /* a reboot forgets what RAM held */
void app_host_reboot(void);
