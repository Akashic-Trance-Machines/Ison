/* Ison, a drone choir synth for the M-VAVE FM-1: the app's half of the contract with fm1-base (device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "ISON"
#define APP_SPLASH_RGB RGB(98, 214, 219)
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */
#define DRONE_MAX_LAYERS 6               /* singers a note (the core's own default is 24): as dsp.c is built (fm1.toml) */

/* the store: the current sound, the panel calibration (the platform's), the user presets; their flash offsets */
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_USER, OBJ_NOBJ };
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xDA000u}

void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);

/* the host simulator's checks (host/plat_host.c "expect") */
/* the Mac app's link: SysEx frames F0 7D 44 53 .. F7 (app.c "link") */
#define APP_SYSEX
int app_sysex(const uint8_t *p, uint32_t n);

#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
