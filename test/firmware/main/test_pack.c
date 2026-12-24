#include <string.h>

#include "dgx_romfs.h"
#include "dgx_tcl_extra.h"
#include "dgx_tcl_romfs.h"
#include "sdkconfig.h"
#include "test_pack.h"
#ifdef CONFIG_DGX_TCL_EXTRA_SYNTH
#include "test_sounds.h"
static const dgx_tcl_sounds_blob_t test_blob = {.data = test_sounds, .size = test_sounds_size};
#endif

static dgx_romfs_t res, res_read, res_cut;
static uint32_t cut_at;

static esp_err_t read_res(void *ctx, uint32_t offset, void *buf, size_t n)
{
    if (ctx && offset <= cut_at && cut_at - offset < n) return ESP_FAIL;
    memcpy(buf, (const uint8_t *)res.source.mapped + offset, n);
    return ESP_OK;
}

static bool open_unmapped(void)
{
    dgx_romfs_file_t beep;
    if (!res.source.mapped || dgx_romfs_find(&res, "sounds/beep.wav", &beep) != ESP_OK) return false;
    cut_at = beep.offset + 1500;
    dgx_romfs_source_t source = {.size = res.source.size, .read = read_res};
    if (dgx_romfs_open_source(&source, &res_read) != ESP_OK) return false;
    source.ctx = &cut_at;
    return dgx_romfs_open_source(&source, &res_cut) == ESP_OK;
}

bool test_pack_add(dgx_tcl_t *tcl)
{
    return dgx_romfs_open_partition("res", &res) == ESP_OK && open_unmapped() &&
        dgx_tcl_ref_add(tcl, "&res", &dgx_tcl_romfs_pack_type, &res) == DGX_TCL_OK &&
        dgx_tcl_ref_add(tcl, "&res_read", &dgx_tcl_romfs_pack_type, &res_read) == DGX_TCL_OK &&
        dgx_tcl_ref_add(tcl, "&res_cut", &dgx_tcl_romfs_pack_type, &res_cut) == DGX_TCL_OK
#ifdef CONFIG_DGX_TCL_EXTRA_SYNTH
        && dgx_tcl_extra_sounds_add(tcl, "&test", &test_blob) == DGX_TCL_OK
#endif
        ;
}
