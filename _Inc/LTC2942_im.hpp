#pragma once

// Universal temperature format. Define globally for all project sources:
// LTC_TEMP_INT16=1: signed tenths of C; =0 or undefined: original float C.
// charge_t and generated metadata must use the same format.
// Include this header instead of, never together with, another LTC2942 variant.
#ifndef LTC_TEMP_INT16
#define LTC_TEMP_INT16 0
#endif
#if LTC_TEMP_INT16 != 0 && LTC_TEMP_INT16 != 1
#error "LTC_TEMP_INT16 must be 0 or 1"
#endif
#include <stdint.h>
#include <string.h>

#include <avr/io.h>
#include <tools.h>
#include <twi_im.hpp>
#include <getarg.h>

typedef struct __attribute__((packed))
{
	uint8_t status;
	float AccCharge;
	float remainCharge;
	uint8_t proc;
	uint16_t HoursLleft;
#if LTC_TEMP_INT16 == 1
    int16_t T; // Temperature in 0.1 C units.
#else
    float T; // Temperature in C.
#endif
	float V;
	float I;
//	uint8_t SC;
//	uint8_t GC;
//    uint8_t timout;
//    uint8_t twi_busy;
//    uint16_t address;				
//    uint16_t writePtr;				
//    uint8_t  writeLength;			
//    uint16_t readPtr;				
//    uint8_t  readLength;				
//    uint8_t  switchToRead;			
//    uint8_t  errorState;	
//    uint8_t  state;		
//	uint16_t Callback;
} ltc2942data_t;

typedef union
{
	uint16_t qzLH[2];
	uint32_t qz;
} charge_u;

typedef  twi_im_t<LTC2942> i2ci_inst;

typedef struct __attribute__((packed))
{
	i2ci_inst twi;
	uint8_t timeout;
	float* BatVolum;
	ltc2942data_t pdata;

	float expfltI;
	charge_u Carge;
	charge_u SetCarge;

	volatile uint8_t StateSetC;
	volatile uint8_t StateGetC;
	
	uint8_t send[3];
	uint8_t read[2];
} ltc2942cstruct_t;

#define  TWI_N GETARG_1(LTC2942)

	
#if TWI_N == I2C0
# define  INSTATCE_LTC2942C(x) ltc2942cstruct_t ltc2942c::AllData; ISR(TWI0_TWIM_vect) {ltc2942c::AllData.twi._isr(); }
#else
# define  INSTATCE_LTC2942C(x) ltc2942cstruct_t ltc2942c::AllData; ISR(TWI1_TWIM_vect) {ltc2942c::AllData.twi._isr(); }
#endif

class ltc2942c
{
	public:
    static ltc2942cstruct_t AllData;
//	static i2ci_inst twi;
//	static uint8_t timeout;
//	static float* BatVolum;
//	static ltc2942data_t pdata;
//
//	static float expfltI;
//	static charge_u Carge;
//	static charge_u SetCarge;
//
//	static volatile uint8_t StateSetC;
//	static volatile uint8_t StateGetC;
//	
//	static uint8_t send[3];
//	static uint8_t read[2];

	#define  LTCADR  0b1100100
	#define  CONTDEF 0b00000000
	#define  CONTV   0b10000000
	#define  CONTT   0b01000000
	#define  ACOVF   0b00100000
	enum{
		// NAME ADDRESS           REGISTER DESCRIPTION R/W DEFAULT
		STASTUS=0x00,				// A Status R See Below
		CONTROL=0x01,				// B Control  R/W 3Ch
		ACC_CHARGE_H=0x02,			// C Accumulated Charge MSB R/W 7Fh
		ACC_CHARGE_L=0x03,			// D Accumulated Charge LSB  R/W FFh
		THRESHOLD_CHARGE_HI_H=0x04, // E Charge Threshold High MSB R/W FFh
		THRESHOLD_CHARGE_HI_L=0x05, //F Charge Threshold High LSB R/W FFh
		THRESHOLD_CHARGE_LO_H=0x06, //G Charge Threshold Low MSB R/W 00h
		THRESHOLD_CHARGE_LO_L=0x07, //H Charge Threshold Low LSB  R/W 00h
		V_H=0x08,					// I Voltage MSB R XXh
		V_L=0x09,					// J Voltage LSB  R XXh
		THRESHOLD_V_HI=0x0A,		// K Voltage Threshold High R/W FFh
		THRESHOLD_V_LO=0x0B,		// L Voltage Threshold Low  R/W 00h
		T_H= 0x0C,					// M Temperature MSB R XXh
		T_L= 0x0D,					// N Temperature LSB  R XXh
		THRESHOLD_T_HI=0x0E,		// O Temperature Threshold High R/W FFh
		THRESHOLD_T_LO=0x0F,		// P Temperature Threshold Low  R/W 00h
	};
	
//    static void _update(void)
//    {
//                AllData.pdata.SC = AllData.StateSetC;
//                AllData.pdata.GC = AllData.StateGetC;
//                AllData.pdata.timout = AllData.timeout;
//                AllData.pdata.twi_busy = AllData.twi.IsBusy();
//                
//                AllData.pdata.address = AllData.twi.address;
//                AllData.pdata.writePtr = (uint16_t) AllData.twi.writePtr;
//                AllData.pdata.writeLength = AllData.twi.writeLength;
//                AllData.pdata.readPtr = (uint16_t) AllData.twi.readPtr;
//                AllData.pdata.readLength = AllData.twi.readLength;
//                AllData.pdata.switchToRead = AllData.twi.switchToRead;
//                AllData.pdata.errorState = AllData.twi.errorState;
//                AllData.pdata.state = AllData.twi.state;
//                AllData.pdata.Callback = (uint16_t) AllData.twi.Callback;
//    }
//    
	static void TWIHandler(void)
	{
		if (!AllData.twi.IsBusy())
		{
			if (AllData.StateGetC)
			{
				switch (AllData.StateGetC)
				{
					case 1:
					if (!AllData.StateSetC)
					{
						AllData.twi.Initialize();
						AllData.send[0] = CONTROL; AllData.send[1] = CONTV;
						if (AllData.twi.Write(LTCADR, AllData.send, 2))
						{
						    AllData.StateGetC = 2;
						}
					}
					break;
					
					case 3:
					AllData.pdata.V = ScaleV((uint16_t) AllData.read[0]<<8 | AllData.read[1]);
					AllData.send[0] = CONTROL; AllData.send[1] = CONTT;
					if (AllData.twi.Write(LTCADR, AllData.send, 2))
					{
					    AllData.StateGetC = 4;
					}
					break;
					
					case 5:
					AllData.pdata.T = ScaleT((uint16_t) AllData.read[0]<<8 | AllData.read[1]);
					AllData.send[0] = STASTUS;
					if (AllData.twi.WriteRead(LTCADR, AllData.send, 1, AllData.read, 1))
					{
					    AllData.StateGetC = 6;
					}
					break;
					
					case 6:
					AllData.pdata.status = AllData.read[0];
					if (AllData.pdata.status & ACOVF)
					{
						AllData.send[0] = ACC_CHARGE_H; AllData.send[1] = 0; AllData.send[2] = 0;
						if (AllData.twi.Write(LTCADR, AllData.send, 3))
						{
						    AllData.StateGetC = 7;
						}
					}
					else
					{
						AllData.send[0] = ACC_CHARGE_H;
						if (AllData.twi.WriteRead(LTCADR, AllData.send, 1, AllData.read, 2))
						{
						    AllData.StateGetC = 8;
						}
					}
					break;
					
					case 7:
					AllData.Carge.qzLH[1]++;
					AllData.Carge.qzLH[0] = 0;
					StopGet();
					break;
					
					case 8:
					uint16_t tmpC =  (uint16_t) AllData.read[0]<<8 | AllData.read[1];
					AllData.pdata.I = ScaleI(tmpC-AllData.Carge.qzLH[0]);
					AllData.expfltI =  AllData.expfltI * (1 - 0.1) + AllData.pdata.I * 0.1;
					AllData.Carge.qzLH[0] = tmpC;
					StopGet();
					break;					
				};			                
			}
			if (AllData.StateSetC)
			{
				switch(AllData.StateSetC)
				{
					case 1:
					if (!AllData.StateGetC)
					{
						AllData.send[0] = ACC_CHARGE_H; 
                        AllData.send[1] = (uint8_t)(AllData.SetCarge.qzLH[0]>>8); 
                        AllData.send[2] = (uint8_t) AllData.SetCarge.qzLH[0];
						AllData.twi.Initialize();
						if (AllData.twi.Write(LTCADR,AllData.send,3))
						{
						    AllData.StateSetC = 2;
						}
					}					
					break;
					
					case 2:
					  AllData.Carge.qz = AllData.SetCarge.qz;
					  AllData.StateSetC = 0;
					  AllData.twi.Deinitialize();
					break;
				}
			}
		}
//        _update();
	}
	static void DelayHandler(void)
	{
		// Do not modify send[] while the interrupt-driven transfer uses it.
        if (!AllData.twi.IsBusy())
		{
			switch (AllData.StateGetC)
			{
				case 2:
					AllData.send[0] = V_H;
					if (AllData.twi.WriteRead(LTCADR, AllData.send, 1, AllData.read, 2))
					{
					    AllData.StateGetC = 3;
					}
				break;
				
				case 4:
					AllData.send[0] = T_H;
					if (AllData.twi.WriteRead(LTCADR, AllData.send, 1, AllData.read, 2))
					{
					    AllData.StateGetC = 5;
					}
				break;				
			};
		}
//        _update();
	}
    static void Get(void* data, float* bat)
	{
		memcpy(data, &AllData.pdata, sizeof(ltc2942data_t));
		AllData.BatVolum = bat;
		if (!AllData.StateGetC) 
		{
			AllData.StateGetC = 1;
			TWIHandler();
		}
	}
    static void Set(float* ch)
    {
		AllData.SetCarge.qz = ReScaleCharge(*ch);		
		AllData.StateSetC = 1;
		TWIHandler();		
	}
	
	static void I2CErr(void)
	{
		i2c_host_error_t e = AllData.twi.ErrorGet();
		AllData.pdata.status = e;		
		AllData.StateSetC = 0;
		AllData.StateGetC = 0;
		AllData.twi.Deinitialize();
//        _update();
	}
	
	private:
	
	static void StopGet(void)
	{
		AllData.pdata.AccCharge = ScaleCharge(AllData.Carge.qz);
		AllData.pdata.remainCharge = *AllData.BatVolum - AllData.pdata.AccCharge;
		
		if (AllData.pdata.remainCharge < 0) AllData.pdata.proc = 0;
		else AllData.pdata.proc = AllData.pdata.remainCharge/ *AllData.BatVolum*100;
		if (AllData.pdata.remainCharge < 0) AllData.pdata.HoursLleft = 0;
		else if (AllData.expfltI > 1) AllData.pdata.HoursLleft =  AllData.pdata.remainCharge*1000/AllData.expfltI;
		
		AllData.StateGetC = 0;
		AllData.twi.Deinitialize();
   //     _update();
	}
INLN static float ScaleI(int32_t dC)
{
	return dC * 0.085/128/ (2.097152/3600);
}
#if LTC_TEMP_INT16 == 1
INLN static int16_t ScaleT(uint16_t rowT)
{
    // Preserve original conversion (including its -273 offset), scaled by 10.
    // Round to nearest 0.1 C, with half values rounded away from zero.
    const float scaled = 600.0f / 65535.0f * rowT - 273.0f;
    return (int16_t)(scaled >= 0.0f ? scaled + 0.5f : scaled - 0.5f);
}
#else
INLN static float ScaleT(uint16_t rowT)
{
    return 600.0/0xFFFF*rowT - 273;
}
#endif
INLN static float ScaleV(uint16_t rowV)
{
	return 6.0/0xFFFF*rowV;
}
INLN static float ScaleCharge(uint32_t rowC)
{
	return 0.085/128 * rowC / 1000.0;
}
INLN  static uint32_t ReScaleCharge(float rowC)
{
	return rowC * 1000.0/0.085*128;
}
	
};
