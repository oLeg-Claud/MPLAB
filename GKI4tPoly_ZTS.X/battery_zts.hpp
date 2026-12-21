#pragma once
// Included after the board objects. Battery metering uses the fixed TCA0
// service clock, never the age-adjusted measurement schedule.
static float batteryAh;
static uint16_t batteryCycles;
static bool haveCapacity;
typedef char chargeLayout[sizeof(charge_eep_t)==sizeof(ltc2942data_t) && sizeof(ltc2942data_t)==22?1:-1];
typedef char savedLayout[sizeof(eep_save_state_and_charge_t)==31?1:-1];

typedef char serviceLayout[sizeof(WorkData_t)==115?1:-1];

static bool meterBusy() {
    return ltc2942c::AllData.StateSetC || ltc2942c::AllData.StateGetC;
}
static void setCapacity(float ah) {
    haveCapacity=isfinite(ah) && ah>0;
    // Avoid division by zero in the legacy driver on a blank EEPROM.
    batteryAh=haveCapacity ? ah : 1.0f;
}
static void initBattery() {
    ltc2942c::AllData.twi.CallbackRegister(ltc2942c::I2CErr);
    setCapacity(eep_batt_volum.volum);
    float used=eep_kadr_charge.charge.AccCharge;
    // Guard the legacy Ah -> uint32_t conversion (0.085 / 128 mAh per count).
    if(!isfinite(used) || used<0 || used>=4294967296.0f*(0.085f/128000.0f)) used=0;
    ltc2942c::AllData.pdata.AccCharge=used;
    workData.charge.AccCharge=used;
    ltc2942c::Set(&used);
}
static void updateCharge() {
    if(meterBusy()) return;
    const ltc2942data_t &d=ltc2942c::AllData.pdata;
    // Keep the existing 0x37 service layout (float degrees C).
    charge_t &c=workData.charge;
    c.status=d.status;
    c.AccCharge=d.AccCharge;
    c.remainCh=d.remainCharge;
    c.procent=d.proc;
    c.HoursLleft=d.HoursLleft;
    c.T=d.T*0.1f;
    c.V=d.V;
    c.I=d.I;
    if(!haveCapacity) {
        workData.charge.remainCh=0;
        workData.charge.procent=0;
        workData.charge.HoursLleft=0;
    }
}
static bool saveBattery() {
    updateCharge();
    eep_save_state_and_charge_t saved;
    saved.kadr.AppState=workData.AppState;
    saved.kadr.kadr=workData.time;
    saved.kadr.rtc=workData.rtc;
    const charge_t &c=workData.charge;
    saved.charge.status=c.status;
    saved.charge.AccCharge=c.AccCharge;
    saved.charge.remainCh=c.remainCh;
    saved.charge.procent=c.procent;
    saved.charge.HoursLleft=c.HoursLleft;
    saved.charge.T=int16_t(roundf(c.T*10.0f));
    saved.charge.V=c.V;
    saved.charge.I=c.I;
    return eep.Save(EEP_OFFSET_KADR_CHARGE,&saved,sizeof saved);
}
static void batteryService() {
    if(active && ++batteryCycles>=EEP_UPDATE_KADRS && saveBattery())
        batteryCycles=0;
    if(!meterBusy()) {
        ltc2942data_t previous;
        ltc2942c::Get(&previous,&batteryAh);
    }
}

static bool stopPacket(const uint8_t *p,uint16_t n) {
    // Broadcast F5 + signed wait_time + optional RTC + CRC16.
    return (n==7 || n==11) && p[0]==CMD_TIME_SYNC &&
           !(p[1]|p[2]|p[3]|p[4]) && !zts::crc16(p,n);
}
static void stopSession() {
    const bool wasActive=active;
    wdt_disable();
    TCA0.SINGLE.INTCTRL &= ~TCA_SINGLE_CMP1_bm;
    phaseWake=false;
    TestModeTimer=0;
    workData.AppState=APP_IDLE;
    // Flush the last partial page before releasing BATON.
    if(wasActive) {
        journal.close();
        linkZts=zts::Link();
        saveBattery();
    }
    active=false;
    accReady=magReady=completeWindow=false;
    AdcWakeUp=false;
    WdrADC=0;
    StandBy(true); // release BATON only after all writes
}

#include "erase_zts.hpp"
static bool startSession() {
    if(!journal.canOpen()) return false;
    const bool firstHeader=journal.next==0;
    if(firstHeader && !reserveFirstHeader()) return false;
    zts::Header h={};
    fillHeader(h);
    if(!journal.open(h)) return false;
    if(firstHeader && !acknowledgeFirstHeader()) return false;
    batteryCycles=0;
    active=true;
    gammaWindow.started=false;
    TestModeTimer=0;
    workData.AppState=APP_WORK;
    workData.time=0;
    completeWindow=accReady=magReady=false;
    WakeUp();
    wdt_enable(WDTO_N);
    saveBattery();
    return true;
}

static bool consumeRunCommand(uint16_t len) {
    // Also handle a packet dispatched directly, ahead of ALL mode filters.
    if(Com.buf[0]==(CMD_BOOT)) {
        if(captureBoot(Com.buf,len)) serviceBoot();
        return true;
    }
    if(flashDiagnostic(len) || eraseCommand(Com.buf,len)) return true;
    if(workData.AppState==eraseError) {
        if(Com.buf[0]==(CMD_INFO)) return false;
        if(Com.buf[0]==(CMD_ERAM) && storage.ready()) return false;
    }
    if(workData.AppState==APP_CLEAR_RAM || workData.AppState==eraseError)
        return !(len==4 && Com.buf[0]==(CMD_WORK) && Com.buf[1]==5);
    if(Com.buf[0]==CMD_TIME_SYNC) {
        if(stopPacket(Com.buf,len)) stopSession();
        return true;
    }
    if(Com.buf[0]==0x3b) {
        zts::Request req;
        if(!zts::parse(Com.buf,len,req)) return true;
        // RXC occurs at the end of the first character (80 us).
        uint32_t t;
        if(Clock.HiSpeedReady) return true;
        ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { t=ztsFirstByte; }
        const bool first=!active;
        if(first) batOn.On();
        zts::Response rsp=linkZts.receive(req,t,journal.status(),journal.session,journal.percent());
        memcpy(Com.buf,&rsp,sizeof rsp);
        Com.startTxD(sizeof rsp);
        const uint32_t now=ticksNow();
        const uint32_t firstTick=now-((ztsMillis()-t)*125UL/16);
        if(first) {
            if(!startSession()) {
                // Retain communication long enough to return the failure status.
                TestModeTimer=5;
                return true;
            }
            phase.start(firstTick,t);
        } else {
            phase.observe(now,t,rsp.age,!clockFault && (rsp.status&zts::Valid) &&
                          !(rsp.status&(zts::Warm|zts::NoAge|zts::Repeat)),firstTick);
        }
        armPhase();
        return true;
    }
    if(active && Com.buf[0]!=(CMD_WORK) && Com.buf[0]!=(CMD_INFO)) return true;
    return false;
}
