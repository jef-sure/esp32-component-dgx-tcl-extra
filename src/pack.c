#include "pack.h"
#include "dgx_tcl_romfs.h"

dgx_tcl_status_t extra_pack_of(dgx_tcl_call_t *call, dgx_tcl_value_t value, const dgx_romfs_t **pack)
{
    void *object;
    if (dgx_tcl_value_ref(call, value, &dgx_tcl_romfs_pack_type, &object) != DGX_TCL_OK) return DGX_TCL_ERROR;
    *pack = object;
    return DGX_TCL_OK;
}
