/*
 *
 * Created: 6.6.2025 
 * Author : User
 
   FUSES:
   BOOTSiZE 0x10
   CODSIZE  0x60	 
 * .text=0x1000 - ld
// -T c:\AVR\avrxmega4.x - misc опци€ линкера ƒќЅј¬»“№!!! -AVR128Dx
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
#include <DataRtc.h> // данные дл€ метаданных
#else
#include <Data.h> // данные дл€ метаданных  update build events !!
#endif

#include <MetaZts.h> // дл€ создани€ секции линкера "meta_data" после векторов прерываний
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
#include "zts.hpp"
#include "phase_zts.hpp"
#undef CMP1
static zts::Phase phase;
static volatile uint32_t baseTicks;
static volatile bool phaseWake;
ISR(TCA0_CMP1_vect) {
    TCA0.SINGLE.INTFLAGS=TCA_SINGLE_CMP1_bm;
    phaseWake=true;
}
#include <util/atomic.h>
static bool bootNvmReady() {
    return !eep.Busy() && !(NVMCTRL.STATUS & (NVMCTRL_EEBUSY_bm|NVMCTRL_FBUSY_bm))
           && NVMCTRL.CTRLA==NVMCTRL_CMD_NONE_gc;
}
static uint8_t bootFlag() { return *(volatile uint8_t*)EEPROM_START; }
static void bootReset() { ccp_write_io((void *)&RSTCTRL.SWRR,1); }
#include "boot_zts.hpp"

// 8 MHz / 1024 = 128 us per count. 256 counts per TCA0 overflow.
static volatile uint32_t elapsedMs;
static volatile uint16_t remainderUs;
INST_NMI
ISR(TCA0_OVF_vect) {
    uint16_t us=remainderUs+768;
    elapsedMs+=32+(us>=1000);
    remainderUs=us>=1000 ? us-1000 : us;
    baseTicks+=256;
    Clock._ovf();
    bootTimerTick();
}
uint32_t ztsMillis() {
    uint32_t ms;
    uint16_t us;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        ms=elapsedMs;
        us=remainderUs;
        uint16_t count=TCA0.SINGLE.CNT;
        if(TCA0.SINGLE.INTFLAGS & TCA_SINGLE_OVF_bm) {
            ms+=32;
            us+=768;
            count=TCA0.SINGLE.CNT;
        }
        us+=count*128U;
    }
    return ms+us/1000U;
}
static uint32_t ticksNow() {
    uint32_t base;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        base=baseTicks;
        uint16_t count=TCA0.SINGLE.CNT;
        if(TCA0.SINGLE.INTFLAGS & TCA_SINGLE_OVF_bm) {
            base+=256;
            count=TCA0.SINGLE.CNT;
        }
        base+=count;
    }
    return base;
}
static void armPhase() {
    // All three steps have the same low byte. Check the high part in main.
    TCA0.SINGLE.CMP1=uint8_t(phase.finish);
    TCA0.SINGLE.INTCTRL|=TCA_SINGLE_CMP1_bm;
}
extern volatile uint32_t ztsFirstByte;
indicator_t<DIOD> Indicator;
static pinout_t<PWR> power;
static pinout_t<PWRGK> power_gk;
static pinout_t<BATON> batOn;
static adxl365_t<ADXL356> adx356;
hmc_t<HMC> hmc;
static flash_t<MX25L256> storage;
static gk_t<GK> Gk;
static WorkData_t workData={APP_IDLE,DEFAULT_KADR};
static turbo_t<DEF_SPEED> Turbo;
static uint8_t TestModeTimer;
static uint16_t WdrADC;
static uint8_t saveLen;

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
	if (res < 0) return fmodf(360+res,360);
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
static float magneticScale() {
    return zts::effectiveKmul(dataprog.toNanoTesla.Kmul);
}
//#define TRRT  dataprogT

static bool modelReady;
static bool checkModel() {
    const float knt=magneticScale();
    const uint8_t n=model_.node_count;
    if(n<2 || n>GKI_PACKED_MAX_NODES || !isfinite(model_.acc_scale) ||
       !isfinite(model_.mag_scale) || !model_.acc_scale || !model_.mag_scale ||
       !isfinite(knt) || knt<=0) return false;
    for(uint8_t i=0;i<n;++i) {
        if(!isfinite(model_.nodes[i]) || (i && model_.nodes[i]<=model_.nodes[i-1])) return false;
    }
    return true;
}
static void UpdateWorkDataACC(void)
{
    #ifdef TEST_MATH_TIME
    Indicator.On();
    #endif
    
	adx356.ResetSumm((adx356_adc_t *) &workData.dat.T);
	hmc.ResetSumm(&workData.dat.magnit.X);
	    
#ifdef LIN_MODEL
    GkiPiecewiseLinearCorrector c;
    modelReady=checkModel() && isfinite(workData.dat.T);
    if(modelReady) ACC=c.correct_acc(workData.dat.T,workData.dat.accel);
    else memset(&ACC,0,sizeof ACC);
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
    if(modelReady) MAG=c.correct_mag(workData.dat.T,workData.dat.magnit);
    else memset(&MAG,0,sizeof MAG);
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
static zts::Gamma gammaWindow={};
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

    const float knt=magneticScale();
    workData.dat.magnit_m.X *= knt;
    workData.dat.magnit_m.Y *= knt;
    workData.dat.magnit_m.Z *= knt;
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
	uint32_t boundary;
    bool overflow;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        workData.gk.gk=Gk.get();
        boundary=ticksNow();
        overflow=(TCA1.SINGLE.INTFLAGS & TCA_SINGLE_OVF_bm)!=0;
        TCA1.SINGLE.INTFLAGS=TCA_SINGLE_OVF_bm;
    }
    gammaWindow.sample(boundary,workData.gk.gk,daclevel.kGK,overflow);
    // Preserve the service/calibration path (0x37).
    workData.dat.gk_m=workData.gk.gk*daclevel.kGK;
}
// —ќЅџ“»≈: постановка на задержку пользователем
static void UpdateFromEEP(void)
{
	Gk.updateDACREF(daclevel.DAC);
}
// вызываетс€ после ads131.WakeUp();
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
	// выполн€етс€ вконце фрейма (по даташиту) 
	// (после разрешени€ прерываний sei() в обработчике ads131.DataReadyHandler();)
	if (ads131.IsOn) ads131.AddSyncFrameStandBy();	
	power.Off();
    power_gk.Off();
	if(fullStop) batOn.Off();
}


static zts::Journal<flash_t<MX25L256> > journal(storage);
static zts::Link linkZts={};
static bool active, clockFault, accReady, magReady, completeWindow;
static uint8_t resetCause;

static void fillHeader(zts::Header& h) {
    h.ms=ztsMillis(); h.reset=resetCause;
    memcpy(h.uid,(const void*)0x1110,sizeof h.uid);
    memcpy(h.build,__DATE__ __TIME__,19);
    h.calCRC=zts::crc32(&dataprog,sizeof dataprog,zts::crc32(&daclevel,sizeof daclevel));
}
#include "battery_zts.hpp"

static void publish() {
    zts::Snapshot x={};
    x.ms=ztsMillis();
    x.number=linkZts.latest.number+1;
    zts::Values& v=x.v;
    v.zenith=ZU; v.azimuth=AZI; v.otk=OTK; v.magOtk=MOTK;
    v.gamma=gammaWindow.value; v.temp=workData.dat.T;
    memcpy(v.g,&ACC,12); memcpy(v.h,&MAG,12);
    v.gmod=hypot3D(ACC); v.hmod=hypot3D(MAG);
    x.valid=gammaWindow.valid && modelReady && isfinite(v.gmod) && isfinite(v.hmod) && v.gmod>0 && v.hmod>0 &&
        isfinite(v.temp) && isfinite(v.gamma) && isfinite(v.zenith) &&
        isfinite(v.azimuth) && isfinite(v.otk) && isfinite(v.magOtk);
    linkZts.previous=linkZts.latest;
    linkZts.latest=x;
    zts::Record d={};
    d.ms=x.ms; d.sample=x.number;
    if(x.valid) d.quality=zts::DataOk;
    if(clockFault) d.quality|=zts::ClockFault;
    if(phase.finishedAdjusted) d.quality|=zts::WindowChanged;
    memcpy(d.accel,&workData.dat.accel,12);
    memcpy(d.mag,&workData.dat.magnit,12);
    d.temp=v.temp; gammaWindow.store(d);
    linkZts.stamp(d);
    if(!journal.append(d) && journal.failed) stopSession();
}

static void RunCmd(void) {
    const uint16_t len=Com.Count;
    if(consumeRunCommand(len)) return;
    switch(Com.buf[CMD_POS]) {
		case CMD_TURBO:		
            if(len==4) Turbo.Set(Com.buf[DATA_POS]);
		break;
        case CMD_ERAM: {
            if(len!=11) break;
            storage.readAndSendUart(Com.buf+1);
            break;
        }
		case CMD_READ_EE:
		{
            
			//uint8_t n = Com.buf[DATA_POS+2];
            if(len!=6 && len!=7) break;
            buf_len_t n = (Com.Count == HEADER_LEN+CRC_LEN+2+1)? Com.buf[DATA_POS+2] : *(uint16_t*)(&Com.buf[DATA_POS+2]);
			if(n>sizeof(Com.buf)-3) break;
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


        case CMD_WRITE_EE: {
            if(len<6) break;
            uint16_t from=*(uint16_t*)(Com.buf+1);
            uint16_t n=len-5;
            if(from==8 && n==sizeof(float) && !meterBusy()) {
                float ah;
                memcpy(&ah,Com.buf+3,sizeof ah);
                if(!isfinite(ah) || ah<=0 || !eep.Save(EEP_OFFSET_VOLUME,&ah,sizeof ah)) break;
                setCapacity(ah);
            } else if(from==0 && n==1 && Com.buf[3]==1 && !meterBusy()) {
                // New battery, service mode only. Never clear calibration or archive.
                float zero=0;
                if(!eep.SaveBytes(EEP_OFFSET_KADR_CHARGE + offsetof(eep_save_state_and_charge_t,charge) +
                    offsetof(charge_eep_t,AccCharge),&zero,sizeof zero)) break;
                ltc2942c::AllData.pdata=ltc2942data_t();
                ltc2942c::AllData.expfltI=0;
                workData.charge=charge_t();
                ltc2942c::Set(&zero);
            } else if(from==1002 && n<=sizeof daclevel) FLASH_write_flash_n(0x200,Com.buf+3,n);
            else if(from==1004 && n<=sizeof dataprog) FLASH_write_flash_page(0x400,Com.buf+3,n);
            else break;
            Com.CRCSend(HEADER_LEN);
            UpdateFromEEP();
            break;
        }
        case CMD_WORK:
            if(len!=4 || Com.buf[1]>sizeof workData) break;
            saveLen=Com.buf[1];
            if(!active && workData.AppState==APP_IDLE) {
                TestModeTimer=5;
                if(saveLen>NO_POWER_LEN) { if(!Powered()) WakeUp(); }
                else if(Powered()) StandBy(false);
            }
            if(Powered()) workData.AppState|=0x80;
            Com.CRCSend(&workData,saveLen);
            workData.AppState&=0x7f;
            break;
        case CMD_INFO:
            storage.sendMetadata(cmetaAll);
            break;
    }
}

int main(void) {
    wdt_disable();
    resetCause=RSTCTRL.RSTFR;
    RSTCTRL.RSTFR=resetCause;
	Com.setRS485mode();
	#ifdef FULL_DUPLEX
    	Com.setFullDuplexmode();
	#endif	
	Com.setBaud(DEF_SPEED);
	Com.intMode();
	Com.enableRxD();
	
	// Reset, setup Uart, Enable DataReady Interrupt, wait Ready
   	ads131.Init();	   
	// будет команда по DataReady (после разрешени€ прерываний sei() в обработчике ads131.DataReadyHandler();)
	AddSyncFrameSetupADC();
	
    sei();
    mountStorage();
    serviceBoot();
    initBattery();
    UpdateFromEEP();
    ads131.AddSyncFrameStandBy();
    while (1) 
    {	/// GPR.GPR0: uarts data ready
		///           70ms ticks
		///           2s ticks		
		/// если нет данных GPR.GPR0 == 0 то спать
		cli();
        if (GPR.GPR0 == 0 && !phaseWake && !verifying && !bootTicks)
		{
			/// GPR.GPR1 - uarts lock если какой-то порт зан€т, то спать в режиме IDLE
			if (GPR.GPR1) SLPCTRL.CTRLA = SLPCTRL_SMODE_IDLE_gc | 1;
			else SLPCTRL.CTRLA = SLPCTRL_SMODE_STDBY_gc | 1; 
			
		    //PORTD.OUTCLR = 1 << 1;
			// спать
			sei();
            sleep_cpu();			
			//PORTD.OUTSET = 1 << 1;
		} else sei();
		wdt_reset();
        serviceBoot();

		if (ads131.checkDataReady())
		{
			ads131.DataReadyHandler();
            // A standby queued before the first request may finish after it.
            if(Powered() && !ads131.IsOn) { WakeUp(); continue; }
            if (AdcWakeUp)
            {
                AdcWakeUp = false;
                AddSyncFrameSetupADC();
            }            
			adx356.SummData(&ads131.data[0]);
			hmc.SummData(&ads131.data[0]);
			WdrADC++;
		}


        ltc2942c::TWIHandler();
        if(Clock.IsQzErr()) clockFault=true;
        if(Com.checkReadyRxD()) {
            if(Com.Count>=3 && ((Com.buf[0]&0xf0)==ADDRESS || Com.buf[0]==CMD_TIME_SYNC)
               && !CRC(Com.buf,Com.Count)) {
                Turbo.RestartTimer();
                RunCmd();
            }
        }
        const bool tick=Clock.checkReadyTik();
        const bool service=Clock.checkReady2Sec();
        if(tick || verifying) serviceErase();
        if(tick) {
            ltc2942c::DelayHandler();
            updateCharge();
            Indicator.Handler64(workData.AppState);
        }
        zts::Phase::Step step=zts::Phase::Idle;
        if(active) {
            phaseWake=false;
            step=phase.advance(ticksNow());
            if(step==zts::Phase::Finish) armPhase();
        } else if(service) step=zts::Phase::Finish;
        else if(tick && Clock.Tik()==2) step=zts::Phase::Acc;
        else if(tick && Clock.Tik()==1) step=zts::Phase::Mag;

        if(Powered() && step==zts::Phase::Acc) {
            accReady=WdrADC>0 && hmc.cnt>0;
            UpdateWorkDataACC();
            WdrADC=0;
        }
        if(Powered() && step==zts::Phase::Mag && accReady) {
            UpdateWorkDataMAG();
            magReady=true;
        }
        if(Powered() && step==zts::Phase::Finish) {
            if(accReady && magReady) {
                UpdateWorkDataANG();
                if(active && completeWindow) publish();
                completeWindow=true;
            } else {
                linkZts.latest.valid=false;
                completeWindow=false;
                ResetWdrADC();
            }
            accReady=magReady=false;
        }
        if(service) {
            if(!active && TestModeTimer && !--TestModeTimer) StandBy(true);
            Turbo.Handler2sec();
            ++workData.time;
            ++workData.rtc;
            batteryService();
        }
    }
}
