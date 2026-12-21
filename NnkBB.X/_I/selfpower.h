#include <avr/io.h>
#include <tools.h>


#if !defined(SELFPOWER)
# error "Global define SELFPOWER=PORT,BIT"
#endif

template <uint8_t PORT, uint8_t BIT>
class selfpower_t
{
	#define ddr  _SFR_IO8(PORT-1-__SFR_OFFSET)
	#define port _SFR_IO8(PORT-__SFR_OFFSET)
	#define bit_mask _BV(BIT)

	private:
	//nnkcallback_t cbf;
	
	public:
	// начальная инициализация
	INLINE_FORCE selfpower_t(void)
	{
		ddr |= bit_mask;
		port &= ~bit_mask;
	};
	INLINE_FORCE void Off(void)
	{
		port &= ~bit_mask;
	};
	INLINE_FORCE void On(void)
	{
		port |= bit_mask;
	};
};

#undef _SFR_ASM_COMPAT
#define _SFR_ASM_COMPAT 1
#undef _AVR_SFR_DEFS_H_
#include <avr/sfr_defs.h>

extern selfpower_t<GETARG_12(SELFPOWER)> selfpower;

#undef _SFR_ASM_COMPAT
#define _SFR_ASM_COMPAT 0
#undef _AVR_SFR_DEFS_H_
#include <avr/sfr_defs.h>
