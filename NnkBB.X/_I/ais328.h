/*header file for ais328 */
#include <mega644p.h>
//
#define set_sout PORTB.5 = 1
#define clr_sout PORTB.5 = 0
#define sin PINB.6
#define on_cs PORTB.7 = 0
#define off_cs PORTB.7 = 1
#define set_ssck PORTD.4 = 1
#define clr_ssck PORTD.4 = 0
//
#define adr_XL 0xEC
#define adr_YL 0xE8 //0xEA
#define adr_ZL 0xEA //0xE8
//
void InitAIS328(void);
void SumAxisAIS328(void);
//
