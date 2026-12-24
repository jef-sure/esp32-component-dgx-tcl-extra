#pragma once

#include "dgx_tcl.h"

/* Lends the scripts the pack res, "&res"; the same pack read in pieces, "&res_read"; once more with a byte of
 * sounds/beep.wav that cannot be read, "&res_cut"; and the sounds built into the program, "&test". False when one of them
 * does not open. */
bool test_pack_add(dgx_tcl_t *tcl);
