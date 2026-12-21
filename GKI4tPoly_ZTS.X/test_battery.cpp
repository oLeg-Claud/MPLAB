#include "zts.hpp"
#include "phase_zts.hpp"
#include <cassert>
#include <initializer_list>
#include <array>
#include <cstdio>
#define __attribute__(x)
#pragma pack(push,1)
#include "_I/DataRtc.h"
using namespace adxl356gk_v2;
struct ltc2942data_t {
    uint8_t status; float AccCharge,remainCharge; uint8_t proc;
    uint16_t HoursLleft; int16_t T; float V,I;
};
#pragma pack(pop)
#undef __attribute__
static_assert(sizeof(WorkData_t)==115,"legacy service response");
enum { APP_IDLE=4, APP_WORK=3, APP_CLEAR_RAM=1, CMD_ERAM_CLEAR=0x3a, CMD_BOOT=0x38, CMD_ERAM=0x31, CMD_TIME_SYNC=0xf5, CMD_INFO=0x32, CMD_WORK=0x37,
    EEP_UPDATE_KADRS=900, EEP_OFFSET_KADR_CHARGE=32, WDTO_N=1, TCA_SINGLE_CMP1_bm=32 };
static bool active,phaseWake,accReady,magReady,completeWindow,AdcWakeUp,clockFault,powered;
static uint8_t TestModeTimer;
static uint16_t WdrADC;
static WorkData_t workData;
static eep_save_state_and_charge_t eep_kadr_charge;
static eep_batt_volum_t eep_batt_volum;
struct {bool on;void On(){on=true;}} batOn;
struct {
    uint8_t marker=255,boot=255;
    unsigned bootWrites=0,reject=0,mismatch=0;
    bool failMarkerAck=false;
    bool SaveBytes(unsigned a,uint8_t* b,unsigned n){
        if(!a) {
            assert(n==1 && !*b);++bootWrites;
            if(reject){--reject;return false;}
            if(mismatch){--mismatch;return true;}
            boot=*b;return true;
        }
        assert(a==28 && n==1);
        if(failMarkerAck && *b==255)return false;
        marker=*b;return true;
    }
    void Read(unsigned a,uint8_t* b,unsigned n){assert(a==28 && n==1);*b=marker;}
    unsigned writes;bool Save(unsigned addr,void *p,unsigned n){
    assert(batOn.on && addr==32 && n==31); ++writes; memcpy(&eep_kadr_charge,p,n);return true;
}} eep;
namespace ltc2942c {
    struct {bool StateSetC,StateGetC;ltc2942data_t pdata;
        struct {void CallbackRegister(void(*)()){}} twi;} AllData;
    static float restored; static unsigned reads;
    void I2CErr(){}
    void Set(float *v){restored=*v;}
    void Get(void*,float *v){assert(*v>0);++reads;}
}
struct {struct {int INTCTRL;} SINGLE;} TCA0;
static zts::Link linkZts;
static zts::Phase phase;
static zts::Gamma gammaWindow;
struct {bool HiSpeedReady;} Clock;
struct {uint8_t buf[100];unsigned sent;void CRCSend(uint8_t *d,unsigned n){assert(n==13 || n==17);memcpy(buf+1,d,n);} void startTxD(unsigned n){
    assert(n==69 && batOn.on && !zts::crc16(buf,69)); ++sent;
}} Com;
static uint32_t ztsFirstByte;
static uint32_t ztsMillis(){return ztsFirstByte;}
static uint32_t ticksNow(){return ztsFirstByte*125/16;}
static void armPhase(){TCA0.SINGLE.INTCTRL|=32;}
static void WakeUp(){assert(batOn.on);powered=true;}
static void StandBy(bool stop){
    assert(stop);
    if(batOn.on) assert(eep_kadr_charge.kadr.AppState==APP_IDLE);
    powered=batOn.on=false;
}
static void wdt_enable(int){}
static void wdt_disable(){}
#define ATOMIC_BLOCK(x) if(true)
struct Memory {
    enum { Pages=32 };
    uint8_t pages[Pages][256];
    Memory(){memset(pages,255,sizeof pages);}
    bool busy=false, allow=true,known=true,dropProgram=false;
    uint32_t jedec=0xc22019;
    bool detect(){return known && !busy;}
    uint8_t preflight(){return known?0:3;}
    uint32_t eraseTimeout(){return jedec==0xc8471a?520000UL:160000UL;}
    unsigned starts=0;
    uint32_t chipId(){return 0xc22019;}
    uint8_t beginErase(){++starts;busy=allow;return allow?0:6;}
    bool identified(){return true;}
    uint8_t status(){return busy?1:0;}
    bool ready(){return !busy;}
    bool blank(unsigned n){for(auto b:pages[n])if(b!=255)return false;return true;}
    bool blankChecked(unsigned n,bool& empty){if(!known || busy || n>=Pages)return false;empty=blank(n);return true;}
    bool readChecked(unsigned n,void* p,uint16_t size,uint8_t off=0){
        if(!known || busy || n*256+off+size>sizeof pages)return false;
        read(n,p,size,off);return true;
    }
    bool program(unsigned n,const void *p,uint16_t size){
        if(dropProgram)return false;
        assert(batOn.on && blank(n));memcpy(pages[n],p,size);return true;
    }
    void read(unsigned n,void*p,uint16_t size,uint8_t off=0){assert(n*256+off+size<=sizeof pages);memcpy(p,&pages[n][off],size);}
} flash;
static Memory& storage=flash;
zts::Journal<Memory> journal(flash);
static void fillHeader(zts::Header &h){h.ms=ztsMillis();}
static bool nvmReady=true;
static unsigned resets;
static bool bootNvmReady(){return nvmReady;}
static uint8_t bootFlag(){return eep.boot;}
static void bootReset(){assert(!eep.boot); ++resets;}
#include "boot_zts.hpp"
#include "battery_zts.hpp"

static void seal(uint8_t *p,uint16_t n){
    uint16_t crc=zts::crc16(p,n-2);memcpy(p+n-2,&crc,2);
}
static void sendStop(uint16_t n,uint32_t wait,bool bad=false){
    memset(Com.buf,0,sizeof Com.buf);
    Com.buf[0]=0xf5; memcpy(Com.buf+1,&wait,4);
    if(n==11) Com.buf[5]=77;
    seal(Com.buf,n); if(bad)Com.buf[n-1]^=1;
    assert(consumeRunCommand(n));
}
static zts::Response request(uint32_t t,uint32_t remote,bool bad=false){
    zts::Request q={};q.cmd=59;q.version=1;q.format=13;q.requestMs=remote;
    q.flags=3;q.frame=1;q.spMs=0;
    memcpy(Com.buf,&q,17);seal(Com.buf,17);if(bad)Com.buf[16]^=1;
    ztsFirstByte=t;assert(consumeRunCommand(17));
    zts::Response a={};memcpy(&a,Com.buf,69);return a;
}
static void testBoot(){
    const uint8_t cmd[]={0x38,0x78,0x56,0x34,0x12,0xeb,0xb8};
    for(unsigned i=0;i<56;++i){
        memcpy(Com.buf,cmd,7);
        Com.buf[i/8]^=uint8_t(1u<<(i%8));
        assert(!captureBoot(Com.buf,7));
    }
    memcpy(Com.buf,cmd,7); Com.buf[1]=0;seal(Com.buf,7);
    assert(consumeRunCommand(7) && !bootTicks && !resets);
    assert(!captureBoot(cmd,6) && !captureBoot(cmd,8));
    for(unsigned state=0;state<6;++state) for(unsigned flags=0;flags<16;++flags){
        workData.AppState=uint8_t(state);
        active=flags&1;verifying=flags&2;storage.busy=flags&4;journal.failed=flags&8;
        eep.marker=0xa6;eep.boot=255;
        unsigned before=resets;
        memcpy(Com.buf,cmd,7);
        assert(consumeRunCommand(7) && resets==before+1 && !bootTicks);
        eep.boot=255;
        assert(captureBoot(Com.buf,7));
        memset(Com.buf,0,sizeof Com.buf);
        serviceBoot();
        assert(resets==before+2 && eep.marker==0xa6 && !storage.starts && !eep.writes);
    }
    eep.boot=255;
    const unsigned before=resets;
    assert(captureBoot(cmd,7));
    nvmReady=false;
    serviceBoot();
    for(int i=0;i<8;++i)bootTimerTick();
    assert(bootTicks && resets==before && eep.boot==255);
    nvmReady=true;eep.reject=1;eep.mismatch=1;
    bootTimerTick();
    assert(resets==before+1 && !bootTicks);
    eep.boot=255;eep.mismatch=3;
    assert(captureBoot(cmd,7));
    serviceBoot();
    assert(!bootTicks && resets==before+1);
    assert(captureBoot(cmd,7));
    for(int i=0;i<4;++i)bootTimerTick();
    assert(!bootTicks && resets==before+2);
    active=verifying=storage.busy=journal.failed=false;
    eep.marker=eep.boot=255;
    puts("PASS boot priority: 96 states/flags, RX reuse, timer fallback, NVM busy, write/verify faults, invalid packets");
}
int main(){
    testBoot();
    workData.AppState=APP_IDLE;
    mountStorage(); assert(journal.failed && !journal.canOpen());
    eep_kadr_charge.kadr.AppState=APP_IDLE;
    const auto empty=request(1,0);
    assert((empty.status&zts::Error) && !active && workData.AppState==APP_IDLE && !eep.writes);
    StandBy(true); Com.sent=0; linkZts=zts::Link();
    auto commission=[](){
        memcpy(Com.buf,":GZ02",5); seal(Com.buf,7);
        assert(consumeRunCommand(7) && workData.AppState==APP_CLEAR_RAM);
        storage.busy=false;
        memset(storage.pages,255,sizeof storage.pages);
        for(unsigned i=0;i<storage.Pages;++i)serviceErase();
        assert(workData.AppState==APP_IDLE && journal.canOpen() && !journal.next);
        assert(eep.marker==EmptyAuthorized);
    };
    auto silence=[](){
        StandBy(true); Com.sent=0; linkZts=zts::Link();
    };
    commission();
    const unsigned erases=storage.starts;
    mountStorage(); // The verified marker survives reset, and no further erase is issued.
    assert(journal.canOpen() && eep.marker==EmptyAuthorized && storage.starts==erases);
    storage.dropProgram=true;
    request(2,0);
    assert(journal.failed && !active && workData.AppState==APP_IDLE && !eep.writes);
    assert(eep.marker==FirstHeaderPending);
    storage.dropProgram=false;
    mountStorage(); // A missing header after reservation does NOT allow repeat programming.
    assert(journal.failed && !journal.canOpen() && eep.marker==FirstHeaderPending);
    for(unsigned retry=0;retry<3;++retry) {
        const auto rsp=request(3+retry,0);
        assert((rsp.status&zts::Error) && !active && !journal.next && !eep.writes);
    }
    assert(storage.starts==erases);
    silence();
    commission();
    eep.failMarkerAck=true;
    request(10,0);
    assert(!active && workData.AppState==eraseError && eep.marker==FirstHeaderPending);
    assert(!memcmp(storage.pages[0],"GZ02",4) && !eep.writes);
    std::array<uint8_t,256> saved;
    memcpy(saved.data(),storage.pages[0],saved.size());
    eep.failMarkerAck=false;
    workData.AppState=APP_IDLE;
    mountStorage(); // A proven header lets reboot retire the marker, without erasing it.
    assert(journal.canOpen() && journal.next==1 && eep.marker==NoMarker);
    assert(!memcmp(saved.data(),storage.pages[0],saved.size()));
    silence();
    commission();
    storage.starts=0;
    puts("PASS explicit erased authorization across reset, no retry after failed header, good pending header preserved");
    eep_batt_volum.volum=NAN;eep_kadr_charge.charge.AccCharge=NAN;
    initBattery(); assert(!haveCapacity && ltc2942c::restored==0);
    eep_batt_volum.volum=10;eep_kadr_charge.charge.AccCharge=2;
    initBattery();assert(haveCapacity && ltc2942c::restored==2);
    request(0,0,true);Com.buf[0]=0x37;assert(!consumeRunCommand(4));
    assert(!active && !batOn.on && !Com.sent && !journal.next);
    auto first=request(100,2000);
    assert((first.status&zts::Warm) && !first.session && !first.sample);
    assert(active && batOn.on && powered && journal.session==1 && eep.writes==1);
    Com.buf[0]=0x31;assert(consumeRunCommand(11));
    for(auto n:{6,8,9,10,12}) sendStop(uint16_t(n),0);
    for(auto w:{1u,256u,65536u,16777216u,0xffffffffu})sendStop(7,w);
    sendStop(7,0,true);
    assert(active && batOn.on && journal.session==1);
    for(unsigned i=1;i<=12;++i){
        assert(phase.advance(phase.due())==zts::Phase::Acc);
        assert(phase.advance(phase.due())==zts::Phase::Mag);
        assert(phase.advance(phase.due())==zts::Phase::Finish);
        zts::Record r={};r.sample=i;r.ms=100+2097*i;
        linkZts.stamp(r);assert(bool(r.quality&zts::PollOk)==(i<=2));
        assert(journal.append(r));
        linkZts.latest.number=i;linkZts.latest.ms=r.ms;linkZts.latest.valid=true;
    }
    auto resumed=request(25300,0);
    assert(resumed.session==1 && resumed.sample==12 && journal.next==4);
    auto &v=ltc2942c::AllData.pdata;
    v.T=-123;v.V=3.6f;v.I=8;v.AccCharge=2.5f;v.remainCharge=7.5f;v.proc=75;
    for(unsigned i=0;i<900;++i)batteryService();
    assert(eep.writes==2 && ltc2942c::reads==900 && fabs(workData.charge.T+12.3f)<0.001f);
    assert(eep_kadr_charge.charge.T==-123 && eep_kadr_charge.charge.V==3.6f);
    sendStop(7,0);
    assert(!active && !powered && !batOn.on && !journal.session && !TCA0.SINGLE.INTCTRL);
    assert(eep.writes==3 && eep_kadr_charge.charge.AccCharge==2.5f);
    sendStop(7,0);assert(eep.writes==3);
    Com.buf[0]=0x31;assert(!consumeRunCommand(11));
    auto again=request(30000,1);
    assert(!again.sample && !again.session && journal.session==2 && journal.next==6);
    sendStop(11,0);assert(!active && !batOn.on);
    zts::Journal<Memory> reboot(flash);
    assert(reboot.mount() && reboot.next==6);
    zts::Record tail={};
    flash.read(4,&tail,sizeof tail,68);
    assert(reboot.validPage(tail) && tail.session==1 && tail.sample==12);
    assert(!reboot.append(tail));
    assert(eep_kadr_charge.charge.AccCharge==2.5f);
    initBattery();
    assert(ltc2942c::restored==2.5f);
    request(40000,2);
    assert(journal.session==3 && journal.next==7);
    ltc2942c::AllData.StateGetC=true;
    ltc2942c::AllData.pdata.AccCharge=0;
    sendStop(7,0);
    assert(!active && !powered && eep_kadr_charge.charge.AccCharge==2.5f);
    auto erase=[](bool corrupt=false){
        memcpy(Com.buf,":GZ02",5);
        seal(Com.buf,7);
        if(corrupt) ++Com.buf[6];
        assert(consumeRunCommand(7));
    };
    erase(true);assert(!storage.starts);
    request(42000,100);erase();assert(!storage.starts && active);
    sendStop(7,0);
    storage.known=false;erase();
    assert(!storage.starts && eep.marker==255 && eraseReason==3);
    storage.known=true;workData.AppState=APP_IDLE;
    Com.buf[0]=0x37;Com.buf[1]=17;Com.buf[2]=70;Com.buf[3]=76;
    assert(consumeRunCommand(6) && Com.buf[14]==32 && Com.buf[15]==0 && Com.buf[16]==0 && Com.buf[17]==0);
    request(43000,100);assert(!active && journal.failed);
    erase();assert(storage.starts==1 && workData.AppState==1 && eep.marker==0xa6);
    erase();sendStop(7,0);request(43000,100);
    assert(!active && storage.starts==1 && workData.AppState==1);
    Com.buf[0]=0x31;assert(consumeRunCommand(11));
    Com.buf[0]=0x37;Com.buf[1]=5;assert(!consumeRunCommand(4));
    mountStorage(); serviceErase(); assert(workData.AppState==1);
    storage.busy=false;serviceErase();assert(workData.AppState==5);
    erase();ztsFirstByte+=160001;serviceErase();assert(workData.AppState==5);
    storage.busy=false;storage.allow=false;erase();assert(workData.AppState==5 && eraseReason==6);
    Com.buf[0]=0x38;assert(consumeRunCommand(7) && !bootTicks);
    Com.buf[0]=0x31;assert(!consumeRunCommand(11));
    Com.buf[0]=0x37;Com.buf[1]=13;Com.buf[2]=70;Com.buf[3]=76;
    assert(consumeRunCommand(6) && Com.buf[1]==5 && Com.buf[2]==6 && Com.buf[4]==0xc2);
    assert(storage.starts==3);
    storage.allow=true;erase();assert(workData.AppState==1);
    storage.busy=false; memset(storage.pages,255,sizeof storage.pages);
    storage.pages[17][127]=0;
    for(int i=0;i<32;++i)serviceErase();
    assert(workData.AppState==5 && eep.marker==0xa6);
    erase();storage.pages[17][127]=255;storage.busy=false;
    serviceErase();mountStorage();
    for(int i=0;i<32;++i)serviceErase();
    assert(workData.AppState==4 && eep.marker==EmptyAuthorized && !journal.failed && !journal.next);
    request(250000,0);assert(journal.session==1);sendStop(7,0);
    storage.jedec=0xc8471a; erase();
    ztsFirstByte+=500000;serviceErase();assert(workData.AppState==APP_CLEAR_RAM);
    ztsFirstByte+=20001;serviceErase();assert(workData.AppState==5 && eraseReason==7);
    puts("PASS erase guard, busy, 37, timeout, reset, nonblank verification, session restart");
    puts("PASS battery, F5, offline measurements, session resume/restart and legacy temperature");
}
