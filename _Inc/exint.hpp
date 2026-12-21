#pragma once

#include <avr/io.h>
#include <tools.h> 
#include <getarg.h>

// Шаблон класса для инициализации внешнего прерывания
// port: 0 = PORTA, 1 = PORTB, 2 = PORTC, 3 = PORTD, 4 = PORTE, 5 = PORTF
// bit: 0..7 (номер пина)
// mode: Режим триггера (значения из PORT_ISC_t, например PORT_ISC_FALLING_gc)
template <uint8_t port, uint8_t bit, uint8_t mode>
class exint_t
{
    // Вычисляем адрес структуры PORT_t по номеру порта
    // У AVR-Dx порты идут с шагом 0x20, начиная с PORTA (0x0400)
    #define EX_PORT (*(PORT_t*) (0x0400 + 0x20 * port))

private:
    // Вспомогательный метод для получения указателя на регистр PINxCTRL конкретного пина
    INLN volatile uint8_t* getPinCtrlReg(void)
    {
        // Регистры PIN0CTRL..PIN7CTRL идут сразу за основными регистрами порта, 
        // смещение от начала структуры PORT_t составляет 0x10.
        return ((volatile uint8_t*)&EX_PORT + 0x10 + bit);
    }

public:
    // Конструктор: настраивает пин на вход и включает прерывание
    exint_t(void)
    {
        // 1. Настраиваем пин как вход
        EX_PORT.DIRCLR = (1 << bit);

        // 2. Сбрасываем старый флаг прерывания, если он был взведен (записью 1)
        EX_PORT.INTFLAGS = (1 << bit);

        // 3. Записываем режим триггера (конфигурация прерывания) в регистр PINxCTRL
        // Очищаем биты ISC (Input/Sense Configuration) и записываем новые, 
        // сохраняя другие настройки (например, Pull-up, если они были настроены ранее)
        volatile uint8_t* pinCtrl = getPinCtrlReg();
        *pinCtrl = (*pinCtrl & ~PORT_ISC_gm) | mode;
    }

INLN bool fire(void)
{
    if (EX_PORT.INTFLAGS & (1 << bit))
    {
        EX_PORT.INTFLAGS = (1 << bit); // Сбрасываем флаг сразу аппаратным способом
        return true;
    }
    return false;
}    
    // Включение прерывания (если было временно выключено)
    INLN void enable(void)
    {
        volatile uint8_t* pinCtrl = getPinCtrlReg();
        *pinCtrl = (*pinCtrl & ~PORT_ISC_gm) | mode;
    }

    // Выключение прерывания (перевод в состояние INTDISABLE)
    INLN void disable(void)
    {
        volatile uint8_t* pinCtrl = getPinCtrlReg();
        *pinCtrl = (*pinCtrl & ~PORT_ISC_gm) | PORT_ISC_INTDISABLE_gc;
    }

    // Сброс флага прерывания вручную (полезно внутри ISR)
    INLN void clearFlag(void)
    {
        EX_PORT.INTFLAGS = (1 << bit);
    }

    // Проверка, взведен ли флаг прерывания
    INLN bool isFlagAsserted(void)
    {
        return (EX_PORT.INTFLAGS & (1 << bit));
    }

    #undef EX_PORT // Освобождаем макрос во избежание конфликтов
};
