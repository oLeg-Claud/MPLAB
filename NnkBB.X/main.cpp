/*
 *NNK_BB.cpp
 *
 * Created: 09.09.2019 9:15:34
 * Author : Oleg
   -T c:\AVR\avr5.x -ATMega644
   Timer0 -uart
   Timer1 -GK
   Timer2 - Sys
 */ 
#if USE_UART_SPEED == 9600
  #define COM_BAUD_DEF Com.baud_9600
#else
  #define COM_BAUD_DEF Com.baud_125000
#endif
#include <avr/io.h>
#include <avr/wdt.h>
#include <avr/eeprom.h>

#include <string.h>

// user lib
#include <tools.h> 
#include <Data.h> // данные дл€ метаданных
#include <MetaData.h> // дл€ создани€ секции линкера "meta_data" после векторов прерываний   
					  // -T c:\AVR\avr5.x - misc опци€ линкера ƒќЅј¬»“№!!! -mega644 
//#include <AT45DB321s.h> // ram
#include <MX25L256s.h>

#include <AIS328s.h>	// accel

#include <uarts.hpp>
#include <crc.h>
#include <err.h>
// SystemTimer
#include <timer2sys.h>
#include <nnkbb.h>
#include <selfpower.h>

#include <util/delay.h>

using namespace nnkbb;

typedef  struct
{
	uint8_t Bad;
	uint16_t Cnt;
	uint8_t MCUSR_Save;
	uint16_t Resetcnt;
} Err_t __attribute__((aligned));

static EepData_t EEMEM eeprom;
static Err_t Err NO_INIT;
static WorkData_t WorkData NO_INIT;
static uint8_t TestModeTimer, TurboTimer;
static uint8_t saveTestLen;

#define Com Serial0
	
static uint8_t Error_handler(uint8_t*m)
{
	memcpy(m, &Err, sizeof(Err_t));
	return sizeof(Err_t);
}

static void UpdateWorkData(uint8_t len)
{
	ais328.get_data(&WorkData.accel);
	if (len > 0) memcpy(&WorkData.nnk, &ComNNK.buf[0], sizeof(nnk_t));
	else 
	{
		memset(&WorkData.nnk, 0, sizeof(nnk_t));		
 		Err.Cnt++;
 		Err.Bad = 1;
 		Error_Register(2, &Error_handler);
	}
}
	
static void TestWorkEvent(int8_t len)
{
	if (WorkData.AppState != APP_WORK) UpdateWorkData(len);
 	WorkData.AppState |= 0x80;
 	if (Error_Code) WorkData.AppState |= 0x40;
	memcpy(&Com.buf[HEADER_LEN], &WorkData, saveTestLen);
	WorkData.AppState &= 0x3F;
	Com.CRCSend(saveTestLen+HEADER_LEN);
}

static void WorkEvent(int8_t len)
{
	// uint8_t* d =reinterpret_cast<uint8_t*>(&WorkData.time);
	UpdateWorkData(len);
	Ram.Write((uint8_t*) &WorkData.time, sizeof(RamData_t));
}

 static void SendnnkDAC(void)
 {
	union
	{ 
		uint16_t tmp = eeprom_read_word((uint16_t *) &eeprom.eepnnk.DAC1);
		eep_nnk_t eep;
	};
 	nnk.initDAC(eep.DAC1, eep.DAC2);
 }

static bool RunCmd(void)
{	
	switch (Com.buf[CMD_POS])
	{
		case CMD_TIME_SYNC:
		if (Com.Count == HEADER_LEN + 4 + CRC_LEN)
		{
			int32_t* wait_time = (int32_t*) &Com.buf[DATA_POS];
			//setup sleep timer, stop all peripheral work, goto idle mode
			if (*wait_time == 0)
			{
				WorkData.AppState = APP_IDLE;
				selfpower.Off();
				//SetModeALL();
				//Incl.DeInit();
			}
			else
			{
				WorkData.time = *wait_time;
				SysTick.Reset_2sec();
				if (WorkData.AppState > APP_DELAY)
				{
					WorkData.AppState = APP_SET_TIME;
					//Incl.DeInit();
				}
			}
		}
		break;
		case CMD_BEACON:
		if (Com.Count == HEADER_LEN + 4 + CRC_LEN)
		{
			SysTick.Sync_2sec();
			WorkData.time = *Pint32(&Com.buf[DATA_POS]);
			// ведущий модуль уже заработал если данный модуль еще спит то нужно также переходить в работу
			if (WorkData.AppState != APP_WORK)
			{
				WorkData.AppState = APP_WORK;
				//TODO: power ON;
				Ram.ResetPageBase();
			}
		}
		break;
		case CMD_TURBO:
		Com.baud_500000();
		TurboTimer = 4;
		break;
		case CMD_BOOT:
		if (*Puint32(&Com.buf[DATA_POS]) == 0x12345678) asm volatile ("jmp 0xFC00");
		break;
		case CMD_ERAM:
		Com.RamRead(&Com.buf[DATA_POS]);
		break;
		case CMD_ERAM_WRITE:
		Com.buf[DATA_POS] = Ram.Write(&Com.buf[DATA_POS+1], Com.buf[DATA_POS]);
		Com.CRCSend(HEADER_LEN+1);
		return false;
		case CMD_ERAM_SET_BASE:
		Ram.SetWritePage(&Com.buf[DATA_POS]);
		Com.CRCSend(HEADER_LEN);
		return false;

 	    case CMD_READ_EE: 	    
 	    uint8_t n; 	    
 	    n = Com.buf[DATA_POS+2];
 	    eeprom_read_block(&Com.buf[DATA_POS], (void*) P2uint16(&Com.buf[DATA_POS]), n); 	    
 	    Com.CRCSend(n+HEADER_LEN);
		return false;

 	    case CMD_WRITE_EE:
	 	    eeprom_write_block(&Com.buf[DATA_POS+2], (void*) P2uint16(&Com.buf[DATA_POS]), Com.Count-(HEADER_LEN+2+CRC_LEN));	 	    
	 	    Com.CRCSend(HEADER_LEN);
	 	    SendnnkDAC();
		return false;
		
		case CMD_WORK:
		saveTestLen = Com.buf[DATA_POS];
		if (saveTestLen > (sizeof(uint32_t)+sizeof(uint8_t)))
		{
			if (nnk.Cmd(&TestWorkEvent)) TestModeTimer = 5;
			else return true;
		}
		else 
		{
			WorkData.AppState &= ~0x80;
			Com.CRCSend(&WorkData, saveTestLen);
		}
		return false;
		case CMD_INFO:
		Com.CRCSend(ReadMetaData(&Com.buf[DATA_POS], Com.buf[DATA_POS], (Com.Count == +1+2+2)? *Puint16(&Com.buf[DATA_POS+1]): 0)+HEADER_LEN);
		return false;
		case CMD_ERR:
		uint8_t NeedClearErr = Com.buf[DATA_POS];
		Com.buf[DATA_POS] = Error_Code;
		if (Error_Code) Com.CRCSend(HEADER_LEN+1 + Error_Handler(&Com.buf[DATA_POS+1]));
		else Com.CRCSend(HEADER_LEN+1);
		if (NeedClearErr == 0xA5) 
		 {
			 Error_Code = 0;
			 WorkData.AppState &= ~0x40;
		 }
		return false;
		
	}
	return true;
}

int main(void)
{
	Err.MCUSR_Save = MCUSR;
	if (Err.MCUSR_Save == 0) Err.MCUSR_Save |= _BV(WDRF);// обнул€етс€ в старте
	//wdt_disable();
	wdt_reset();
	MCUSR &= ~(1<<WDRF);
	WDTCSR |= (1<<WDCE) | (1<<WDE);
	WDTCSR = 0x00;
	
	// Analog Comparator initialization
	// Analog Comparator: Off
	// Analog Comparator Input Capture by Timer/Counter 1: Off
	ACSR = 0x80;
	ADCSRB = 0x00;
	DIDR1 = 0x00;
	//clock_prescale_set(clock_div_1);
	CLKPR=0x80;
	CLKPR=0x00;

	MCUSR = 0;
	
	set_sleep_mode(SLEEP_MODE_IDLE);
	sleep_enable();
		
	if ((WorkData.AppState > APP_MAX)||\
	(WorkData.AppState == APP_SET_TIME)||\
	(WorkData.AppState == APP_CLEAR_RAM))
	{
		WorkData.AppState = APP_IDLE;
		memset(&Err, 0, sizeof(Err_t));
	}
	if ((WorkData.AppState == APP_DELAY)||(WorkData.AppState == APP_WORK))
	{
		Err.Resetcnt++;
		Error_Register(1, &Error_handler);
	}
	
	PORTD |= _BV(PORTD1) | _BV(PORTD3);
	ComNNK.baud_500000();
	COM_BAUD_DEF();


	sei();
	
	ais328.norm_mode_2g_50hz();
	
	
	_delay_ms(10);
	
	SendnnkDAC();
	
    while (1) 
    {
		ToSleep(_BV(PRTWI)| _BV(PRADC));
		do{
			if (SysTick.IsSysTick()) 
			{
				if ((WorkData.AppState == APP_WORK) || (TestModeTimer > 0))
				{
					ais328.sample();
				}
			};
			if (SysTick.Is2SecTick())
			{
				if (TestModeTimer > 0) {if(--TestModeTimer == 0) nnk.DeInit();};
				if (TurboTimer > 0) {if(--TurboTimer == 0) COM_BAUD_DEF();};
				WorkData.time++;				
				switch (WorkData.AppState)
				{
					case APP_IDLE:					
					break;					
					case APP_SET_TIME:
						selfpower.On();
						if (Ram.Clear()) WorkData.AppState = APP_CLEAR_RAM;					
						//Ram.Clear();
						//WorkData.AppState = APP_CLEAR_RAM;
					break;
					case APP_CLEAR_RAM:
					if (Ram.ClearHandler()) {
				//	if (Ram.Clear()) {
						WorkData.AppState = APP_DELAY;
						selfpower.On();
					}
					break;
					case APP_DELAY:
					if (WorkData.time == 0)
					{
						WorkData.AppState = APP_WORK;
						Ram.ResetPageBase();
						SendnnkDAC();
					}
					break;
					case APP_WORK:					
						nnk.Cmd(&WorkEvent);
					break;
				}
			} // ~if (SysTick.Is2SecTick())
			if (Com.Pool())
			{				
				if (TurboTimer > 0) TurboTimer = 4;
#ifdef BT2
				if ((Com.Count > 3) && ((Com.buf[0] == ADDRESS_PROCESSOR) || (Com.buf[0] == 0xFF)) && (crc16(Com.buf, Com.Count) == 0))
#else			
				uint8_t tmp = Com.buf[0] & 0xF0;
				if ((Com.Count > 2) && ((tmp == ADDRESS) || (tmp == 0xF0)) && (crc16(Com.buf, Com.Count) == 0))
#endif				
				{
					if (RunCmd()) Com.set_rx();	
				}
				else Com.set_rx();//*/
			} // ~Com.Pool())
			nnk.Handler();		
			//-- not mx Ram.ClearHandler();				
		}
		while (GPIOR0);		
    }
}

