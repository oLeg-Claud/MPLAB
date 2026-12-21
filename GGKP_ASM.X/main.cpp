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


#include <stddef.h>
#include <avr/io.h>
#include <avr/sleep.h>
#include <avr/wdt.h>
#include <avr/interrupt.h>
#include <ccp.h>
#include <tools.h>
#include <getarg.h>
//#include <Indicator.hpp>
#include <usarts.hpp>
#include <protokol.h>
//#include <crc.h>
#include <clock.hpp>
#include <Data.h> // данные для метаданных
#include <MetaData.h> // для создания секции линкера "meta_data" после векторов прерываний

#include <flash_n.hpp>
#include <pinout.hpp>
#include <exint.hpp>

#include "asm330.hpp"
#include "GGTiny1616.hpp"
#include <eep_ix.hpp>



using namespace ggkp128;

typedef struct __attribute__((packed))
{
	int16_t X;
	int16_t Y;
	int16_t Z;
} vector_t;


typedef struct  __attribute__((packed))
{
	//- name=мз
	uint16_t mz; 
	//- name=бз
	uint16_t bz; 
} sector_t;

typedef struct  __attribute__((packed))
{
	//- name= сектор
	sector_t s[16]; 
} sectors_t;

//- name = ГГКП
//- metr = GGKP128S
typedef struct  __attribute__((packed))
{
	//- name=мз
	uint16_t mz; 
	//- name=бз
	uint16_t bz; 
	//- name=секторы
    sectors_t ss;
    int16_t RPM;
	//- name=акселерометр
    vector_t acc;
	//- name=гироскоп
    vector_t hyro;
    int16_t dVU;
    int16_t dZU;
    int16_t dTST;
} ggkp_data_t;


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
}
 

#define Com serial4
#define	DEF_SPEED 500
#define EEP_OFFSET 8
#define WDTO_N WDTO_250MS

EEPROM_T(eep);
INST_CLOCK;

static GGTiny1616_t ggkp;
static uint8_t last_sector, current_sector;
static ggkp_data_t data;
static asm330_t<ASM330> asm330;
static exint_t<ASM_INT1> int1;
static exint_t<ASM_INT2> int2;

static void EchoEvent(buf_len_t size)
{
    if (size > 0)
    {
        memcpy(Com.buf, ggkp.buf(), size); 
        Com.startTxD(size);
    }
}
static void SendSlaveRelay(void)
{
    ggkp.dataReqStd(WAIT_GGTINY1616,Com.Count,&Com.buf[0],&EchoEvent);
}

static void AddSectorEvent(buf_len_t size)
{
    if (size > 0)
    {
        sector_t* s = (sector_t*) ggkp.buf();
        data.ss.s[last_sector].bz += s->bz;
        data.ss.s[last_sector].mz += s->mz;
        data.bz += s->bz;
        data.mz += s->mz;
    }
}
static void NewSector(uint8_t new_sector)
{
    last_sector = current_sector;
    current_sector = new_sector;
    ggkp.dataReq(&AddSectorEvent);
}

static void GetDataEvent(buf_len_t size)
{
    if (size > 0)
    {
        last_sector = current_sector;
        AddSectorEvent(size);
        memcpy(Com.buf, &data, sizeof(ggkp_data_t)); 
        Com.startTxD(sizeof(ggkp_data_t));
        memset(&data,0,sizeof(ggkp_data_t));    
    }
}

ISR(PORTE_PORT_vect)
{
    // Проверяем флаг именно нашего пина и сбрасываем его
    if (int1.fire())
    {
        GPR.GPR2 |= 1;
        GPR.GPR0 |= 0x20;
        
    }
    // Проверяем флаг именно нашего пина и сбрасываем его
    if (int2.fire())
    {
        GPR.GPR2 |= 2;        
        GPR.GPR0 |= 0x20;
    }
}

static void RunCmd(void)
{
	wdt_disable();
    
	switch (Com.buf[CMD_POS])
	{
		case CMD_BOOT:
		if (*(uint32_t*)(&Com.buf[DATA_POS]) == 0x12345612)
		{
			cli();			
            eep.Save(0, (uint8_t*)"\0",1);
			ccp_write_io((void *)&RSTCTRL.SWRR, 1);
		}
        else
        {
            SendSlaveRelay();
        }
		break;
        
        case CMD_BOOT_READ:
        case CMD_BOOT_EXIT:
        case CMD_BOOT_WRITE:
        case 1:
        case 2:
        case 4:
            SendSlaveRelay();
        break;                    
        case 3:
         ggkp.dataReq(&GetDataEvent);   
        break;                    
        case 5:
            ReadMetaData(&Com.buf[0], sizeof(cmetaAll), 0);
            Com.Send(sizeof(cmetaAll));
        break;
                
	}
    wdt_enable(WDTO_N);
}

int main(void)
{
	Com.setBaud(DEF_SPEED);
	Com.intMode();
	Com.enableRxD();	    
    Com.setFullDuplexmode();
    ggkp.on();
    
	
  	sei();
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
		    sleep_cpu();
	    }
		
		wdt_reset();
		
        if (GPR.GPR0 & 0x20)
		{
			GPR.GPR0 &= ~0x20;
            
            if (GPR.GPR2 & 1)
            {
                GPR.GPR2 &= ~1;
            }
            if (GPR.GPR2 & 2)
            {
                GPR.GPR2 &= ~2;
            }			
		}


		///           70ms ticks
		if (ggkp.isReadyRxD()) 
		{
			ggkp.handler70ms();				
		};
        if (Clock.checkReadyTik())
		{
			ggkp.handler70ms();				
		};
		///           2s ticks
		if (Clock.checkReady2Sec())
		{
		} 
		if (Com.checkReadyRxD())
		{
				RunCmd();
		} 
		
    }
}

