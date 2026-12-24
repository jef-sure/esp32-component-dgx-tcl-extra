#pragma once

#include "dgx_romfs.h"
#include "extra_priv.h"

/* The pack of files a value names, one the program lends to the scripts as "&res". */
dgx_tcl_status_t extra_pack_of(dgx_tcl_call_t *call, dgx_tcl_value_t value, const dgx_romfs_t **pack);
