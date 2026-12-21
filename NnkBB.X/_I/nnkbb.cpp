#include <avr/io.h>
#include <nnkbb.h>
#include <tools.h>

#undef _SFR_ASM_COMPAT
#define _SFR_ASM_COMPAT 1
#undef _AVR_SFR_DEFS_H_
#include <avr/sfr_defs.h>

nnkbb_t<GETARG_34(NNKBB)> nnk;

#undef _SFR_ASM_COMPAT
#define _SFR_ASM_COMPAT 0
#undef _AVR_SFR_DEFS_H_
#include <avr/sfr_defs.h>
