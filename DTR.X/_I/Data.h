#pragma  once
#include <avr/io.h>

namespace dtr
{
 typedef struct __attribute__((packed))
 {
	 uint16_t page;  
	 uint16_t block;   
 } tst_RowAddrs;
    
typedef struct __attribute__((packed))
{
	uint16_t reis;  
	uint16_t block;  
} tst_reis_t;
	
//-readonly
typedef struct __attribute__((packed))
{
	uint16_t ResetCount;	
	uint8_t ResetFunction;	
	uint8_t ResetRegister;
	//- name=восстановленый_кадр
	//- metr=WT
	int32_t kadr_Reset;
} reset_t;

//-color = 0x000000FF
//-ShowHex
//-readonly
typedef struct __attribute__((packed))
{	
	//-name=Ошибки_устройств
	uint16_t ErrPerifMsk;
	//-name=Ошибки_NAND
	uint16_t ErrNandMsk;
} perif_errors_t;

typedef struct __attribute__((packed))
{
	//- name=Аномальный_сброс
	reset_t reset; //8
	//- name=время_qzErr
	//- metr=WT
	//- readonly
	int32_t kadr_qzErr;	//4
    //- name = Ошибки_битовая_маска
    perif_errors_t err; //4
} eep_errors_t; //16 


//-readonly
typedef struct __attribute__((packed))
{
	//- name=автомат
	//- metr=AU
	uint8_t AppState;
	//- name=время
	//- metr=WT
	int32_t time;	
	//- name=часы
	//- metr=RT
	//-readonly
	uint32_t rtc;	
} work_state_t;


typedef struct __attribute__((packed))
{
	//- ShowHex
	//-readonly
	uint16_t bad_blocks[40];
} flash_nand_bad_bloks_t;

//-readonly
typedef struct __attribute__((packed))
{
	//-color=0x000000FF
	char manufacturer[13];
	/** Device part number */
	//-color=0x0000FF00
	char model[21];
	/** Number of data bytes per page */
	//-ShowHex
	uint16_t data_bytes_per_page;
	/** Number of spare bytes per page */
	//-ShowHex
	uint16_t spare_bytes_per_page;
	/** Number of pages per block */
	//-ShowHex
	uint8_t pages_per_block;
	/** Number of blocks per unit */
	//-ShowHex
	uint16_t blocks_per_lun;
	/** Bad blocks maximum per unit */
	//-ShowHex
	uint8_t max_bad_blocks_per_lun;
	/** Guaranteed valid blocks at beginning of target */
	//-ShowHex
	uint8_t guarenteed_valid_blocks;
} flash_nand_t;

typedef struct __attribute__((packed))
{
	//- name=рейс
	 	uint16_t reis;
    //-readonly
	//- name=число_блоков
	 	uint16_t blocks;
	//-readonly
    //- name=блок_памяти_начало
	 	uint16_t startBlock;
	//-readonly
    //- name=блок_памяти_конец
	 	uint16_t endBlock;
} ereis_t;

//-readonly
typedef struct __attribute__((packed))
{
	//- name=оконченый_рейс
	ereis_t reises[4];   // 8*4
} eep_reis_history_t;

typedef struct __attribute__((packed))
{
    //-name=текущий_рейс
    ereis_t reis; //8
	//- name=состояние_и_кадр
	work_state_t State; //5
} eep_save_state30_t;

/////////////////////////////////

typedef struct __attribute__((packed))
{
    // - name=дата_поверки 
    //- metr=RT
    uint32_t time_att; 
	float k_met; 
} eep_dtr_t;



typedef struct __attribute__((packed))
{
	//- from=0
	// - password=виьклиеьщукщш
	//- name=Модель_NAND
	flash_nand_t NAND;
	//- from=16
	//- password=rwelgrtgh
	//-name=errors
	eep_errors_t errors;
	//- from=32
	//- password=STATE
	//- name=сохраненное_состояние
	eep_save_state30_t state;
	//- from=64
	//- password=цук
	//- name=История_рейсов 
    eep_reis_history_t hist;	
	//- from=128
	//- password=виь
	//- name=Сбойные_Блоки
	flash_nand_bad_bloks_t badBlock;
	//- from=256
	//- password=DTR
	// - name=Метрология_Резистивиметра
	eep_dtr_t DTR;        
} EepData_t;

typedef struct __attribute__((packed))
{
	tst_RowAddrs waddr;
	tst_reis_t wreis;
	int8_t WCursorStatus;
	uint16_t pageCnt;	
	ereis_t LastReis;
    uint16_t CurrReisStartBlock;
} tst_ram;


//- name=accel
typedef struct __attribute__((packed))
{
	int16_t X;
	int16_t Y;
	int16_t Z;
	int8_t T;	
} ais21h_t;

//- name=DTR
//- metr=DTR1
typedef struct __attribute__((packed))
{
    //- name= Напряжение_РМ
	uint16_t 	uVoltage;				
    //- name= Ток_РМ
	uint16_t 	uCurrent;				
    //- name= Коэффициент_усиления_ИУ
	uint16_t 	uKuPGA;					
    //- name= Код_ЦАП_используемый_для_синуса
	uint16_t 	uKodDAC;				
    //- name= Температура_с_ДТ
    //- digits=10
    //- precision=3
	float		fTemperature;			
    //- name= Давление
    //- digits=10
    //- precision=3
	float		fPressure;				
    //- name= Температура_с_ДД
    //- digits=10
    //- precision=3
	float		fTempSensorPressure;	
    //- name= Удельное_электрическое_сопротивление
    //- digits=10
    //- precision=3
	float		fElectricalResistance;					
    //- name= Удельная_электрическая_проводимость
    //- digits=10
    //- precision=3
	float		fElectricalConductance;					
    //- name= Коэффициент_метрологии_для_РМ
    //- digits=10
    //- precision=3
	float		fCoefficientResistance;					
    //- name= Напряжение_на_МК
    //- digits=10
    //- precision=3
	float		fVccMK;					
} dtr_t;

//- name=INA260
//-readonly
typedef struct __attribute__((packed))
{
    //- name=Ток_мА
    //- eu=мА
    //- digits=10
    //- precision=3
    float I;
    //- name=Напряжение_В
    //- eu=B
    //-digits=10
    //-precision=3
    float V;
//    // - name=Ток_целые_мА
//    int32_t lCurrentReady;
//    // - name=Напряжение_Вх10
//    uint16_t lVoltageReady;
//    // - name=Статус_INA260
//    // -ShowHex
//    uint16_t status;
//    // - name=Ошибка_I2C
//    uint8_t error;
//    // - name=Данные_достоверны
//    uint8_t valid;
} ina260data_t;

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
	//-readonly
	uint32_t rtc;	
	ais21h_t accel;
	//-structname
	dtr_t dat;
	//-structname
	ina260data_t ina260;
  //  tst_ram tstram;
} WorkData_t;

typedef struct __attribute__((packed))
{
	//- name=время
	//- metr=WT
	int32_t ramtime;
	ais21h_t accel;
	//-structname
	dtr_t dat;
	//-structname
	ina260data_t ina260;
  //  tst_ram tstram;
} RamData_t;

//- adr = 6
//- info = "__DATE__ __TIME__ RTC dtr"
//- chip = 6
//- serial = 1
//- name = DTR90
//- SupportUartSpeed = 0xFA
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

