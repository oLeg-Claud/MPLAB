#include <avr/io.h>
#include <selfpower.h>
#include <tools.h>

#undef _SFR_ASM_COMPAT
#define _SFR_ASM_COMPAT 1
#undef _AVR_SFR_DEFS_H_
#include <avr/sfr_defs.h>

selfpower_t<GETARG_12(SELFPOWER)> selfpower;

#undef _SFR_ASM_COMPAT
#define _SFR_ASM_COMPAT 0
#undef _AVR_SFR_DEFS_H_
#include <avr/sfr_defs.h>
