/* The shared DSP core (../core), compiled apart at -O2 (fm1.toml o2): float only, fastmath.h instead of libm,
 * its memory a block the app lends (DRONE_NO_LIBM, DRONE_NO_MALLOC: fm1.toml o2_cflags). */
#include "../core/dronedsp.c"
#include "../core/drone_presets.c"
