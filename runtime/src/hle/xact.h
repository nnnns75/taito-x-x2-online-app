#pragma once
#include "../core.h"

u32 x2_xact_create(void);                          /* guest IXACT3Engine* (CoCreateInstance) */
void x2_xact_mix(float *out, u32 frames, u32 rate); /* adds the playing cues (x2_dsound_mix) */
