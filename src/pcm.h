#pragma once

#include "extra_priv.h"

extern const dgx_tcl_type_t dgx_tcl_pcm_type;
bool extra_pcm_valid(const dgx_tcl_pcm_t *pcm);
size_t extra_pcm_frames(const dgx_tcl_pcm_t *pcm);
int16_t extra_pcm_sample(const dgx_tcl_pcm_t *pcm, size_t frame, unsigned channel);
