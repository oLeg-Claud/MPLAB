#pragma once

#include <avr/io.h>
#include <util/delay.h>
#include <stdint.h>
#include <math.h>
#ifdef __AVR__
// avr-libc does not supply the C99 float_t used by this ST header.
typedef float float_t;
#endif
#include "asm330lhbg1_reg.h"

// AVR128DB48, unbuffered SPI, mode 3. Call from foreground, not an ISR.
// SPI0: DEFAULT=PA4..6, ALT1=PE0..2; SPI1: DEFAULT=PC0..2, ALT1=PC4..6.
template <uint8_t spiNo, uint8_t pmuxAlt, uint8_t portCS, uint8_t bitCS>
class asm330_spi_bus {
    // Compile-time checks also work with the project's AVR GCC 5 C++98 default.
    typedef char valid_spi_number[spiNo < 2 ? 1 : -1];
    typedef char valid_default_or_alt1_route[pmuxAlt < 2 ? 1 : -1];
    typedef char valid_cs_pin[portCS < 6 && portCS != 1 && bitCS < 8 ? 1 : -1];
    typedef char valid_porte_pin[portCS != 4 || bitCS < 4 ? 1 : -1];
    typedef char valid_portf_pin[portCS != 5 || bitCS < 7 ? 1 : -1];
    static const uint8_t spi_port = spiNo == 1 ? 2 : (pmuxAlt == 0 ? 0 : 4);
    static const uint8_t spi_bit = spiNo == 1 ? (pmuxAlt == 0 ? 0 : 4)
                                                               : (pmuxAlt == 0 ? 4 : 0);
    typedef char cs_must_not_overlap_spi[portCS != spi_port || bitCS < spi_bit || bitCS > spi_bit+2 ? 1 : -1];

    static inline SPI_t& peripheral() {
        return *reinterpret_cast<SPI_t*>(uintptr_t(0x0940u + 0x20u*spiNo));
    }
    static inline PORT_t& port(uint8_t number) {
        return *reinterpret_cast<PORT_t*>(uintptr_t(0x0400u + 0x20u*number));
    }
    static inline void deselect() { port(portCS).OUTSET = uint8_t(1u << bitCS); }
    static inline void select() { port(portCS).OUTCLR = uint8_t(1u << bitCS); }

    static inline bool exchange(uint8_t tx, uint8_t& rx) {
        peripheral().DATA = tx;
        uint16_t remaining = 4096;
        while ((peripheral().INTFLAGS & SPI_IF_bm) == 0) {
            if (--remaining == 0) return false;
        }
        rx = peripheral().DATA; // Read DATA after INTFLAGS to clear completion.
        return true;
    }
    static inline void start() {
        // Restore our settings for each transaction. Other slaves must be deselected.
        peripheral().CTRLA = 0;
        peripheral().INTCTRL = 0;
        PORTMUX.SPIROUTEA = uint8_t((PORTMUX.SPIROUTEA & ~(3u << (2*spiNo)))
                                  | (pmuxAlt << (2*spiNo)));
        peripheral().CTRLB = SPI_MODE_3_gc | SPI_SSD_bm;
        volatile uint8_t stale = peripheral().INTFLAGS;
        stale = peripheral().DATA;
        (void)stale;
        // CLK_PER/4: 2 MHz at 8 MHz CPU, at most 6 MHz at 24 MHz CPU.
        peripheral().CTRLA = SPI_MASTER_bm | SPI_ENABLE_bm | SPI_PRESC_DIV4_gc;
        select();
    }
    static inline void finish() { deselect(); peripheral().CTRLA = 0; }

public:
    inline void setup() {
        deselect(); // Set latch before enabling the output.
        port(portCS).DIRSET = uint8_t(1u << bitCS);
        PORT_t& pins = port(spi_port);
        pins.OUTSET = uint8_t(1u << (spi_bit+2)); // Mode-3 idle SCK is high.
        pins.DIRSET = uint8_t(5u << spi_bit);
        pins.DIRCLR = uint8_t(2u << spi_bit);
        volatile uint8_t* miso_ctrl = reinterpret_cast<volatile uint8_t*>(&pins)
                                     + 0x10 + spi_bit + 1;
        *miso_ctrl = PORT_ISC_INTDISABLE_gc | PORT_PULLUPEN_bm;
    }
    static inline void delay_ms(uint16_t count) {
        while (count--) _delay_ms(1); // F_CPU must match the active clock during Begin.
    }
    inline bool read(uint8_t address, uint8_t* data, uint16_t count) {
        if (!count) return true;
        if (!data || address > 0x7f || count > uint16_t(128u-address)) return false;
        start();
        uint8_t ignored = 0;
        bool ok = exchange(uint8_t(address | 0x80u), ignored);
        for (uint16_t i=0; ok && i<count; ++i) ok = exchange(0, data[i]);
        finish(); // Also release CS and disable SPI after a timeout.
        return ok;
    }
    inline bool write(uint8_t address, const uint8_t* data, uint16_t count) {
        if (!count) return true;
        if (!data || address > 0x7f || count > uint16_t(128u-address)) return false;
        start();
        uint8_t ignored = 0;
        bool ok = exchange(address, ignored);
        for (uint16_t i=0; ok && i<count; ++i) ok = exchange(data[i], ignored);
        finish();
        return ok;
    }
};

// Register definitions/enumerations and conversion factors follow ST's supplied
// asm330lhbg1_reg.h/.c. The used subset is inline: no separate ST .c is required.
// The optional Bus argument supports transport testing; existing four arguments work.
template <uint8_t spiNo, uint8_t pmuxAlt, uint8_t portCS, uint8_t bitCS,
          class Bus = asm330_spi_bus<spiNo, pmuxAlt, portCS, bitCS> >
class asm330_t {
public:
    enum Error {
        OK, IO_ERROR, WRONG_DEVICE, RESET_TIMEOUT, VERIFY_ERROR,
        NOT_INITIALIZED, NOT_READY, BAD_ARGUMENT
    };
    enum Axis { X=0, Y=1, Z=2 };
    struct RawSample {
        int16_t gyro[3];  // Native IMU axes: X is along the tool and its spin axis.
        int16_t accel[3]; // Native IMU axes: radial centripetal component is on Z.
        int16_t temperature;
        uint8_t status;
        bool clipped;
    };
    struct Sample {
        float gyro_rad_s[3];
        float accel_m_s2[3];
        float temperature_c;
        bool clipped;
    };
    struct Config {
        uint8_t odr; // ST ODR encoding 1..8, shared by gyro and accelerometer.
        bool route_drdy; // INT1=gyro, INT2=accelerometer, active-high push-pull.
        Config() : odr(ASM330LHBG1_XL_ODR_1667Hz), route_drdy(true) {}
    };

private:
    Bus bus_;
    Error error_;
    bool initialized_;
    asm330_t(const asm330_t&);
    asm330_t& operator=(const asm330_t&);

    inline bool read(uint8_t reg, uint8_t* data, uint16_t count) {
        if (!bus_.read(reg,data,count)) { error_=IO_ERROR; return false; }
        return true;
    }
    inline bool write(uint8_t reg, uint8_t value) {
        if (!bus_.write(reg,&value,1)) { error_=IO_ERROR; return false; }
        return true;
    }
    inline bool checked(uint8_t reg, uint8_t value) {
        uint8_t actual=0;
        if (!write(reg,value) || !read(reg,&actual,1)) return false;
        if (actual!=value) { error_=VERIFY_ERROR; return false; }
        return true;
    }
    static inline int16_t signed16(const uint8_t* p) {
        const uint16_t bits=uint16_t(p[0]) | uint16_t(uint16_t(p[1])<<8);
        return bits < 32768u ? int16_t(bits) : int16_t(int32_t(bits)-65536L);
    }
    inline bool fail_begin() {
        const Error original=error_;
        // Best effort: avoid leaving a half-configured sensor running.
        write(ASM330LHBG1_INT1_CTRL,0);
        write(ASM330LHBG1_INT2_CTRL,0);
        write(ASM330LHBG1_CTRL1_XL,0);
        write(ASM330LHBG1_CTRL2_G,0);
        error_=original; initialized_=false;
        return false;
    }

public:
    asm330_t() : error_(NOT_INITIALIZED), initialized_(false) { bus_.setup(); }
    inline Error LastError() const { return error_; }
    inline bool IsInitialized() const { return initialized_; }

    // Retains the original API. Returns 0 on transport failure; expected ID is 0x6B.
    inline uint8_t WhoAmI() {
        uint8_t id=0;
        error_=OK;
        if (!read(ASM330LHBG1_WHO_AM_I,&id,1)) return 0;
        if (id!=ASM330LHBG1_ID) error_=WRONG_DEVICE;
        return id;
    }

    bool Begin(const Config& config = Config()) {
        if (config.odr<1 || config.odr>ASM330LHBG1_XL_ODR_1667Hz) {
            error_=BAD_ARGUMENT; return false;
        }
        initialized_=false;
        bus_.setup();
        if (WhoAmI()!=ASM330LHBG1_ID) return false;
        if (!write(ASM330LHBG1_CTRL3_C,0x01)) return fail_begin();
        uint8_t reset=1;
        for (uint8_t i=0; i<100; ++i) {
            Bus::delay_ms(1);
            if (!read(ASM330LHBG1_CTRL3_C,&reset,1)) return fail_begin();
            if ((reset&1u)==0) break;
        }
        if (reset&1u) { error_=RESET_TIMEOUT; return fail_begin(); }

        // Reset establishes reserved bits. BDU + IF_INC, 4-wire SPI, no HPF.
        if (!checked(ASM330LHBG1_CTRL3_C,0x44) ||
            !checked(ASM330LHBG1_CTRL4_C,0x0e) || // LPF1_G + I2C disable + DRDY mask
            !checked(ASM330LHBG1_CTRL6_C,uint8_t(ASM330LHBG1_LIGHT)) ||
            !checked(ASM330LHBG1_CTRL7_G,0) || // Both chains in high-performance mode
            !checked(ASM330LHBG1_CTRL8_XL,0x20)) return fail_begin(); // XL LPF2 ODR/10

        uint8_t ctrl9=0;
        if (!read(ASM330LHBG1_CTRL9_XL,&ctrl9,1) ||
            !checked(ASM330LHBG1_CTRL9_XL,uint8_t(ctrl9|0x02u))) return fail_begin();
        // Start accelerometer before gyro. Fixed ranges keep raw conversions explicit.
        if (!checked(ASM330LHBG1_CTRL1_XL,uint8_t((config.odr<<4) |
                        (uint8_t(ASM330LHBG1_16g)<<2) | 0x02u)) ||
            !checked(ASM330LHBG1_CTRL2_G,uint8_t((config.odr<<4) |
                        uint8_t(ASM330LHBG1_4000dps)))) return fail_begin();
        Bus::delay_ms(100);
        uint8_t discard[14];
        if (!read(ASM330LHBG1_OUT_TEMP_L,discard,sizeof(discard)) ||
            !checked(ASM330LHBG1_INT1_CTRL,config.route_drdy ? 0x02 : 0) ||
            !checked(ASM330LHBG1_INT2_CTRL,config.route_drdy ? 0x01 : 0)) return fail_begin();
        initialized_=true; error_=OK;
        return true;
    }

    inline bool DataReady() {
        if (!initialized_) { error_=NOT_INITIALIZED; return false; }
        uint8_t status=0;
        if (!read(ASM330LHBG1_STATUS_REG,&status,1)) return false;
        error_=(status&0x03u)==0x03u ? OK : NOT_READY;
        return error_==OK;
    }
    // One 14-byte burst: temperature, gyro XYZ, accel XYZ. Output is unchanged on error.
    // BDU protects words, not cross-sensor simultaneity; measure channel skew on hardware.
    bool ReadRaw(RawSample& out) {
        if (!initialized_) { error_=NOT_INITIALIZED; return false; }
        uint8_t status=0;
        if (!read(ASM330LHBG1_STATUS_REG,&status,1)) return false;
        if ((status&0x03u)!=0x03u) { error_=NOT_READY; return false; }
        uint8_t bytes[14];
        if (!read(ASM330LHBG1_OUT_TEMP_L,bytes,sizeof(bytes))) return false;
        RawSample next={};
        next.temperature=signed16(bytes); next.status=status;
        for (uint8_t i=0; i<3; ++i) {
            next.gyro[i]=signed16(bytes+2+2*i);
            next.accel[i]=signed16(bytes+8+2*i);
            if (next.gyro[i]>=28500 || next.gyro[i]<=-28500 ||
                next.accel[i]>=32760 || next.accel[i]<=-32760) next.clipped=true;
        }
        out=next; error_=OK;
        return true;
    }
    // Optional float conversion; acquisition itself uses only integer operations.
    static inline void Convert(const RawSample& raw, Sample& out) {
        for (uint8_t i=0; i<3; ++i) {
            out.accel_m_s2[i]=float(raw.accel[i])*(0.000488f*9.80665f);
            out.gyro_rad_s[i]=float(raw.gyro[i])*(0.140f*0.01745329252f);
        }
        out.temperature_c=float(raw.temperature)/256.0f+25.0f;
        out.clipped=raw.clipped;
    }
    inline bool Read(Sample& out) {
        RawSample raw;
        if (!ReadRaw(raw)) return false;
        Convert(raw,out); return true;
    }
    static inline float RotationRPM(const RawSample& raw) {
        return float(raw.gyro[X])*(0.140f/6.0f); // X is longitudinal, not Z.
    }
    bool PowerDown() {
        initialized_=false;
        // Attempt both chains even if an earlier write fails.
        const bool a=write(ASM330LHBG1_INT1_CTRL,0);
        const bool b=write(ASM330LHBG1_INT2_CTRL,0);
        const bool c=write(ASM330LHBG1_CTRL1_XL,0);
        const bool d=write(ASM330LHBG1_CTRL2_G,0);
        if (!(a && b && c && d)) return false;
        error_=OK; return true;
    }
};
