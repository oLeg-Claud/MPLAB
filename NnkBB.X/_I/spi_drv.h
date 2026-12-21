#pragma once
#ifndef SPI_DRV_H_INCLUDED
#define SPI_DRV_H_INCLUDED

#include "gpio.hpp"
#include "stm32f4xx_spi.h"

#define GPIO_AF_SPI4            ((uint8_t)0x05)  /* SPI4 Alternate Function mapping */
#define SPI4_BASE               (APB2PERIPH_BASE + 0x3400)
#define SPI4                    ((SPI_TypeDef* ) SPI4_BASE)
#define RCC_APB2Periph_SPI4     ((uint32_t)0x00002000)

template <uint32_t spi_n = 0,
          class miso_pin_t = af_pin_t<>,
          class mosi_pin_t = af_pin_t<>,
          class clk_pin_t = af_pin_t<>>
class hw_spi_t
{
    miso_pin_t _miso;
    mosi_pin_t _mosi;
    clk_pin_t  _clk;

public:
    hw_spi_t()
    {
        _miso.pullup();
    }

    constexpr static auto spi_p()
    {
        return reinterpret_cast<SPI_TypeDef* >(spi_n);
    }

    void rcc_config()
    {
        if(spi_p() == SPI1) RCC_APB2PeriphClockCmd(RCC_APB2Periph_SPI1, ENABLE);
        else if(spi_p() == SPI2) RCC_APB1PeriphClockCmd(RCC_APB1Periph_SPI2, ENABLE);
        else if(spi_p() == SPI4) RCC_APB2PeriphClockCmd(RCC_APB2Periph_SPI4, ENABLE);
    }

    void rcc_deinit()
    {
        if(spi_p() == SPI1) RCC_APB2PeriphClockCmd(RCC_APB2Periph_SPI1, DISABLE);
        else if(spi_p() == SPI2) RCC_APB1PeriphClockCmd(RCC_APB1Periph_SPI2, DISABLE);
        else if(spi_p() == SPI4) RCC_APB2PeriphClockCmd(RCC_APB2Periph_SPI4, DISABLE);
    }

    void mode_full_duplex_8t(uint16_t cpol, uint16_t cpha, uint16_t baud_presc)
    {
        SPI_InitTypeDef spi_struct;

        ///rcc_config();
        periph_powerup();
        SPI_StructInit(&spi_struct);

        spi_struct.SPI_Direction = SPI_Direction_2Lines_FullDuplex; //полный дуплекс
        spi_struct.SPI_DataSize = SPI_DataSize_8b; // передаем по 8 бит
        //spi_struct.SPI_CPOL = SPI_CPOL_Low; // Полярность и
        spi_struct.SPI_CPOL = cpol;
        spi_struct.SPI_CPHA = cpha; // фаза тактового сигнала
        spi_struct.SPI_NSS = SPI_NSS_Soft; // Управлять состоянием сигнала NSS программно
        spi_struct.SPI_BaudRatePrescaler = baud_presc; // Предделитель SCK
        spi_struct.SPI_FirstBit = SPI_FirstBit_MSB; // Первым отправляется старший бит
        spi_struct.SPI_Mode = SPI_Mode_Master; // Режим - мастер
        SPI_Init(spi_p(), &spi_struct);
        SPI_Cmd(spi_p(), ENABLE);
    }

    void mode_full_duplex_16t(void)
    {
        SPI_InitTypeDef spi_struct;

        SPI_StructInit(&spi_struct);
        rcc_config();

        spi_struct.SPI_Direction = SPI_Direction_2Lines_FullDuplex; //полный дуплекс
        spi_struct.SPI_DataSize = SPI_DataSize_16b;
        spi_struct.SPI_CPOL = SPI_CPOL_High; // Полярность и
        spi_struct.SPI_CPHA = SPI_CPHA_2Edge; // фаза тактового сигнала
        spi_struct.SPI_NSS = SPI_NSS_Soft; // Управлять состоянием сигнала NSS программно
        spi_struct.SPI_BaudRatePrescaler = SPI_BaudRatePrescaler_16; // Предделитель SCK
        spi_struct.SPI_FirstBit = SPI_FirstBit_MSB; // Первым отправляется старший бит
        spi_struct.SPI_Mode = SPI_Mode_Master; // Режим - мастер
        SPI_Init(spi_p(), &spi_struct);
        SPI_Cmd(spi_p(), ENABLE);
    }

    void start_reading(void){ spi_p()->CR1 |= SPI_CR1_SPE; }

    void disable_periph(){ spi_p()->CR1 &= ~SPI_CR1_SPE; }

    bool wait_rxne(void)
    {
        volatile auto data_tim = 0xffff;

        while (!(spi_p()->SR & SPI_SR_RXNE) && data_tim--);
        if(data_tim == 0) return false;
        else return true;
    }

    void wait_txe(void)
    {
        while(!(spi_p()->SR & SPI_SR_TXE));
    }

    bool wait_busy(void)
    {
        volatile auto timer = 0xffff;

        while((spi_p()->SR & SPI_SR_BSY) && timer--);
        if(timer == 0) return false;
        else return true;
    }

    uint8_t exchange_8t(uint8_t dat = 0)
    {
        spi_p()->DR = dat;
        wait_rxne();
        return static_cast<uint8_t>(spi_p()->DR);
    }


//    template<class type_t = uint8_t>
//    type_t exchange(type_t dat = 0)
//    {
//        spi_p()->DR = (type_t)dat;
//        wait_rxne();
//        return (type_t )spi_p()->DR;
//    }

    void periph_powerup(void)
    {
        rcc_config();
        _clk.pin_mode(GPIO_Mode_AF);
        _miso.pin_mode(GPIO_Mode_AF);
        _mosi.pin_mode(GPIO_Mode_AF);
    }

    void periph_lopwr(void)
    {
        rcc_deinit();
        _clk.pin_mode(GPIO_Mode_AN);
        _miso.pin_mode(GPIO_Mode_AN);
        _mosi.pin_mode(GPIO_Mode_AN);
    }
};

typedef af_pin_t<PORTA, 6, GPIO_AF_SPI1> spi1_miso;
typedef af_pin_t<PORTA, 7, GPIO_AF_SPI1> spi1_mosi;
typedef af_pin_t<PORTA, 5, GPIO_AF_SPI1> spi1_clk;

typedef af_pin_t<PORTB, 14, GPIO_AF_SPI2> spi2_miso;
typedef af_pin_t<PORTB, 15, GPIO_AF_SPI2> spi2_mosi;
typedef af_pin_t<PORTB, 13, GPIO_AF_SPI2> spi2_clk;

typedef af_pin_t<PORTB, 4, GPIO_AF_SPI3> spi3_miso;
typedef af_pin_t<PORTB, 5, GPIO_AF_SPI3> spi3_mosi;
typedef af_pin_t<PORTB, 3, GPIO_AF_SPI3> spi3_clk;

typedef af_pin_t<PORTE, 5, GPIO_AF_SPI4> spi4_miso;
typedef af_pin_t<PORTE, 6, GPIO_AF_SPI4> spi4_mosi;
typedef af_pin_t<PORTE, 2, GPIO_AF_SPI4> spi4_clk;

#endif /* SPI_DRV_H_INCLUDED */
