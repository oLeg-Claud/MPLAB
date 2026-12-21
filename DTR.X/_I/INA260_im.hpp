#pragma once

#include <stdint.h>
#include <string.h>
#include <avr/io.h>
#include <avr/interrupt.h>
#include <getarg.h>
#include <twi_im.hpp>

// Define before including: #define INA260 I2C0, 0
// Route 0: TWI0 SDA=PA2, SCL=PA3. Address is seven-bit, not HAL's 0x80.
#ifndef INA260
#define INA260 I2C0, 0
#endif
#ifndef INA260_ADDRESS
#define INA260_ADDRESS 0x40
#endif
#if INA260_ADDRESS < 0x40 || INA260_ADDRESS > 0x4F
#error "INA260_ADDRESS must be a seven-bit address from 0x40 to 0x4F"
#endif
#ifndef INA260_CONFIG_FIRST
#define INA260_CONFIG_FIRST 0x6E23
#endif
#ifndef INA260_CONFIG_SECOND
#define INA260_CONFIG_SECOND 0x6C23
#endif
#ifndef INA260_TIMEOUT_TICKS
#define INA260_TIMEOUT_TICKS 80 // 80 * 70 ms = 5.6 s for the entire two-stage cycle.
#endif
#if INA260_TIMEOUT_TICKS < 1 || INA260_TIMEOUT_TICKS > 255
#error "INA260_TIMEOUT_TICKS must be from 1 to 255"
#endif

enum ina260_error_t
{
    INA260_ERROR_NONE = 0,
    INA260_ERROR_ADDR_NACK = I2C_ERROR_ADDR_NACK,
    INA260_ERROR_DATA_NACK = I2C_ERROR_DATA_NACK,
    INA260_ERROR_BUS_COLLISION = I2C_ERROR_BUS_COLLISION,
    INA260_ERROR_TIMEOUT = 4
};

#ifdef INA260_DATA_TYPE
typedef INA260_DATA_TYPE ina260data_t;
#else
struct __attribute__((packed)) ina260data_t
{
    float I;                 // mA, signed, arithmetic mean of both measurements.
    float V;                 // V, arithmetic mean of both measurements.
    int32_t lCurrentReady;   // Whole mA, truncation toward zero; full ADC range.
    uint16_t lVoltageReady;  // V * 10, truncation (as in the previous driver).
    uint16_t status;         // Last Mask/Enable register (0x06), including CVRF.
    uint8_t error;           // ina260_error_t, separate from the device status.
    uint8_t valid;           // 1 only after a complete successful cycle.
};
#endif // INA260_DATA_TYPE

typedef twi_im_t<INA260> ina260_twi_inst;

// Do not pack the working state: it contains pointers and a TWI instance.
struct ina260cstruct_t
{
    ina260_twi_inst twi;
    ina260data_t pdata;
    uint8_t state;
    uint8_t stage;
    uint8_t timeout;
    uint8_t pollReady;
    uint8_t ready;
    volatile uint8_t pendingError; // Written in the TWI error callback (ISR).
    int32_t firstCurrent;
    uint16_t firstVoltage;
    uint16_t status;
    int32_t current;
    uint8_t send[3];
    uint8_t read[2];
};

// Expand exactly once, at global scope, in a .cpp file.
// Only one peripheral owner/ISR is allowed per TWI bus.
#if GETARG_1(INA260) == I2C0
#define INSTATCE_INA260C(x) \
    ina260cstruct_t ina260c::AllData; \
    ISR(TWI0_TWIM_vect) { ina260c::AllData.twi._isr(); }
#elif GETARG_1(INA260) == I2C1
#define INSTATCE_INA260C(x) \
    ina260cstruct_t ina260c::AllData; \
    ISR(TWI1_TWIM_vect) { ina260c::AllData.twi._isr(); }
#else
#error "INA260 must select I2C0 or I2C1"
#endif

class ina260c
{
public:
    static ina260cstruct_t AllData;
    enum
    {
        CONFIG_REGISTER = 0x00,
        CURRENT_REGISTER = 0x01,
        VOLTAGE_REGISTER = 0x02,
        STATUS_REGISTER = 0x06,
        CVRF = 0x0008,
        CONFIG_1024 = 0x6E23,
        CONFIG_512 = 0x6C23
    };

    // Call from the foreground only, with global interrupts enabled.
    // Does not overwrite an active cycle. No pointer to caller data is retained.
    static bool Start(void)
    {
        if (Busy() || AllData.twi.IsBusy()) return false;
        AllData.twi.CallbackRegister(I2CErr);
        AllData.pendingError = INA260_ERROR_NONE;
        AllData.ready = 0;
        AllData.stage = 0;
        AllData.timeout = INA260_TIMEOUT_TICKS;
        AllData.pollReady = 0;
        AllData.twi.Initialize();
        AllData.state = SEND_CONFIG;
        TWIHandler();
        return true;
    }

    // Like LTC2942::Get: copies the cached result, then starts a new cycle.
    // The copied result is previous data; use ReadData when Ready() becomes true.
    static bool Get(void* data)
    {
        if (data != 0) ReadData(data);
        return Start();
    }

    static void ReadData(void* data)
    {
        if (data != 0) memcpy(data, &AllData.pdata, sizeof(ina260data_t));
    }
    static bool Busy(void) { return AllData.state != IDLE; }
    // True for both success and failure; inspect pdata.error / pdata.valid.
    // Remains true until the next Start().
    static bool Ready(void) { return AllData.ready != 0; }

    // A foreground state transition is ready: do not sleep before servicing it.
    static bool NeedsService(void)
    {
        return Busy() && (AllData.pendingError != INA260_ERROR_NONE ||
            (!AllData.twi.IsBusy() &&
             (AllData.state != POLL_WAIT || AllData.pollReady)));
    }


    // Run on every foreground-loop iteration. No waiting loops inside.
    static void TWIHandler(void)
    {
        if (!Busy()) return;
        if (AllData.pendingError != INA260_ERROR_NONE)
        {
            Finish(AllData.pendingError);
            return;
        }
        if (AllData.twi.IsBusy()) return;
        switch (AllData.state)
        {
        case SEND_CONFIG:
            WriteConfig(AllData.stage == 0 ? INA260_CONFIG_FIRST : INA260_CONFIG_SECOND);
            break;
        case WAIT_CONFIG:
            AllData.pollReady = 0;
            AllData.state = POLL_WAIT;
            break;
        case POLL_WAIT:
            if (AllData.pollReady)
            {
                AllData.pollReady = 0;
                ReadRegister(STATUS_REGISTER, WAIT_STATUS);
            }
            break;
        case WAIT_STATUS:
            AllData.status = Word();
            if (AllData.status & CVRF)
                AllData.state = SEND_CURRENT;
            else
                AllData.state = POLL_WAIT;
            break;
        case SEND_CURRENT:
            ReadRegister(CURRENT_REGISTER, WAIT_CURRENT);
            break;
        case WAIT_CURRENT:
            AllData.current = SignedWord(Word());
            AllData.state = SEND_VOLTAGE;
            break;
        case SEND_VOLTAGE:
            ReadRegister(VOLTAGE_REGISTER, WAIT_VOLTAGE);
            break;
        case WAIT_VOLTAGE:
            if (AllData.stage == 0)
            {
                AllData.firstCurrent = AllData.current;
                AllData.firstVoltage = Word();
                AllData.stage = 1;
                AllData.state = SEND_CONFIG;
            }
            else
            {
                // Add in 32 bits before scaling; preserve fractional averages.
                const int32_t sumI = AllData.firstCurrent + AllData.current;
                const uint32_t sumV = (uint32_t)AllData.firstVoltage + Word();
                AllData.pdata.I = sumI * 0.625f;
                AllData.pdata.V = sumV * 0.000625f;
                Finish(INA260_ERROR_NONE);
            }
            break;
        default:
            break;
        }
    }

    // Call once per real 70 ms tick, even while TWI is busy.
    // Do not call from a timer ISR: all application API calls are foreground-only.
    static void DelayHandler(void)
    {
        if (!Busy()) return;
        if (AllData.timeout != 0) --AllData.timeout;
        if (AllData.timeout == 0)
        {
            Finish(INA260_ERROR_TIMEOUT);
            return;
        }
        AllData.pollReady = 1;
        TWIHandler();
    }

    // Registered automatically. Do not manipulate buffers or restart TWI here.
    static void I2CErr(void)
    {
        AllData.pendingError = (uint8_t)AllData.twi.ErrorGet();
    }

private:
    enum
    {
        IDLE = 0, SEND_CONFIG, WAIT_CONFIG, POLL_WAIT, WAIT_STATUS,
        SEND_CURRENT, WAIT_CURRENT, SEND_VOLTAGE, WAIT_VOLTAGE
    };
    static uint16_t Word(void)
    {
        return ((uint16_t)AllData.read[0] << 8) | AllData.read[1];
    }
    static int32_t SignedWord(uint16_t word)
    {
        return (word & 0x8000U) ? (int32_t)word - 65536L : (int32_t)word;
    }
    static void WriteConfig(uint16_t value)
    {
        AllData.send[0] = CONFIG_REGISTER;
        AllData.send[1] = (uint8_t)(value >> 8);
        AllData.send[2] = (uint8_t)value;
        if (AllData.twi.Write(INA260_ADDRESS, AllData.send, 3))
            AllData.state = WAIT_CONFIG;
    }
    static void ReadRegister(uint8_t reg, uint8_t nextState)
    {
        AllData.send[0] = reg;
        if (AllData.twi.WriteRead(INA260_ADDRESS, AllData.send, 1, AllData.read, 2))
            AllData.state = nextState;
        else if (AllData.state == POLL_WAIT)
            AllData.pollReady = 1; // Retry if the transaction was not accepted.
    }
    static void Finish(uint8_t error)
    {
        // Also recover a stuck transaction: supplied Deinitialize() does not
        // clear the software busy flag in GPR1. This driver owns this bus.
        const uint8_t savedSREG = SREG;
        cli();
        AllData.twi.Deinitialize();
        GPR.GPR1 &= (uint8_t)~(1U << (GETARG_1(INA260) + 5));
        AllData.twi.state = I2C_STATE_IDLE;
        AllData.pendingError = INA260_ERROR_NONE;
        AllData.state = IDLE;
        SREG = savedSREG;
//        AllData.pdata.error = error;
//        if (error != INA260_ERROR_NONE) AllData.pdata.valid = 0;
        AllData.ready = 1;
    }
};
