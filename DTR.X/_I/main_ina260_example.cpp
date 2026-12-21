// Target: AVR128DB48, AVR-GCC (-mmcu=avr128db48).
// Frame period: 2.097152 s, using the Clock API from the supplied main.cpp.
// Requires the existing project headers: clock.hpp, tools.h, getarg.h, twi_im.hpp.
// F_CPU and clock/pin setup must match the actual AVR128 board.
#include <avr/io.h>
#include <avr/interrupt.h>
#include <clock.hpp>

#define INA260 I2C0, 0 // TWI0, default route: PA2=SDA, PA3=SCL.
#include "INA260_im.hpp"

INST_CLOCK;
INSTATCE_INA260C(INA260);

static ina260data_t measurement;
static bool resultHandled = false;

int main(void)
{
    sei();
    ina260c::Start();
    while (1)
    {
        ina260c::TWIHandler();
        if (Clock.checkReadyTik()) // Real project tick: approximately 70 ms.
            ina260c::DelayHandler();

        if (ina260c::Ready() && !resultHandled)
        {
            ina260c::ReadData(&measurement);
            resultHandled = true;
            if (measurement.valid && measurement.error == INA260_ERROR_NONE)
            {
                // measurement.I: signed mA; measurement.V: volts.
                // measurement.lCurrentReady: whole signed mA (int32_t).
                // measurement.lVoltageReady: V * 10, like the old driver.
                // Use or copy the result into your application's data here.
            }
            else
            {
                // Report measurement.error; do not use I/V as fresh data.
            }
        }
        if (Clock.checkReady2Sec())
        {
            // This project event is a frame tick: 2.097152 s, not exactly 2 s.
            // A complete pair can exceed a frame with ADC tolerances/polling.
            // Start() refuses to interrupt an unfinished measurement.
            if (ina260c::Start()) resultHandled = false;
        }
    }
}
