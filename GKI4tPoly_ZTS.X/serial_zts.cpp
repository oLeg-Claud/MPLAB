#include <avr/io.h>
#include <avr/interrupt.h>
#include <usarts.hpp>
usart_t<2,USEUSART2> serial2;
usart_t<3,USEUSART3> serial3;

extern uint32_t ztsMillis();
volatile uint32_t ztsFirstByte;
ISR(USART2_RXC_vect) {
    if (!serial2.cnt) ztsFirstByte = ztsMillis();
    serial2._rxc();
}
ISR(USART2_TXC_vect) { serial2._txc(); }
extern bool captureBoot(const uint8_t*,uint16_t);
ISR(TCB0_INT_vect) {
    serial2._timOut();
    if(serial2.Count==7 && captureBoot(serial2.buf,serial2.Count))
        serial2.checkReadyRxD(); // dedicated boot latch owns this frame
}
