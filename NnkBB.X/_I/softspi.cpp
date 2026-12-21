#include <avr/io.h>
#include <softspi.h>

 #undef _SFR_ASM_COMPAT
 #define _SFR_ASM_COMPAT 1
 #undef _AVR_SFR_DEFS_H_
 #include <avr/sfr_defs.h>

 soft_spi_t<GETARG_16(SOFTSPI)> sspi;

 #undef _SFR_ASM_COMPAT
 #define _SFR_ASM_COMPAT 0
 #undef _AVR_SFR_DEFS_H_
 #include <avr/sfr_defs.h>

