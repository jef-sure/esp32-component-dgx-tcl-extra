#include "pcm.h"

const dgx_tcl_type_t dgx_tcl_pcm_type = {.name = "pcm"};

bool extra_pcm_valid(const dgx_tcl_pcm_t *pcm)
{
    return pcm && pcm->rate && (pcm->bits == 8 || pcm->bits == 16) &&
        (pcm->channels == 1 || pcm->channels == 2) && (!pcm->size || pcm->data) &&
        pcm->size % (pcm->channels * (pcm->bits / 8)) == 0;
}

size_t extra_pcm_frames(const dgx_tcl_pcm_t *pcm)
{
    return pcm->size / (pcm->channels * (pcm->bits / 8));
}

int16_t extra_pcm_sample(const dgx_tcl_pcm_t *pcm, size_t frame, unsigned channel)
{
    size_t index = frame * pcm->channels + (pcm->channels == 1 ? 0 : channel);
    if (pcm->bits == 8) return ((int)pcm->data[index] - 128) * 256;
    return (int16_t)((uint16_t)pcm->data[index * 2] | ((uint16_t)pcm->data[index * 2 + 1] << 8));
}

dgx_tcl_status_t dgx_tcl_extra_pcm_add(dgx_tcl_t *tcl, const char *name, const dgx_tcl_pcm_t *pcm)
{
    if (!extra_pcm_valid(pcm)) return DGX_TCL_ERROR;
    return dgx_tcl_ref_add(tcl, name, &dgx_tcl_pcm_type, (void *)pcm);
}
