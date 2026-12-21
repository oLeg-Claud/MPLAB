#ifndef AIS328_IC_H_INCLUDED
#define AIS328_IC_H_INCLUDED

#include "dwt.h"

template<class spi_t>
class ais328_ic
{
public:
    typedef enum : uint8_t
    {
        CTRL_REG1       = 0x20,
        CTRL_REG2       = 0x21,
        CTRL_REG3       = 0x22,
        CTRL_REG4       = 0x23,
        CTRL_REG5       = 0x24,
        STAT_REG        = 0x27,
        A_X             = 0x28,
        A_Y             = 0x2A,
        A_Z             = 0x2C,
        INT1_CFG        = 0x30,
        INT1_SOURCE     = 0x31,
        INT1_THS        = 0x32,
        INT1_DURATION   = 0x33,
        INT2_CFG        = 0x34,
        INT2_SOURCE     = 0x35,
        INT2_THS        = 0x36,
        INT2_DURATION   = 0x37,
        NORMAL_MODE     = 0x27,
        LOW_POWER       = 0x47,
        POWER_DOWN      = 0x07
    } addr;

    struct xyz_data_t
    {
        int16_t a_x;
        int16_t a_y;
        int16_t a_z;
    } __attribute__((packed, aligned(1)));

    struct ctrl1
    {
        uint8_t ax_en           : 1;
        uint8_t ay_en           : 1;
        uint8_t az_en           : 1;
        uint8_t data_rate       : 2;
        uint8_t pwr_mod         : 3;
    };

    struct ctrl2
    {
        uint8_t hp_filt_cutoff  : 2;
        uint8_t hp_filt_ch2en   : 1;
        uint8_t hp_filt_ch1en   : 1;
        uint8_t data_filt_en    : 1;
        uint8_t hp_filt_mode    : 2;
        uint8_t boot            : 1;
    };

    struct ctrl3
    {
        uint8_t i1_cfg          : 2;
        uint8_t lir1            : 1;
        uint8_t i2_cfg          : 2;
        uint8_t lir2            : 1;
        uint8_t pp_od           : 1;
        uint8_t IHL             : 1;
    };

    struct ctrl4
    {
        uint8_t spi_mode        : 1;
        uint8_t self_tst_en     : 1;
        uint8_t unused          : 1;
        uint8_t STsign          : 1;
        uint8_t FS              : 2;
        uint8_t BLE             : 1;
        uint8_t BDU             : 1;
    };

    struct ctrl5
    {
        uint8_t turn_on         : 2;
        uint8_t unused          : 6;
    };

    struct stat_reg
    {
        uint8_t x_new_data      : 1;
        uint8_t y_new_data      : 1;
        uint8_t z_new_data      : 1;
        uint8_t xyz_new_data    : 1;
        uint8_t x_overrun       : 1;
        uint8_t y_overrun       : 1;
        uint8_t z_overrun       : 1;
        uint8_t xyz_overrun     : 1;
    };

private:
    io_pin_t<PORTC, 1, GPIO_Mode_OUT> _cs_pin;
    spi_t& _spi_bas;

public:
    ais328_ic(spi_t spi) : _spi_bas(spi)
    {
        _cs_pin.hi();
    }

    void write(uint8_t adr, uint8_t data)  //функция записи данных
    {
        _cs_pin.lo();

        __NOP();
        __NOP();
        __NOP();

        _spi_bas.exchange_8t(adr);
        _spi_bas.exchange_8t(data);

        __NOP();
        __NOP();
        __NOP();

        _cs_pin.hi();
    }

    bool dataready_wait(void)
    {
        volatile auto flag_tim = 0xfff;
        do
        {
            _spi_bas.exchange_8t(STAT_REG | (1<<7));
        }

        while(!(_spi_bas.exchange_8t() | (1<<3)) && flag_tim--);

        if(flag_tim > 0) return true;
        else return false;
    }

    //функция считывания данных с акселерометра
    int16_t read(uint8_t axis)
    {
        union
        {
            int16_t out;
            uint8_t p[2];
        };

        _cs_pin.lo();

        __NOP();
        //программирование режима работы (чтение с автоинкрементом)
        _spi_bas.exchange_8t(axis | 0xc0);
        //1й байт данных
        p[0] = _spi_bas.exchange_8t();
        //2й байт данных
        p[1] = _spi_bas.exchange_8t();

        __NOP();

        _cs_pin.hi();

        return out >> 4;
    }

    uint8_t read_whoiam()
    {
        uint8_t tmp;

        tmp = 0x0f;
        tmp |= (1 << 7);

        _cs_pin.lo();

        __NOP();
        __NOP();
        __NOP();

        _spi_bas.exchange_8t(tmp);
        tmp = _spi_bas.exchange_8t(0xff);

        __NOP();
        __NOP();
        __NOP();

        _cs_pin.hi();

        return tmp;
    }

    void init()
    {
        _spi_bas.mode_full_duplex_8t(SPI_CPOL_High, SPI_CPHA_2Edge, SPI_BaudRatePrescaler_64);
    }

    xyz_data_t axel_read_xyz()
    {
        union
        {
            xyz_data_t out;
            uint8_t p[6];
        };

        out.a_x = read(A_X);
        out.a_y = read(A_Y);
        out.a_z = read(A_Z);

        return out;
    }

    void norm_mode_2g_50hz(void)
    {
        union
        {
            uint8_t cmd;
            ctrl1 ctrl1_reg;
        };

        union
        {
            uint8_t cmd1;
            ctrl4 ctrl4_reg;
        };

        ctrl1_reg.ax_en = 1;
        ctrl1_reg.ay_en = 1;
        ctrl1_reg.az_en = 1;
        ctrl1_reg.pwr_mod = 1;
        ctrl1_reg.data_rate = 1;

        ctrl4_reg.FS = 0;
        ctrl4_reg.BDU = 1;

        write(addr::CTRL_REG2, 0);
        write(addr::CTRL_REG4, cmd1);
        write(addr::CTRL_REG1, cmd);
    }

    void boot(void)
    {
        uint8_t cmd {0};

        reinterpret_cast<ctrl2* >(&cmd)->boot = 1;

        write(addr::CTRL_REG2, cmd);

        dwt.delay_us(20);

        reinterpret_cast<ctrl2* >(&cmd)->boot = 0;

        write(addr::CTRL_REG2, cmd);
    }

    void norm_mode_8g_1000hz(void)
    {
        union
        {
            uint8_t cmd;
            ctrl1 ctrl1_reg;
        };

        union
        {
            uint8_t cmd1;
            ctrl4 ctrl4_reg;
        };

        union
        {
            uint8_t cmd2;
            ctrl2 ctrl2_reg;
        };

        ctrl1_reg.ax_en = 1;
        ctrl1_reg.ay_en = 1;
        ctrl1_reg.az_en = 1;
        ctrl1_reg.pwr_mod = 1;
        ctrl1_reg.data_rate = 3;

        ctrl2_reg.data_filt_en = 1;
        ctrl2_reg.hp_filt_cutoff = 3;

        ctrl4_reg.FS = 3;
        ctrl4_reg.BDU = 1;

        write(addr::CTRL_REG2, cmd2);
        write(addr::CTRL_REG4, cmd1);
        write(addr::CTRL_REG1, cmd);

    }
};



#endif /* AIS328_IC_H_INCLUDED */
