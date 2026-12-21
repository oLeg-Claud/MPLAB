#pragma once
#include <avr/io.h>
#include <tools.h>

template <uint8_t MOSI, uint8_t MOBIT, uint8_t MISO, uint8_t MIBIT, uint8_t CLK, uint8_t CLKBIT>
class soft_spi_t
{
	#define ddr_mosi _SFR_IO8(MOSI-1-__SFR_OFFSET)
	#define port_mosi _SFR_IO8(MOSI-__SFR_OFFSET)
	#define mosi_mask  _BV(MOBIT)

	#define ddr_miso _SFR_IO8(MISO-1-__SFR_OFFSET)
	#define pin_miso _SFR_IO8(MISO-2-__SFR_OFFSET)
	#define miso_mask  _BV(MIBIT)

	#define ddr_clk _SFR_IO8(CLK-1-__SFR_OFFSET)
	#define port_clk _SFR_IO8(CLK-__SFR_OFFSET)
	#define clk_mask  _BV(CLKBIT)

public:
	soft_spi_t()
	{
		port_mosi &= ~mosi_mask;
		port_clk &= ~clk_mask;
		ddr_mosi |= mosi_mask;
		ddr_clk |= clk_mask;
	}
	
private:
	INLINE_FORCE void clr_ssck(void){port_clk &= ~clk_mask;}
	INLINE_FORCE void set_ssck(void){port_clk |= clk_mask;}
	INLINE_FORCE void clr_sout(void){port_mosi &= ~mosi_mask;}
	INLINE_FORCE void set_sout(void){port_mosi |= mosi_mask;}
	INLINE_FORCE uint8_t check_miso(void){return pin_miso & miso_mask;}
		
public:
	void write8(uint8_t bt)
	{
		for (uint8_t i = 0; i < 8; i++)
		{
			clr_ssck();
			if (bt & 0x80) set_sout();
			else clr_sout();
			set_ssck();
			bt <<= 1;
		}
	//	clr_ssck();
	//	set_ssck();
	}
	uint16_t read16(void)
	{
		uint16_t acc16 = 0;
		for (uint8_t i = 0; i < 16; i++)
		{
			clr_ssck();
			acc16 <<= 1;         //000000x0
			set_ssck();
			if (check_miso()) acc16 |=1;
		}
//		clr_ssck();
//  		set_ssck();
		return acc16;
	}
// 	uint16_t read8(void)
// 	{
// 		uint16_t acc8 = 0;
// 		for (uint8_t i = 0; i < 8; i++)
// 		{
// 			acc8 << = 1;         //000000x0
// 			clr_ssck();
// 			if (check_miso()) acc8++;
// 			set_ssck();
// 		}
// 		clr_ssck();
// 		return acc8;
// 	}
};

 #undef _SFR_ASM_COMPAT
 #define _SFR_ASM_COMPAT 1
 #undef _AVR_SFR_DEFS_H_
 #include <avr/sfr_defs.h>

 extern soft_spi_t<GETARG_16(SOFTSPI)> sspi;

 #undef _SFR_ASM_COMPAT
 #define _SFR_ASM_COMPAT 0
 #undef _AVR_SFR_DEFS_H_
 #include <avr/sfr_defs.h>
