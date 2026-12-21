#pragma  once

namespace ggkp128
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
	//-readonly
	//- digits=5
	//- precision=1
#if LTC_TEMP_INT16 == 1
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
	//- name=часы
	//- metr=RT
	//-readonly
	uint32_t rtc;	
} save_state_t;

typedef struct __attribute__((packed))
{
	//- name=состояние_и_кадр
	save_state_t kadr;
	//- name=Разряд_батареи
	charge_t charge;
} eep_save_state_and_charge_t;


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
	//- password=BAT
	//- name=сохраненное_состояние
	eep_save_state_and_charge_t state;	
	//- from=1024
	//- password=DAC
	//- name=Настройка_DAC
	eep_nnk_dac_t dac;
} EepData_t;

typedef struct __attribute__((packed))
{
	int16_t X;
	int16_t Y;
	int16_t Z;
} accel_t;


/* typedef struct  __attribute__((packed))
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
} sectors_t; */

//- name = ГГКП
//- metr = GGKP128S
typedef struct  __attribute__((packed))
{
	//- name=мз
	uint16_t mz; 
	//- name=бз
	uint16_t bz; 
	//- name=имз
	//- title=имз
    //- RangeLo = 0
    //- RangeHi = 16
	uint16_t imz[16]; 
	//- name=ибз
	//- title=ибз
    //- RangeLo = 0
    //- RangeHi = 16
	uint16_t ibz[16]; 
#ifdef CALIPERSTM
	//- name=каверномер
	//- title=каверномер
    //- RangeLo = 0
    //- RangeHi = 16
	uint8_t iCalip[16]; 
	//- name=Q_каверномер
	//- title=Q_каверномер
    //- RangeLo = 0
    //- RangeHi = 16
	uint8_t iqCalip[16]; 
#endif    
	//- title=ГГКП.RPM
	//- eu=об/мин
    //- RangeLo = 0
    //- RangeHi = 200
	//- color=0x7F004100
    int16_t RPM;
	//- name=акселерометр
    //- metr=CLA1
    accel_t acc;
	//- name=гироскоп
    accel_t hyro;
    int16_t dVU;
    int16_t dZU;
    int16_t dTST;
    uint16_t imu_flags;
    int16_t gyro_bias_z;      // 0.001 deg/s
    uint16_t gyro_noise;      // XYZ RMS, 0.001 deg/s; 65535=unavailable
    uint16_t accel_norm;      // Corrected magnitude, 0.001 g; 65535=unavailable
    uint16_t imu_samples;     // Successful reads since previous command-3 snapshot
    uint16_t imu_dt_max_us;   // Maximum measured interval, saturates at 65535
    int16_t imu_temperature; // 0.1 deg C; -32768=unavailable
    int16_t ax_corrected; // 0.001 g, compensated tool X; -32768=unavailable
    uint32_t imu_gap_prev_stamp; // Last >10 ms gap, ticks at F_CPU/2
    uint32_t imu_gap_stamp;
    uint16_t imu_gap_drdy_delta; // Modulo 65536, paired with gap stamps
    uint16_t imu_filter_max_us; // Wall time of toolface.update(), including IRQs
    uint16_t imu_timing_flags;  // 1=gap, 2=previous poll, 4=current poll, 8=filter saturated
    uint16_t imu_gap_count;     // Gaps >10 ms since snapshot, saturates at 65535
    int16_t rpm_min; // Signed minimum RPM; -32768=unavailable
    int16_t rpm_max; // Signed maximum RPM; -32768=unavailable
    uint8_t rpm_slow_percent; // Valid measured time with |RPM|<5, 0..100; 255=unavailable
    uint16_t toolface_reanchor_count; // Successful recovery events since report; saturates at 65535
} ggkp_data_t;



typedef  struct __attribute__((packed))
{
	//- name=автомат
	//- metr=AU
	uint8_t AppState;
	//- name=время
	//- metr=WT
	int32_t time;
	//- name=часы
	//- metr=RT
	uint32_t rtc;	    
	//-structname
	charge_t charge;
	// - structname
	// accel_t accel;
	//-structname
	ggkp_data_t ggkp;
} WorkData_t;

typedef struct __attribute__((packed))
{
	//- name=время
	//- metr=WT
	int32_t ramtime;
	//- name=часы
	//- metr=RT
	uint32_t rtc;	    
	//-structname
	charge_t charge;
	// -structname
	//accel_t accel;
	//-structname
	ggkp_data_t ggkp;
} RamData_t;

//- adr = 4
//- info = "__DATE__ __TIME__ RTC GGKPS16"
//- chip = 6
//- serial = 1
//- name = GgkpS16
//- SupportUartSpeed = 0xFA
// 9-charge 12-accel
//- NoPowerDataCount = 11
//- export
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

