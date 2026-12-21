#pragma  once

namespace nnk128
{
	
	

//-eu=mV
typedef struct __attribute__((packed))
{
	//- name= мз
	uint16_t DAC1;
	//- name= бз
	uint16_t DAC2;
} eep_nnk_dac_t;

typedef struct __attribute__((packed))
{
    //-name=Флаг_смены_батареи_1
	uint8_t ResetFlag;
} eep_new_bat_t;

//-name = charge
typedef struct __attribute__((packed))
{
	//-readonly
	uint8_t status;
	//-color = 0x7F0000FF
	//-eu=Ah
	//-name=Израсходованная_емкость
	//- digits=10
	//- precision=7
	float AccCharge;
	//- name=Оставшаяся_емкость
	//-color = 0x7F0000FF
	//-eu=Ah
	//-readonly
	//- digits=5
	//- precision=2
	float remainCh;
	//-readonly
	//- name=Ресурс
	//-color = 0x7F0000FF
	//-eu=%
	uint8_t procent;	
	//-readonly
	//- name=Осталось_часов
	//-color = 0x7F0000FF
	//-eu=h
	uint16_t HoursLleft;
	//-color = 0x7F1FFF00
	//- eu = C
	//- name = Температура
	//- readonly
	//- digits=5
	//- precision=1
#ifdef USE_RTC
	int16_t T;
#else
    float T;
#endif
	//- name = Напряжение_батареи
	//-readonly
	//- eu = V
	//- digits=5
	//- precision=2
	float V;
	//- name = Ток
	//-readonly
	//- eu = mA
	//- digits=5
	//- precision=1
	float I;
//	uint8_t SC;
//	uint8_t GC;
//    uint8_t timout;
//    uint8_t twi_busy;
//
//    uint16_t address;				
//    uint16_t writePtr;				
//    uint8_t writeLength;			
//    uint16_t readPtr;				
//    uint8_t readLength;				
//    uint8_t switchToRead;			
//    uint8_t errorState;	
//    uint8_t state;		
//	uint16_t Callback;    
} charge_t;

typedef struct __attribute__((packed))
{
	//-readonly
	uint16_t ResetCount;	
	//-readonly
	uint8_t ResetFunction;	
	//-readonly
	uint8_t ResetRegister;
	//- name=восстановленый_кадр
	//- metr=WT
	//-readonly
	int32_t kadr_Reset;
} reset_t;

typedef struct __attribute__((packed))
{
	//- name=ResetErr
	reset_t reset; //8
	//- name=время_qzErr
	//- metr=WT
	//-readonly
	int32_t kadr_qzErr;	//4
} eep_errors_t; //12 

typedef struct __attribute__((packed))
{
	//-name=Ёмкость_батареи
	//-color = 0x7F0000FF
	//-eu=Ah
	float volum;	
} eep_batt_volum_t;

typedef struct __attribute__((packed))
{
	//- name=автомат
	//- metr=AU
	//-readonly
	uint8_t AppState;
	//- name=время
	//- metr=WT
	//-readonly
	int32_t kadr;	
#ifdef USE_RTC
	//- name=часы
	//- metr=RT
	//-readonly
	uint32_t rtc;	
#endif
} save_state_t;

typedef struct __attribute__((packed))
{
	//- name=состояние_и_кадр
	save_state_t kadr;
	//- name=Разряд_батареи
	charge_t charge;
} eep_save_state_and_charge_t;

//- readonly
//- ShowHex
typedef struct __attribute__((packed))
{
  	uint8_t 	WHOAMI;
   	uint8_t 	REG1;
	uint8_t 	REG2;
	uint8_t 	REG3;
	uint8_t 	REG4;
	uint8_t 	REG5;
	uint8_t 	STAT;
} ais328test_t;

// виртуальная структура EEPROM ROM RAM
typedef struct __attribute__((packed))
{
	//- from=0
	// - password=BAT
	//- name=Смена_батареи
	eep_new_bat_t chasetup;
	//- from=8
	//- password=BAT
	//- name=Объём_батареи
	eep_batt_volum_t batvol;
	//- from=16
	//- password=rwelgrtgh
	//-name=errors
	eep_errors_t errors;
	//- from=512
	//- password=RES
	//- name=сохраненное_состояние
	eep_save_state_and_charge_t state;	
	//- from=1024
	//- password=DAC
	//- name=Настройка_DAC
	eep_nnk_dac_t dac;
	//- from=2048
	//- password=khbmlkmbmblkm
	//- name=State_AIS328
	ais328test_t aisdata;
} EepData_t;

//- name = ННК
//- metr = NNK128
typedef struct
{
	//- name=мз
	uint16_t nk1; 
	//- name=бз
	uint16_t nk2; 
} nnk_data_t;

//-name = accel
//-metr=CLA1
typedef struct __attribute__((packed))
{
	int16_t X;
	int16_t Y;
	int16_t Z;
//	uint16_t dX;
//	uint16_t dY;
//	uint16_t dZ;
} accel_t;

typedef  struct __attribute__((packed))
{
	//- name=автомат
	//- metr=AU
	uint8_t AppState;
	//- name=время
	//- metr=WT
	int32_t time;
#ifdef USE_RTC
	//- name=часы
	//- metr=RT
	//-readonly
	uint32_t rtc;	
#endif
	//-structname
	charge_t charge;
	//-structname
	accel_t accel;
	//-structname
	nnk_data_t nnk;
} WorkData_t;

typedef struct __attribute__((packed))
{
	//- name=время
	//- metr=WT
	int32_t ramtime;
#ifdef USE_RTC
	//- name=часы
	//- metr=RT
	//-readonly
	uint32_t rtc;	
#endif
	//-structname
	charge_t charge;
	//-structname
	accel_t accel;
	//-structname
	nnk_data_t nnk;
} RamData_t;



#ifdef USE_RTC
//- adr = 5
//- info = "__DATE__ __TIME__ RTC NNK128.5 "
//- chip = 6
//- serial = 1
//- name = Nnk128
//- SupportUartSpeed = 0xFA
// 8-charge 3-accel std 3
//- NoPowerDataCount = 14
//- export
#else
//- adr = 5
//- info = "__DATE__ __TIME__  NNK128.5"
//- chip = 6
//- serial = 1
//- name = Nnk128
//- SupportUartSpeed = 0xFA
// 9-charge 12-accel
//- NoPowerDataCount = 10
//- export
#endif

typedef struct __attribute__((packed))
{
	//- WRK
	//- noname
	WorkData_t Wrk;
	//- RamSize = 256
	//- RAM
	//- noname
	RamData_t Ram;
	//- EEP
	//- noname
	EepData_t eep;
} AllDataStruct_t;

}

