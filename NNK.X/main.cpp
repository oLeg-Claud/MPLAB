/*
 * NNK_avr128.cpp
 *
 * Created: 23.01.2024 14:58:56
 * Author : User
 
     FUSES:
     BOOTSiZE 0x10
     CODSIZE  0x60

	 .text=0x1000 flash segment
	 -T c:\AVR\avrxmega4.x - misc опция линкера ДОБАВИТЬ!!! -AVR128Dx
 */ 
#define FAST_SINGLE_SAMPLES

#ifdef USE_RTC
#define LTC_TEMP_INT16 1
#endif

#include <stddef.h>
#include <avr/io.h>
#include <avr/sleep.h>
#include <avr/wdt.h>
#include <avr/interrupt.h>
#include <ccp.h>
#include <tools.h>
#include <getarg.h>
#include <Indicator.hpp>
#include <usarts.hpp>
#include <protokol.h>
#include <crc.h>
#include <clock.hpp>
#include <Data.h> // данные для метаданных
#ifdef USE_RTC
#include <logg.hpp>
#endif
#include <MetaData.h> // для создания секции линкера "meta_data" после векторов прерываний
#include <flash_n.hpp>
#include <mx25l256.hpp>
#include <AIS328soft.hpp>
#include <pinout.hpp>

#include "nnk.hpp"
#include <eep_ix.hpp>
#include <twi_im.hpp>
#include <LTC2942_im.hpp>

#include <turbo.hpp>


using namespace nnk128;

INLN void resetPORTs(void)
{
	PORT_t* p = &PORTA;
	for (uint8_t i = 0; i<6; i++)
	{
		p->PINCONFIG = PORT_ISC_INPUT_DISABLE_gc;
		p->PINCTRLUPD = 0xFF;
		p++;
	}
}
void init3(void) __attribute__ ((naked)) __attribute__ ((section (".init3")));
void init3(void)
{
	resetPORTs();
//	for (uint16_t i = 0x4000; i<0x8000; i++) *(uint8_t*) i = 0xAA; 
}


#define Com serial2
#define	DEF_SPEED 125
#define EEP_OFFSET 8
#ifdef USE_RTC
#define NO_POWER_LEN (sizeof(uint32_t)*2+sizeof(uint8_t)+sizeof(charge_t))
#else
#define NO_POWER_LEN (sizeof(uint32_t)+sizeof(uint8_t)+sizeof(charge_t))
#endif
#define EEP_UPDATE_KADRS 900 //30min
#define DEFAULT_KADR -100000000
#define WDTO_N WDTO_250MS


INST_CLOCK;
INSTATCE_LTC2942C(LTC2942);
EEPROM_T(eep);


static ais328_t<AIS328SOFT> ais328;
static nnk_t<NNK> nnk;
indicator_t<DIOD> Indicator;
static ram_t<MX25L256> Ram;
static pinout_t<PWR> power;
static pinout_t<BATON> batOn;
//static ltc2942_t ltc2942;
static uint8_t TestModeTimer;
static WorkData_t workData={APP_IDLE,DEFAULT_KADR};
static volatile uint8_t ResetFunction NO_INIT;
static int32_t LastKadrEEPChargeUpdate;
static turbo_t<DEF_SPEED> Turbo;

#ifdef USE_RTC
static logg_t logger;
#endif

// реальные они-же виртуальные секции ROM
#define newbat (*(eep_new_bat_t*)0x8000) // from 0
#define daclevel (*(eep_nnk_dac_t*)0x8200) // from 1024

// реальная полная структура EEPROM
// 8-nop 8 16 32 4
//typedef struct __attribute__((packed))
//{
	//eep_batt_volum_t bat_vol; //4 adr64 
	//eep_save_state_t state; //8 -adr8
	//charge_t charge; //32 - adr 32
	//eep_errors_t err; //16 -adr16
//} eep_real_struct;

// виртуальные секции EEPROM
#define EEP_OFFSET_VOLUME 8 // from 8 len 4
#define EEP_OFFSET_ERR 16 // from 16 len 8
#define EEP_OFFSET_ERR_QZ 16+8 // from 16 len 4
#define EEP_OFFSET_KADR_CHARGE 32 // from 512

// реальные  EEPROM
#define eep_errors (*(eep_errors_t*) (EEPROM_START + EEP_OFFSET_ERR))
#define eep_kadr_charge (*(eep_save_state_and_charge_t*) (EEPROM_START + EEP_OFFSET_KADR_CHARGE))
#define eep_batt_volum (*(eep_batt_volum_t*) (EEPROM_START + EEP_OFFSET_VOLUME))


static bool Powered(void)
{
	return power.IsOn();
}
static void StandBy(bool fullStop)
{
  power.Off();
  if(fullStop) batOn.Off();
  else batOn.On();	
}
static void WakeUp()
{
	batOn.On();	
	power.On();
}

// СОБЫТИЕ: постановка на задержку пользователем
static void ResetErrorsInEEP(void)
{
	eep_errors_t e = {0,0,0,DEFAULT_KADR,DEFAULT_KADR};
	eep.Save(EEP_OFFSET_ERR, &e, sizeof(eep_errors_t));
}
// СОБЫТИЕ: ошибка кварца
static void SaveQzErrInEEP(void)
{
	eep.Save(EEP_OFFSET_ERR_QZ, &workData.time, 4);
}

// СОБЫТИЕ: аномальный ресет
static void SaveResetInEEP(int32_t* restored_kadr)
{
	reset_t r;
	r.ResetCount = eep_errors.reset.ResetCount+1;
	r.ResetFunction = ResetFunction;
	r.kadr_Reset = *restored_kadr;
	r.ResetRegister = RSTCTRL.RSTFR;
	eep.Save(EEP_OFFSET_ERR, &r, 4);
}

static void SaveChargeAndStateToEEP_Async(void)
{
	LastKadrEEPChargeUpdate = workData.time;	
	eep.Save_Async(EEP_OFFSET_KADR_CHARGE, &workData.AppState, sizeof(eep_save_state_and_charge_t));
}



static void UpdateFromEEP(void)
{
	nnk.updateDACREF(&daclevel.DAC1);
	ltc2942c::Set(&eep_kadr_charge.charge.AccCharge);
//	return eep_kadr_charge.charge.AccCharge == 0;
	//if (res) ltc2942.ResetCharge();
	//return res;
}
static void UpdateWorkData(void)
{
#ifdef FAST_SINGLE_SAMPLES
     int32_t sum_x = 0, sum_y = 0, sum_z = 0;
    
    for (uint16_t i = 0; i < 768; i++)
    {             
     // proverka gotovnoti novih dannix     
        _delay_ms(1); //  если F = 1000, то delay 1 ms. Если 400 то 3 delay
         wdt_reset();
        sum_x += ais328.readX();
        sum_z += ais328.readY();  
        sum_y += ais328.readZ();
    }
    workData.accel.X = sum_x/768;
    workData.accel.Y = sum_y/768;
    workData.accel.Z = sum_z/768;
#else    
    ais328.sample();    
	ais328.get_data(&workData.accel);
#endif    
	nnk.get(&workData.nnk.nk1);
}
static void RunCmd(void)
{
	wdt_disable();
    
	switch (Com.buf[CMD_POS])
	{
		case CMD_TIME_SYNC:
		if ((Com.Count == HEADER_LEN + 4 + CRC_LEN)
          ||(Com.Count == HEADER_LEN + 8 + CRC_LEN))
		{
			int32_t* wait_time = (int32_t*) &Com.buf[DATA_POS];
			//setup sleep timer, stop all peripheral work, goto idle mode
			if (*wait_time == 0)
			{
				workData.AppState = APP_IDLE;  
				StandBy(true);
                #ifdef USE_RTC
                logger.write_StopWorkTime(workData.rtc);
                #endif
			}
			else
			{
				Clock.resetTik();
				workData.time = *wait_time;
                #ifdef USE_RTC
                if (Com.Count == HEADER_LEN + 8 + CRC_LEN) workData.rtc = *((uint32_t*) &Com.buf[DATA_POS+4]);
                logger.start_new_record();
                logger.write_StartDelayTime(workData.rtc);
                #endif
				if (workData.AppState > APP_DELAY)
				{
					workData.AppState = APP_SET_TIME;
					StandBy(false);
				}
				ResetErrorsInEEP();
			}
			//update eeprom charge
			SaveChargeAndStateToEEP_Async();		
		}
		break;
		case CMD_BEACON:
		if (Com.Count == HEADER_LEN + 4 + CRC_LEN &&
		    (workData.AppState == APP_WORK || workData.AppState == APP_DELAY))
		{
			const bool delayed = workData.AppState == APP_DELAY;
			if (delayed && !Ram.beginAuthorizedEmpty()) {
				workData.AppState = APP_IDLE;
				StandBy(true);
				break;
			}
			Clock.resetTik();
			workData.time =  *(int32_t*)(&Com.buf[DATA_POS]);
			// ведущий модуль уже заработал если данный модуль еще спит то нужно также переходить в работу
		}
		break;
		case CMD_TURBO:
			Turbo.Set(Com.buf[DATA_POS]);			
		break;
		case CMD_BOOT:
		if (*(uint32_t*)(&Com.buf[DATA_POS]) == 0x12345678)
		{
			cli();			
            eep.Save(0, (uint8_t*)"\0",1);
			ccp_write_io((void *)&RSTCTRL.SWRR, 1);
		}
		break;
        #ifdef USE_RTC
        case CMD_READ_LOG:
        {
			uint16_t from = *(uint16_t*)(&Com.buf[DATA_POS]);
			uint8_t* dptr = &Com.buf[DATA_POS];
    		memcpy(dptr, (const void*) (0x9000 + from), 512);
            Com.CRCSend(512+HEADER_LEN);
        }
        break;
        #endif    
		case CMD_ERAM:
            #ifdef USE_RTC
            logger.write_ReadRAMTime(workData.rtc);
            #endif
            if (Indicator.User) Indicator.Not();
			Ram.readAndSendUart(&Com.buf[DATA_POS]);
		break;
		case CMD_ERAM_WRITE:
			Com.buf[DATA_POS] = Ram.write(&Com.buf[DATA_POS+1], Com.buf[DATA_POS]);
			Com.CRCSend(HEADER_LEN+1);
		break;
		case CMD_ERAM_SET_BASE:
			Ram.SetWritePage(&Com.buf[DATA_POS]);
			Com.CRCSend(HEADER_LEN);
		break;

		case CMD_READ_EE:
		{
			uint8_t n = Com.buf[DATA_POS+2];
			uint16_t from = *(uint16_t*)(&Com.buf[DATA_POS]);
			uint8_t* dptr = &Com.buf[DATA_POS];
			
			if (from == 0) // newbat flash 0x8000
			{
				memcpy(dptr, (const void*) 0x8000, n);
				Com.CRCSend(n+HEADER_LEN);
			}
			else if (from == 8)// vat_vol 
			{
				eep.Read(EEP_OFFSET_VOLUME, dptr, n);
				Com.CRCSend(n+HEADER_LEN);
			}
			else if (from == 16)// eep_errors_t
			{
				eep.Read(EEP_OFFSET_ERR, dptr, n);
				Com.CRCSend(n+HEADER_LEN);
			}
			else if (from == 512) // eep_save_state_t + charge_t
			{
				eep.Read(EEP_OFFSET_KADR_CHARGE, dptr, n);
				Com.CRCSend(n+HEADER_LEN);
			}
			else if (from == 1024) // daclevel (*(eep_nnk_dac_t*)0x8200) 
			{
				memcpy(dptr, (const void*) 0x8200, n);
				Com.CRCSend(n+HEADER_LEN);
			}
			else if (from == 2048) //ais328
			{
                ais328test_t* t = (ais328test_t*) dptr;
                t->WHOAMI = ais328.read_reg(ais328.WHO_AM_I);
                t->REG1 = ais328.read_reg(ais328.CTRL_REG1);
                t->REG2 = ais328.read_reg(ais328.CTRL_REG2);
                t->REG3 = ais328.read_reg(ais328.CTRL_REG3);
                t->REG4 = ais328.read_reg(ais328.CTRL_REG4);
                t->REG5 = ais328.read_reg(ais328.CTRL_REG5);
                t->STAT = ais328.read_reg(ais328.STAT_REG);
				Com.CRCSend(n+HEADER_LEN);
			}
		}
		break;

		case CMD_WRITE_EE:
		{
			uint16_t from = *(uint16_t*)(&Com.buf[DATA_POS]);
			uint8_t n = Com.Count-(HEADER_LEN+2+CRC_LEN);
			uint8_t* dptr = &Com.buf[DATA_POS+2];
			
			if (from == 0) // newbat flash 0x8000
			{
				eep_new_bat_t* b = (eep_new_bat_t*) dptr;
				if (b->ResetFlag == 1)
				{
				//	ltc2942.ResetCharge();
					float data = 0;					
					eep.SaveBytes(EEP_OFFSET_KADR_CHARGE + sizeof(save_state_t)
					 + offsetof(charge_t,AccCharge) ,&data, sizeof(float));					
					b->ResetFlag = 0;
					FLASH_write_flash_n(0, dptr, n+2);					
				}
			}
			else if (from == 8) // vat_vol 
			{
				eep.SaveBytes(EEP_OFFSET_VOLUME, dptr, n);
			}
			else if (from == 512) // charge_t
			{
				eep.SaveBytes(EEP_OFFSET_KADR_CHARGE, dptr, n);
			}
			else if (from == 1024) // daclevel (*(eep_nnk_dac_t*)0x8200) 
			{
				FLASH_write_flash_n(0x200, dptr, n);
			}
			Com.CRCSend(HEADER_LEN);
			
			UpdateFromEEP();
		}
		break;
		
		case CMD_WORK:
		{
			uint8_t saveLen = Com.buf[DATA_POS];
			TestModeTimer = 5;
			if (saveLen > NO_POWER_LEN)
			{
				if (!Powered())
				{
					WakeUp();
				}
				//if (workData.AppState != APP_WORK)
				//{
				//UpdateWorkData();
				//}
				workData.AppState |= 0x80;
				Com.CRCSend(&workData, saveLen);
				workData.AppState &= ~0x80;
			}
			else
			{
				if (Powered() && (workData.AppState != APP_WORK))
				{
					StandBy(false);
				}
				Com.CRCSend(&workData, saveLen);
			}			
		}
		break;
		case CMD_INFO:
		Ram.sendMetadata(cmetaAll);
		break;
		//case CMD_ERR:
		//uint8_t NeedClearErr = Com.buf[DATA_POS];
		//Com.buf[DATA_POS] = Error_Code;
		//if (Error_Code) Com.CRCSend(HEADER_LEN+1 + Error_Handler(&Com.buf[DATA_POS+1]));
		//else Com.CRCSend(HEADER_LEN+1);
		//if (NeedClearErr == 0xA5) Error_Code = 0;
		//break;
		
	}
    if ((workData.AppState == APP_DELAY) || (workData.AppState == APP_WORK))
    {
        wdt_enable(WDTO_N);
    }        
}

int main(void)
{
#ifdef FAST_SINGLE_SAMPLES
    ais328.norm_mode(FS2G,ODR1000HZ);
#else
    ais328.norm_mode(FS2G,ODR100HZ);
#endif
	
// новый подход
//	StandBy(true); ИТАК ПОУМОЛЧАНИЮ
	if (eep_kadr_charge.kadr.AppState != APP_IDLE) // жопа	
	{		
		int32_t lastKadr = eep_kadr_charge.kadr.kadr;
		
		if (eep_kadr_charge.kadr.AppState == APP_DELAY)
		{
			workData.AppState = APP_DELAY;
			StandBy(false);
		}
		else if(eep_kadr_charge.kadr.AppState == APP_WORK)
		{
			uint32_t recovered;
			if (Ram.Restore(sizeof(RamData_t), &recovered))
			{
				lastKadr = int32_t(recovered);
				workData.AppState = APP_WORK;
				StandBy(false);
			}
			else
			{
				workData.AppState = APP_IDLE;
				StandBy(true);
			}
		}
		else
		{
			 // жопа полная				
		}
		workData.time = lastKadr;
        #ifdef USE_RTC
        workData.rtc = eep_kadr_charge.kadr.rtc + lastKadr-eep_kadr_charge.kadr.kadr;
        #endif			
		
		SaveResetInEEP(&lastKadr);		
		ResetFunction = 77;		
	}
	else StandBy(true);	
	
	LastKadrEEPChargeUpdate = workData.time;
			
	Com.setRS485mode();
	Com.setBaud(DEF_SPEED);
	Com.intMode();
	Com.enableRxD();	
	
	ltc2942c::AllData.twi.CallbackRegister(ltc2942c::I2CErr);
	
    if ((workData.AppState == APP_DELAY) || (workData.AppState == APP_WORK))
    {
        wdt_enable(WDTO_N);
    }    
	sei();
	
	UpdateFromEEP();

	// включаем питание
	if (workData.AppState == APP_WORK) WakeUp();
		
    while (1) 
    {
	    ///           70ms ticks
	    ///           2s ticks
    	/// GPR.GPR0: uarts data ready
	    /// если нет данных GPR.GPR0 == 0 то спать
	    if (GPR.GPR0 == 0)
	    {
		    /// GPR.GPR1 - uarts lock если какой-то порт занят, то спать в режиме IDLE
		    if (GPR.GPR1) SLPCTRL.CTRLA = SLPCTRL_SMODE_IDLE_gc | 1;
		    else SLPCTRL.CTRLA = SLPCTRL_SMODE_STDBY_gc | 1;		    
		    // спать
			ResetFunction = 1;
		    sleep_cpu();
			ResetFunction = 0;
	    }
		
		wdt_reset();
		
		ResetFunction = 55;
        ltc2942c::TWIHandler();
		ResetFunction = 0;
		
		if (!eep.Busy() && Clock.IsQzErr())
		{
			SaveQzErrInEEP();
		}
		///           70ms ticks
		if ( Clock.checkReadyTik()) 
		{
			eep.Handler();			
			
			Indicator.Handler64(workData.AppState); 				
			
            ltc2942c::DelayHandler();

#ifndef FAST_SINGLE_SAMPLES			
			if (Powered())
			{
				ResetFunction = 2;
                
				ais328.sample();
				ResetFunction = 0;
			}			
#endif
		};
		///           2s ticks
		if (Clock.checkReady2Sec())
		{
			ResetFunction = 10;
			
			if (TestModeTimer > 0) 			
			{				
				if(--TestModeTimer == 0) 
				{
					if (workData.AppState != APP_WORK) 
					// off power sensors
					{
						StandBy(workData.AppState == APP_IDLE);
					}
				}
			}
			else Com.errRS485DirReset();
			
            Turbo.Handler2sec();

			workData.time++;
            #ifdef USE_RTC
            workData.rtc ++;
            #endif			
			
			ResetFunction = 3;
            ltc2942c::Get(&workData.charge, &eep_batt_volum.volum);
			ResetFunction = 30;
			
			if (Powered()) 
			{
				UpdateWorkData();
			}
			ResetFunction = 31;
			//Indicator.On();
			if ((workData.time - LastKadrEEPChargeUpdate >= EEP_UPDATE_KADRS) && (workData.AppState != APP_IDLE)) SaveChargeAndStateToEEP_Async();			
			//Indicator.Off	();
			ResetFunction = 32;
									
			switch (workData.AppState & 0b00111111)
			{
				case APP_IDLE:

				break;					
				
				case APP_SET_TIME:
				
				    StandBy(false);	
					
					if (Ram.prepareClear()) workData.AppState = APP_CLEAR_RAM;
					else
					{
						workData.AppState = APP_IDLE;
						StandBy(true);
					}
				break;
					
				case APP_CLEAR_RAM:					
					if (Ram.checkReadReady()) 
					{
						workData.AppState = APP_DELAY;
						 SaveChargeAndStateToEEP_Async();					
						wdt_enable(WDTO_N);
					}
				break;
				case APP_DELAY:					
					if (workData.time >= 0)
					{						
						if (!Ram.beginAuthorizedEmpty())
						{
							workData.AppState = APP_IDLE;
							StandBy(true);
							break;
						}
						workData.AppState = APP_WORK;	
                        #ifdef USE_RTC
                        logger.write_StartWorkTime(workData.rtc);
                        #endif
			ResetFunction = 33;
						SaveChargeAndStateToEEP_Async();					
			ResetFunction = 34;
												
						WakeUp();
			ResetFunction = 35;
			ResetFunction = 36;
						nnk.ClearCounts();
			ResetFunction = 37;
					} 					
				break;					
				case APP_WORK:
				    ResetFunction = 4;												
				    if (!Ram.writeRecord(reinterpret_cast<uint8_t*>(&workData.time), sizeof(RamData_t)))
				    {
					workData.AppState = APP_IDLE;
					StandBy(true);
				    }
					ResetFunction = 40;
				break;
			}
		} // ~if (SysTick.Is2SecTick())
		if (Com.checkReadyRxD())
		{
			uint8_t tmp = Com.buf[0] & 0xF0;
			if ((Com.Count > 2) && ((tmp == ADDRESS) || (tmp == 0xF0)) && (crc16(Com.buf, Com.Count) == 0))
			{
                Turbo.RestartTimer();
				
				ResetFunction = 5;												
				RunCmd();
				ResetFunction = 50;
			}
		} // ~Com.checkReadyRxD()
		
    }
}

