#pragma  once

namespace nnkbb
{
	
typedef struct __attribute__((packed))
{
	uint8_t DAC1; ///нк1
	uint8_t DAC2; ///нк2
} eep_nnk_t;

typedef struct __attribute__((packed))
{
	eep_nnk_t eepnnk; /// EEPNNK
} EepData_t;

typedef struct
{
	uint16_t nk1; ///нк1
	uint16_t nk2; ///нк2
} nnk_t;
	
typedef struct __attribute__((packed))
{
	int16_t X;
	int16_t Y;
	int16_t Z;
} acc_t;

typedef  struct __attribute__((packed))
{
	uint8_t AppState; ///  автомат|AU
	int32_t time;     ///  время|WT
	nnk_t nnk;	      /// ННК|NNKBB1
	acc_t accel;        /// accel|CLA1
} WorkData_t;

typedef struct __attribute__((packed))
{
#	define RAM_SIZE 5 /// varRamSize
	int32_t ramtime;    ///  время|WT
	nnk_t nnk;	      /// ННК|NNKBB1
	acc_t accel;        /// accel|CLA1
} RamData_t;

typedef struct __attribute__((packed))
{
#	define ADDRESS_PROC 5			/// var_adr
#	define DEV_INFO  "__DATE__ NNK_BB v0.3 mx" /// var_info
#	define CHIP_NUMBER 4       		   /// varChip
#	define SERIAL_NUMBER 1    		   /// varSerial
#	define UART_SPEED_MASK 192 /// varSupportUartSpeed
   WorkData_t Wrk; /// WRK
   RamData_t Ram; /// RAM
   EepData_t Eep; /// EEP
} AllDataStruct_t; /// NnkBB1
}

