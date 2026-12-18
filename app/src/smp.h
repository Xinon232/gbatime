/* halimj, 2026. GPL-3.0-or-later.
 * One output sample of the sound decoders (gbavideo's smp.h): on the GBA a
 * signed 8-bit half (a + b is the 9-bit sample); on the DS and 3DS
 * (GBT_PORT) 16 bits (a + b is the sample). */
#ifndef GBV_SMP_H
#define GBV_SMP_H
#include <stdint.h>
#ifdef GBT_PORT
typedef int16_t gbv_smp;
#else
typedef int8_t gbv_smp;
#endif
#endif
