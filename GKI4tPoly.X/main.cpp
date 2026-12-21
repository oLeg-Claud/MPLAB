/*
 *
 * Created: 6.6.2025 
 * Author : User
 
   FUSES:
   BOOTSiZE 0x10
   CODSIZE  0x60	 
 * .text=0x1000 - ld
// -T c:\AVR\avrxmega4.x - misc опция линкера ДОБАВИТЬ!!! -AVR128Dx
 */ 


  #define FULL_DUPLEX
//  #define TEST_MATH_TIME
  #define LIN_MODEL
  #define USE_RTC

#include <avr/io.h>
#include <avr/sleep.h>
#include <avr/wdt.h>
#include <avr/interrupt.h>
#include <util/delay.h>
#include <ccp.h>
#include <math.h>
#include <getarg.h>
#include <usarts.hpp>
#include <mx25l256.hpp>
#include <Indicator.hpp>
#include "ADS131.hpp"
#include "ADXL356.hpp"
#include "HMC.hpp"
#include <protokol.h>
#include <crc.h>
#include <flash_n.hpp>
#include <clock.hpp>
#include <gk.hpp>


#ifdef USE_RTC
#include <DataRtc.h> // данные для метаданных
#include <logg.hpp>
#else
#include <Data.h> // данные для метаданных  update build events !!
#endif

#include <MetaData.h> // для создания секции линкера "meta_data" после векторов прерываний
#include <pinout.hpp>

#include <eep_ix.hpp>
#include <twi_im.hpp>
#include <LTC2942_im.hpp>

#include <turbo.hpp>

#include <gki_piecewise_linear_model.h>

using namespace adxl356gk_v2;

typedef  struct
{
	uint8_t InclBad;
	uint16_t InclCnt;
	uint8_t MCUSR_Save;
	uint16_t Resetcnt;
} ErrIncl_t __attribute__((aligned));

typedef struct
{
  float t1;  
  float t2;  
//  float t3;  
//  float t4;  
}t2_t;


#define	DEF_SPEED 125
#define EEP_OFFSET 8
#define EEP_UPDATE_KADRS 900 // 900 //30min
#define DEFAULT_KADR -100000000
#define WDTO_N WDTO_250MS
#ifdef USE_RTC
#define NO_POWER_LEN (sizeof(uint32_t)*2+sizeof(uint8_t))
#else
#define NO_POWER_LEN (sizeof(uint32_t)+sizeof(uint8_t))
#endif


//#define eeprom (*(eep_charge_t*)(0x1400 + EEP_OFFSET)) // from

// реальные они-же виртуальные секции ROM
#define newbat (*(eep_new_bat_t*)0x8000) // from 0
#define daclevel (*(TrrGk_t*)0x8200) // from 1002
#define dataprog (*(eep_t*)0x8400) //1004
//#define linear (*(Linear_t*)0x8600) // from 1006 

// виртуальные секции EEPROM
#define EEP_OFFSET_VOLUME 8 // from 8 len 4
#define EEP_OFFSET_ERR 16 // from 16 len 8
#define EEP_OFFSET_ERR_QZ 16+8 // from 16 len 4
#define EEP_OFFSET_KADR_CHARGE 32 // from 512

// реальные  EEPROM
#define eep_errors (*(eep_errors_t*) (EEPROM_START + EEP_OFFSET_ERR))
#define eep_kadr_charge (*(eep_save_state_and_charge_t*) (EEPROM_START + EEP_OFFSET_KADR_CHARGE))
#define eep_batt_volum (*(eep_batt_volum_t*) (EEPROM_START + EEP_OFFSET_VOLUME))


//static void UpdateDAC(void)
//{
	//Gk.updateDACREF(dataprog.GR1.DAC);
//}

// F_CPU=8000000UL;ADDRESS_PROCESSOR=3;CLOCK=CLKHT,TA0,CLKOUT;DIOD=PF,2,INV;GK=CMP0,AINP1,TA1;USEUSART2=DEF0,255,TB0;USEUSART3=DEF0,200,SPI_MODE;MX25L256=SP1,ALT1,PF,4,UART2;ADS131=UART3,PB,4,PB,3,PB,5;ADXL356=3,-6,4,0;HMC=PA,4,1,5,-2;PWR=PD,4;BATON=PD,7;DEBUG;LTC2942=I2C0,ALT2;
// *********** RTC correction and 2.097152 interval
// err: 0.00  PER=68717  PRESC=1  Corr=36   10DaysErr : -36.76ms
//   PER = 11 = 335us 6247 times 
//   PER = 6247 190ms 11 times

//
//frac: 0.0029  PER=68717  PRESC=1  Corr=36    10DaysErr : -36.76ms		11 * 6247
//frac: 0.0103  PER=68715  PRESC=1  Corr=65    10DaysErr : -129.01ms   	3 * 3 * 3 * 5 * 509
//frac: 0.0029  PER=34363  PRESC=2  Corr=-95    10DaysErr : -71.74ms 	7 * 4909
//frac: 0.0063  PER=34362  PRESC=2  Corr=-66    10DaysErr : -157.41ms   2 * 3 * 3 * 23 * 83
//frac: 0.0031  PER=17181  PRESC=4  Corr=-66    10DaysErr : -157.41ms ..3 * 3 * 23 * 83

#define Com serial2 // TODO: create global define

EEPROM_T(eep);
INSTATCE_LTC2942C(LTC2942);
ADS131_INIT;
INST_CLOCK;


indicator_t<DIOD> Indicator;
static pinout_t<PWR> power;
static pinout_t<PWRGK> power_gk;
static pinout_t<BATON> batOn;
static adxl365_t<ADXL356> adx356;
hmc_t<HMC> hmc;
static ram_t<MX25L256> Ram;
static gk_t<GK> Gk;
static int32_t LastKadrEEPChargeUpdate;
static volatile uint8_t ResetFunction NO_INIT;
static WorkData_t workData={APP_IDLE,DEFAULT_KADR};
static turbo_t<DEF_SPEED> Turbo;
static uint8_t TestModeTimer, WdrADC;
static uint8_t saveLen;
//static uint16_t saveGK;
#ifndef LIN_MODEL
static t2_t LastT;
#endif
//static bool LastKoso;
#ifdef USE_RTC
static logg_t logger;
#endif


INLN void resetPORTs(void){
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
//	Indicator.On();
	for (uint16_t i = 0x4000; i<0x8000; i++) *(uint8_t*) i = 0xAA;	
}
///
/// MODEL 4,1,4

#define SCALE_A 7700 // 7000;
#define SCALE_H 12000 // 14000;
#define SCALE_AMP 1000 

//static void kosoAxis(TrrSensor_t& k, Dat_m_t& vr)
//{
//    Dat_m_t tmp = vr; 
//    vr.Z = tmp.Z + tmp.X*k.Z[0]+tmp.Y*k.Z[2];
//    vr.X = tmp.X + tmp.Y*k.X[5]+tmp.Z*k.X[7];
//    vr.Y = tmp.Y + tmp.X*k.Y[0]+tmp.Z*k.Y[7];
//}

#ifndef LIN_MODEL

static void trrAxisX(float* k, Dat_m_t& nt, float& tr)
{
    tr = nt.X*(k[0]+ k[1]*LastT.t1+ k[2]*LastT.t2) //+ k[3]*LastT.t3 + k[4]*LastT.t4)
       + nt.Y*(k[3]+ k[4]*LastT.t1)    
       + nt.Z*(k[5]+ k[6]*LastT.t1)            
       +       k[7]+k[8]*LastT.t1+k[9]*LastT.t2; //+k[12]*LastT.t3+k[13]*LastT.t4;
//    if (!LastKoso)
//    {
//       tr += nt.Y*(k[5]+ k[6]*LastT.t1)    
//       + nt.Z*(k[7]+ k[8]*LastT.t1);            
//    }
}
static void trrAxisY(float* k, Dat_m_t& nt, float& tr)
{
    tr = nt.X*(k[0]+ k[1]*LastT.t1)
       + nt.Y*(k[2]+ k[3]*LastT.t1+ k[4]*LastT.t2) //+ k[5]*LastT.t3+ k[6]*LastT.t4)           
       + nt.Z*(k[5]+ k[6]*LastT.t1)
       + k[7]+k[8]*LastT.t1+k[9]*LastT.t2;  //+k[12]*LastT.t3+k[13]*LastT.t4;
//    if (!LastKoso)
//    {
//       tr += 
//       + nt.Z*(k[7]+ k[8]*LastT.t1);            
//    }
}
static void trrAxisZ(float* k, Dat_m_t& nt, float& tr)
{
    tr = nt.X*(k[0]+ k[1]*LastT.t1)
       + nt.Y*(k[2]+ k[3]*LastT.t1)
       + nt.Z*(k[4]+ k[5]*LastT.t1+k[6]*LastT.t2) //+k[7]*LastT.t3 + k[8]*LastT.t4)    
       + k[7]+k[8]*LastT.t1+k[9]*LastT.t2; // +k[12]*LastT.t3+k[13]*LastT.t4;
//    if (!LastKoso)
//    {
//       tr +=  nt.X*(k[0]+ k[1]*LastT.t1)
//       + nt.Y*(k[2]+ k[3]*LastT.t1);            
//    }
}
#endif

float RadToDeg(float rad)
{
	float res = rad * (180/M_PI);	
	if (res < 0) return 360+res;
	else return res;
}

static float hypot3D(Dat_m_t& d)
{
	//return sqrt(square(d.X)+square(d.Y)+square(d.Z)); 
	if ((d.X == 0)&&(d.Y==0)&&(d.Z == 0)) return 0;
	float x = fabs(d.X);
	float y = fabs(d.Y);
	float z = fabs(d.Z);
		if (x>y)
		{
			if(x > z)
			// X max
			{
				return x*sqrt(1 + square(z/x)+square(y/x));
			}
		}
		else if (y > z)
		// max y
		{
				return y*sqrt(1 + square(z/y)+square(x/y));//(z+x)/y)
		}
		// max z
		return z*sqrt(1 + square(x/z)+square(y/z));//(x+y)/z)
}

#define  AX workData.dat.accel_m.X
#define  AY workData.dat.accel_m.Y
#define  AZ workData.dat.accel_m.Z
#define  ACC workData.dat.accel_m

#define  MX workData.dat.magnit_m.X
#define  MY workData.dat.magnit_m.Y
#define  MZ workData.dat.magnit_m.Z
#define  MAG workData.dat.magnit_m

#define  OTK workData.dat.Gtf
#define  ZU workData.dat.Zenit
#define  AZI workData.dat.Azimut
#define MOTK workData.dat.Mtf
#define GTOT workData.dat.Gtot
#define MTOT workData.dat.Mtot
#define MNAK workData.dat.Mn
#define TMAX dataprog.Inclin.Poly.TMax
#define TMIN dataprog.Inclin.Poly.TMin
#define MAGTX dataprog.Inclin.Poly.magnit
#define ACCTX dataprog.Inclin.Poly.accel
#define KNT dataprog.toNanoTesla.Kmul
//#define TRRT  dataprogT

static void UpdateWorkDataACC(void)
{
    #ifdef TEST_MATH_TIME
    Indicator.On();
    #endif
    
	adx356.ResetSumm((adx356_adc_t *) &workData.dat.T);
	hmc.ResetSumm(&workData.dat.magnit.X);
	    
#ifdef LIN_MODEL
    GkiPiecewiseLinearCorrector c;
    ACC =  c.correct_acc(workData.dat.T,workData.dat.accel);
#else
//    LastT.t1 = (workData.dat.T-25)/100; 
    LastT.t1 = 2 * (workData.dat.T - TMIN) / (TMAX - TMIN) - 1;
    LastT.t2 = 2 * LastT.t1 * LastT.t1 - 1;
//    LastT.t2 = LastT.t1*LastT.t1; 
//    LastT.t3 = LastT.t2*LastT.t1; 
//    LastT.t4 = LastT.t3*LastT.t1; 
        
	Dat_m_t nt;
	nt = workData.dat.accel;
	nt.X = nt.X/SCALE_A;
	nt.Y = nt.Y/SCALE_A;
	nt.Z = nt.Z/SCALE_A;
    
    //LastKoso = ACCTX.Y[0] == 0;
    
	trrAxisX(ACCTX.X,  nt, AX);
	trrAxisY(ACCTX.Y,  nt, AY);
	trrAxisZ(ACCTX.Z,  nt, AZ);
#endif
    //if (LastKoso) kosoAxis(ACCTX, ACC);
    
    #ifdef TEST_MATH_TIME
    Indicator.Off();
    #endif
}
	
static void UpdateWorkDataMAG(void)
{
    #ifdef TEST_MATH_TIME
    Indicator.On();
    #endif
#ifdef LIN_MODEL
    GkiPiecewiseLinearCorrector c;
    MAG =  c.correct_mag(workData.dat.T,workData.dat.magnit);
#else
	Dat_m_t nt;
	nt = workData.dat.magnit;
	nt.X = nt.X/SCALE_H;
	nt.Y = nt.Y/SCALE_H;
	nt.Z = nt.Z/SCALE_H;
	trrAxisX(MAGTX.X, nt, MX);
	trrAxisY(MAGTX.Y, nt, MY);
	trrAxisZ(MAGTX.Z, nt, MZ);

    //if (LastKoso) kosoAxis(MAGTX, MAG);
	
#endif    
	GTOT =hypot3D(ACC)*10*SCALE_AMP;
	MTOT =hypot3D(MAG)*10*SCALE_AMP;

    #ifdef TEST_MATH_TIME
    Indicator.Off();
    #endif    
}
static void UpdateWorkDataANG(void)
{		
    float o = atan2(AY, -AX);
    float z = atan2(hypot(AX, AY), AZ);

    float mo = atan2(MY, -MX);
	 
    float os = sin(o);
    float oc = cos(o);
    float zs = sin(z);
    float zc = cos(z);

	float Hx = (MX*oc - MY*os)*zc + MZ*zs;
	float Hy =  MX*os + MY*oc;
	float Hz =-(MX*oc - MY*os)*zs + MZ*zc;

    float a = -atan2(Hy, Hx);
    float b = atan2(hypot(Hx, Hy), Hz);

	workData.dat.magnit_m.X *= KNT;
	workData.dat.magnit_m.Y *= KNT;
	workData.dat.magnit_m.Z *= KNT;
	workData.dat.accel_m.X *= SCALE_AMP;
	workData.dat.accel_m.Y *= SCALE_AMP;
	workData.dat.accel_m.Z *= SCALE_AMP;
	
	OTK = RadToDeg(o);
	ZU  = RadToDeg(z);
	AZI = RadToDeg(a);
	MOTK = RadToDeg(mo);
	MNAK = RadToDeg(b);
	//float temp = workData.dat.T - 21422;
	//workData.dat.T_m = temp/7864;
	workData.gk.gk = Gk.get();
	workData.dat.gk_m = workData.gk.gk * daclevel.kGK;
}
// СОБЫТИЕ: постановка на задержку пользователем
static void ResetErrorsInEEP(void)
{
	eep_errors_t e = {0,0,0,DEFAULT_KADR,DEFAULT_KADR};
	eep.Save(EEP_OFFSET_ERR, &e, sizeof(eep_errors_t));
	//FLASH_write_eeprom_block((eeprom_adr_t) EEP_OFFSET_ERR, (uint8_t*) &e, sizeof(eep_errors_t));
	//while(FLASH_is_eeprom_ready());
}
// СОБЫТИЕ: ошибка кварца
static void SaveQzErrInEEP(void)
{
	eep.Save(EEP_OFFSET_ERR_QZ, &workData.time, 4);
	//FLASH_write_eeprom_block((eeprom_adr_t) EEP_OFFSET_ERR_QZ, (uint8_t*) &workData.time, 4);
	//while(FLASH_is_eeprom_ready());
}
// СОБЫТИЕ: аномальный ресет
static void SaveResetInEEP(int32_t* restored_kadr)
{
	reset_t r;
	r.ResetCount = eep_errors.reset.ResetCount+1;
	r.ResetFunction = ResetFunction;
	r.kadr_Reset = *restored_kadr;
	r.ResetRegister = RSTCTRL.RSTFR;
    eep.Save(EEP_OFFSET_ERR, &r, sizeof(r));
	//FLASH_write_eeprom_block((eeprom_adr_t) EEP_OFFSET_ERR , (uint8_t*) &r, sizeof(r));
	//while(FLASH_is_eeprom_ready()); // пусть будет
}
static void SaveChargeAndStateToEEP_Async(void)
{
	eep_save_state_and_charge_t e;
	e.kadr = *(save_state_t*) &workData;
	e.charge = workData.charge;
	LastKadrEEPChargeUpdate = workData.time;
	eep.Save_Async(EEP_OFFSET_KADR_CHARGE, &e, sizeof(eep_save_state_and_charge_t));
}
static void UpdateFromEEP(void)
{
	Gk.updateDACREF(daclevel.DAC);
	ltc2942c::Set(&eep_kadr_charge.charge.AccCharge);
}

// вызывается после ads131.WakeUp();
static void AddSyncFrameSetupADC(void)
{	
	union rwreg_u rw;
	rw.wr.preambula = PRE_WREG;
	rw.wr.adr = 3;
	rw.wr.cnt = 4;
	Uart.buf[0] =rw.bt[1]; //h
	Uart.buf[1] =rw.bt[0]; //l

	union clockreg_u clk;
	clk.clk.ch0_en = 1;
	clk.clk.ch1_en = 1;
	clk.clk.ch2_en = 1;
	clk.clk.ch3_en = 1;
	clk.clk.ch4_en = 1;
	clk.clk.ch5_en = 1;
	clk.clk.ch6_en = 1;
	clk.clk.xtal_dis = 1;
	clk.clk.pwr = 2; // hi power hi resolution
	clk.clk.osr = 7; // max filter setup
	Uart.buf[3] =clk.bt[1]; //h
	Uart.buf[4] =clk.bt[0]; //l

	union gain1reg_u g1={0};
//	g1.gain.pgagain1 = 1;
//	g1.gain.pgagain2 = 1;
//	g1.gain.pgagain3 = 1;
	Uart.buf[6] =g1.bt[1]; //h no gain
	Uart.buf[7] =g1.bt[0]; //l no gain
		
	union gain2reg_u g2={0};
//	g2.gain.pgagain4 = 1;
//	g2.gain.pgagain6 = 1;
//	g2.gain.pgagain5 = 1;
	Uart.buf[9] =g2.bt[1]; //h no gain
	Uart.buf[10] =g2.bt[0]; //l no gain

	union cfgreg_u cfg = {0};
	cfg.cfg.gc_en = 1; // global chop
	cfg.cfg.gc_delay = 0b11; //default delay
	Uart.buf[12] =cfg.bt[1]; //h
	Uart.buf[13] =cfg.bt[0]; //l
	
	ads131.AddSyncFrameUserCmd(1,  0);
}

#define READ_REGS_START 0
#define READ_REGS_CNT 7
static void cbReadADC(uint8_t cmd)
{
	ads131.Transaction(READ_REGS_CNT+1+1);
	
	uint8_t* inptr = &Com.buf[DATA_POS]; 
	uint8_t* dptr = Uart.SpiData();
	for (uint8_t i =0; i< READ_REGS_CNT; i++)
	{
		dptr +=3;
		*inptr++ = dptr[1];
		*inptr++ = dptr[0];
	}
	Com.CRCSend(HEADER_LEN+READ_REGS_CNT*2);
}
static void AddSyncFrameReadRegsADC(void)
{
	union rwreg_u rw;
	rw.wr.preambula = PRE_RREG;
	rw.wr.adr = READ_REGS_START;
	rw.wr.cnt = READ_REGS_CNT;
	Uart.buf[0] =rw.bt[1]; //h
	Uart.buf[1] =rw.bt[0]; //l

	ads131.AddSyncFrameUserCmd(2,  cbReadADC);
}

static void ResetWdrADC(void)
{
	if (!WdrADC)
	{
		ads131.Init();
		AddSyncFrameSetupADC(); //?
	}
	WdrADC = 0;
}

static bool Powered(void)
{
	return power.IsOn();
}

static bool AdcWakeUp;

static void WakeUp(void)
{
	batOn.On();
	power.On();
    power_gk.On();
	if (!ads131.IsOn) 
    {
        ads131.WakeUp();
        AdcWakeUp = true;
    }
}
static void StandBy(bool fullStop)
{
	// выполняется вконце фрейма (по даташиту) 
	// (после разрешения прерываний sei() в обработчике ads131.DataReadyHandler();)
	if (ads131.IsOn) ads131.AddSyncFrameStandBy();	
	power.Off();
    power_gk.Off();
	if(fullStop) batOn.Off();
	else batOn.On();
}

static void RunCmd(void)
{
	switch (Com.buf[CMD_POS])
	{
		case CMD_TIME_SYNC:
		if ((Com.Count == HEADER_LEN + 4 + CRC_LEN)
          ||(Com.Count == HEADER_LEN + 8 + CRC_LEN))
		{
			int32_t* wait_time = (int32_t*) &Com.buf[DATA_POS];
			wdt_disable();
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
			workData.time = *(uint32_t*)(&Com.buf[DATA_POS]);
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
            
			//uint8_t n = Com.buf[DATA_POS+2];
            buf_len_t n = (Com.Count == HEADER_LEN+CRC_LEN+2+1)? Com.buf[DATA_POS+2] : *(uint16_t*)(&Com.buf[DATA_POS+2]);
			uint16_t from = *(uint16_t*)(&Com.buf[DATA_POS]);
			uint8_t* dptr = &Com.buf[DATA_POS];
						
			if (from == 0) 
			{
				memcpy(dptr, (const void*) 0x8000, n);
				Com.CRCSend(n+HEADER_LEN);
			}
			else if (from == 8)// vat_vol
			{
                eep.Read(EEP_OFFSET_VOLUME, dptr, n);
				//FLASH_read_eeprom_block((eeprom_adr_t) EEP_OFFSET_VOLUME, dptr, n);
				Com.CRCSend(n+HEADER_LEN);
			}
			else if (from == 16)// eep_errors_t
			{
                eep.Read(EEP_OFFSET_ERR, dptr, n);
				//FLASH_read_eeprom_block((eeprom_adr_t) EEP_OFFSET_ERR, dptr, n);
				Com.CRCSend(n+HEADER_LEN);
			}
			else if (from == 512) // eep_save_state_t + charge_t
			{
                eep.Read(EEP_OFFSET_KADR_CHARGE, dptr, n);
//				FLASH_read_eeprom_block((eeprom_adr_t) EEP_OFFSET_KADR_CHARGE, dptr, n);
				Com.CRCSend(n+HEADER_LEN);
			}

			else if (from == 1002) //eep_t 
			{
				memcpy(dptr, (const void*) 0x8200, n);
				Com.CRCSend(n+HEADER_LEN);
			}
			else if (from == 1004)
			{
				memcpy(dptr, (const void*) 0x8400, n);
				Com.CRCSend(n+HEADER_LEN);
			}
//			else if (from == 1006)
//			{
//				memcpy(dptr, (const void*) 0x8600, n);
//				Com.CRCSend(n+HEADER_LEN);
//			}
			else if (from == 4000)
			{
				AddSyncFrameReadRegsADC();
			}						
		}
		break;

		case CMD_WRITE_EE:
		{
			uint16_t from = *(uint16_t*)(&Com.buf[DATA_POS]);
			buf_len_t n = Com.Count-(HEADER_LEN+2+CRC_LEN);
			uint8_t* dptr = &Com.buf[DATA_POS+2];
			
			
			wdt_disable();
			
			if (from == 0) // newbat flash 0x8000
			{
				eep_new_bat_t* b = (eep_new_bat_t*) dptr;
				if (b->ResetFlag == 1)
				{
					//	ltc2942.ResetCharge();
					float data = 0;
					eep.SaveBytes(EEP_OFFSET_KADR_CHARGE + sizeof(save_state_t)
					+ offsetof(charge_t,AccCharge) , (uint8_t*) &data, sizeof(float));
					b->ResetFlag = 0;
					FLASH_write_flash_n(0x00, dptr, n+2);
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
			else if (from == 1002) 
			{
				FLASH_write_flash_n(0x200, dptr, n);
			}
			else if (from == 1004) 
			{
				FLASH_write_flash_page(0x400, dptr, n);
			}
//			else if (from == 1006) 
//			{
//                FLASH_write_flash_page(0x600, dptr, n);
////				FLASH_write_flash_n(0x600, dptr, n);
////				FLASH_write_flash_n(0x800, dptr+512, n-512);
//			}
			Com.CRCSend(HEADER_LEN);
			
			UpdateFromEEP();						
		}
		break;
		
		case CMD_WORK:
			saveLen = Com.buf[DATA_POS];
			TestModeTimer = 5;
			if (saveLen > NO_POWER_LEN)
			{
				if (!Powered()) 
				{
					WakeUp();
				}
				workData.AppState |= 0x80;				
				Com.CRCSend(&workData, saveLen);
				workData.AppState &= ~0x80;
			}
			else 
			{
				if (Powered() && (workData.AppState != APP_WORK)) StandBy(false);
				Com.CRCSend(&workData, saveLen);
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
}

int main(void)
{
	// новый подход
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

	LastKadrEEPChargeUpdate = workData.time;
	
    
	Com.setRS485mode();
	#ifdef FULL_DUPLEX
    	Com.setFullDuplexmode();
	#endif	
	Com.setBaud(DEF_SPEED);
	Com.intMode();
	Com.enableRxD();
	
	// Reset, setup Uart, Enable DataReady Interrupt, wait Ready
   	ads131.Init();	   
	// будет команда по DataReady (после разрешения прерываний sei() в обработчике ads131.DataReadyHandler();)
	AddSyncFrameSetupADC();
	
	ltc2942c::AllData.twi.CallbackRegister(ltc2942c::I2CErr);
	
    if ((workData.AppState == APP_DELAY) || (workData.AppState == APP_WORK))
    {
        wdt_enable(WDTO_N);
    }
	sei();	
	
	UpdateFromEEP();
	
	// включаем питание
	if (workData.AppState == APP_WORK) 
	{
		power.On();
	}
	else 
	{
		ads131.AddSyncFrameStandBy();
	} 
    
    #ifdef TEST_MATH_TIME
    Indicator.User = true; 
    #endif

	//Ram.ResetPageBase();
	//for (uint32_t i = 0; i < 131072; i++) Ram.writePage();
    while (1) 
    {	/// GPR.GPR0: uarts data ready
		///           70ms ticks
		///           2s ticks		
		/// если нет данных GPR.GPR0 == 0 то спать
		if (GPR.GPR0 == 0)
		{
			/// GPR.GPR1 - uarts lock если какой-то порт занят, то спать в режиме IDLE
			if (GPR.GPR1) SLPCTRL.CTRLA = SLPCTRL_SMODE_IDLE_gc | 1;
			else SLPCTRL.CTRLA = SLPCTRL_SMODE_STDBY_gc | 1; 
			
		    //PORTD.OUTCLR = 1 << 1;
			// спать
			sleep_cpu();			
			//PORTD.OUTSET = 1 << 1;
		}
		wdt_reset();

		if (ads131.checkDataReady())
		{
			ads131.DataReadyHandler();
            if (AdcWakeUp)
            {
                AdcWakeUp = false;
                AddSyncFrameSetupADC();
            }            
			adx356.SummData(&ads131.data[0]);
			hmc.SummData(&ads131.data[0]);
			WdrADC++;
		}

		ResetFunction = 55;
		ltc2942c::TWIHandler();
		ResetFunction = 0;
		
		if (!eep.Busy() && Clock.IsQzErr())
		{
			SaveQzErrInEEP();
		}
		
		if ( Clock.checkReadyTik()) 
		{				
			Indicator.Handler64(workData.AppState); 				
			ltc2942c::DelayHandler();
			//Incl.handler70ms();
            if ((Clock.Tik() == 2) 
             && ((workData.AppState == APP_WORK) || (TestModeTimer > 0)))
                UpdateWorkDataACC();
            if ((Clock.Tik() == 1) 
             && ((workData.AppState == APP_WORK) || (TestModeTimer > 0)))
                UpdateWorkDataMAG();
        }		
		if (Clock.checkReady2Sec())
		{
            #ifdef TEST_MATH_TIME
            Indicator.On();
            #endif
            
			ResetFunction = 10;

//			saveGK = Gk.get();
			if ((workData.AppState == APP_WORK) || (TestModeTimer > 0)) UpdateWorkDataANG();
			
			if (TestModeTimer > 0) 
			{
				if(--TestModeTimer == 0) 
				{
					if (workData.AppState != APP_WORK) 					
					{
						StandBy(workData.AppState == APP_IDLE);
					}
				}
				else if (Powered() && (workData.AppState != APP_WORK)) ResetWdrADC();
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
			
			ResetFunction = 31;
			if ((workData.time - LastKadrEEPChargeUpdate >= EEP_UPDATE_KADRS) && (workData.AppState != APP_IDLE)) SaveChargeAndStateToEEP_Async();
			ResetFunction = 32;
			
			switch (workData.AppState)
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
				    //	17.3.25 OLD: if (workData.time == 0)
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
						
                        // вариант
                        // ads131.Reset();
                        // AddSyncFrameSetupADC(); //?
                        
                        WakeUp();
  						// После WakeUp() !!!
       					//AddSyncFrameSetupADC(); //?
						//UpdateDAC(); //?
					} 					
				break;					
				case APP_WORK:
				    
					ResetWdrADC();
					
				    ResetFunction = 4;
					if (!Ram.writeRecord((uint8_t*) &workData.time, sizeof(RamData_t)))
					{
						workData.AppState = APP_IDLE;
						StandBy(true);
					}
				    ResetFunction = 40;
				break;
			}
            
            #ifdef TEST_MATH_TIME
            Indicator.Off();
            #endif

		} // ~if (SysTick.Is2SecTick())
		if (Com.checkReadyRxD())
		{
            uint8_t tmp = Com.buf[0] & 0xF0;
			if ((Com.Count > 2) && ((tmp == ADDRESS) || (tmp == 0xF0)) && (CRC(Com.buf, Com.Count) == 0))
			{
                Turbo.RestartTimer();
				RunCmd();
			}
		} // ~Com.Pool())
    }
}

