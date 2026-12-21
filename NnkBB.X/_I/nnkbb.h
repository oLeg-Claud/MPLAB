#include <avr/io.h>
#include <util/delay_basic.h>
#include <uarts.hpp>
#include <tools.h>

#define WAIT_RESP 10 // 655 ms

typedef void (*nnkcallback_t)(int8_t size);

#if !defined(NNKBB)
# error "Global define NNKBB=SYS_timerX,SerialX,PORT,BIT"
#endif

#define NNKBB_Timer GETARG_1(NNKBB)
extern volatile uint8_t  NNKBB_Timer;
#define ComNNK GETARG_2(NNKBB)


template <uint8_t PORT, uint8_t BIT>
class nnkbb_t
{
	#define ddr  _SFR_IO8(PORT-1-__SFR_OFFSET)
	#define port _SFR_IO8(PORT-__SFR_OFFSET)
	#define bit_mask _BV(BIT)

	private:
	nnkcallback_t cbf;
	
	public:
	// начальная инициализация
	INLINE_FORCE nnkbb_t(void)
	{
		ddr |= bit_mask;
		port &= ~bit_mask;
	};
	INLINE_FORCE void DeInit(void)
	{
// 		ComNNK.buf[0] = 0xA6;
// 		ComNNK.Send(1);
		port &= ~bit_mask;
	};
	bool Cmd(nnkcallback_t callback)
	{
		if (NNKBB_Timer > 0) return false;
		port |= bit_mask;
		cbf = callback;
		NNKBB_Timer = WAIT_RESP;
		ComNNK.buf[0] = 0x02;
		ComNNK.Send(1);
		return true;
	}
	void initDAC(uint8_t ch1, uint8_t ch2)
	{
		while (NNKBB_Timer > 0);
		cbf = 0;
		ComNNK.buf[0] = 0x01;
		ComNNK.buf[1] = ch1; 
		ComNNK.buf[2] = ch2; 
		ComNNK.Send(3);	
		while(ComNNK.IsTx());
	}
	
	INLINE_FORCE void Handler(void)
	{
		if (ComNNK.Pool())
		{
			if (cbf) cbf(ComNNK.Count);
			cbf = 0;
			NNKBB_Timer = 0;
			ComNNK.set_rx();
		}
		else if (cbf && (NNKBB_Timer == 0))
		{
			cbf(-1);
			cbf = 0;
		}
	}
};

#undef _SFR_ASM_COMPAT
#define _SFR_ASM_COMPAT 1
#undef _AVR_SFR_DEFS_H_
#include <avr/sfr_defs.h>

extern nnkbb_t<GETARG_34(NNKBB)> nnk;

#undef _SFR_ASM_COMPAT
#define _SFR_ASM_COMPAT 0
#undef _AVR_SFR_DEFS_H_
#include <avr/sfr_defs.h>


