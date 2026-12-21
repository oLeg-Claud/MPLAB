#include <avr/io.h>
#include <AIS328s.h>

 #undef _SFR_ASM_COMPAT
 #define _SFR_ASM_COMPAT 1
 #undef _AVR_SFR_DEFS_H_
 #include <avr/sfr_defs.h>

 ais328_t<GETARG_12(AIS328)> ais328;

 #undef _SFR_ASM_COMPAT
 #define _SFR_ASM_COMPAT 0
 #undef _AVR_SFR_DEFS_H_
 #include <avr/sfr_defs.h>
