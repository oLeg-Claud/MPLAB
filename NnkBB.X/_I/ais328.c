/*  nterface with AIS328 */

#include <mega644p.h>
#include <ais328.h>
//
volatile int acc16;
volatile long cnl[37];//Ax,Ay,Az;
//
/*софтварная запись в регистр акселерометра */
void wrSPI(char bt)
{
 char i;
 for (i = 0;i<8;i++)
 {
  clr_ssck;
  if (bt & 0x80) set_sout;
   else clr_sout;
  set_ssck;
  bt<<=1;
 }
 clr_ssck;
}
/*софтварное чтение регистра акселерометра */
void rd16_SPI(void)
{
 char i;
 acc16 = 0;
 for (i = 0;i < 16;i++)
 {
   acc16<<=1;         //000000x0
   clr_ssck;
   if (sin) acc16++;
   set_ssck;
 }
 clr_ssck;
}
/*инициализация акселерометра */
void InitAIS328(void)
{
 on_cs;
 wrSPI(0x20);
 wrSPI(0x27);//0x27
 off_cs;
 on_cs;
 wrSPI(0x23);
 wrSPI(0x40);
 off_cs;}
/*чтение оси акселерометра */
int dataAIS328(char adr)
{
 on_cs;
 wrSPI(adr);
 rd16_SPI();// read result 
 off_cs;
 return acc16;
}
/*read all axis AIS328 */
void SumAxisAIS328(void)
{
 cnl[34]+=dataAIS328(adr_XL);
 cnl[35]+=dataAIS328(adr_YL);
 cnl[36]+=dataAIS328(adr_ZL);
}