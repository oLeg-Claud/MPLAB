#pragma once
// Service only. EEPROM 16..27 = errors, 32..62 = battery snapshot.
// Persist intent before CE. Never reissue CE automatically after a reset.
static const uint8_t eraseOffset=28, eraseError=5;
static uint32_t eraseStarted, checkedPages;
static bool verifying;
static uint8_t eraseReason;
static bool eraseMarker(bool set) {
    uint8_t b=set ? 0xa6 : 0xff;
    if(!eep.SaveBytes(eraseOffset,&b,1)) return false;
    uint8_t check=0;
    eep.Read(eraseOffset,&check,1);
    return b==check;
}
static void eraseFailed(uint8_t why) {
    eraseReason=why;
    verifying=false;
    journal.failed=true;
    workData.AppState=eraseError;
}
static void beginCheck() {
    eraseReason=0;
    workData.AppState=APP_CLEAR_RAM;
    eraseStarted=ztsMillis();
    checkedPages=0;
    verifying=false;
}
static void mountStorage() {
    uint8_t b=0;
    eep.Read(eraseOffset,&b,1);
    if(b==0xa6) beginCheck();
    else if(storage.detect()) journal.mount();
    else { journal.failed=true; eraseReason=3; }
}
static bool eraseCommand(const uint8_t* p,uint16_t n) {
    if(p[0]!=(CMD_ERAM_CLEAR)) return false;
    if(n!=7 || memcmp(p+1,"GZ02",4) || zts::crc16(p,n) || active ||
       (workData.AppState!=APP_IDLE && workData.AppState!=eraseError)) return true;
    TestModeTimer=0;
    StandBy(true);
    checkedPages=0;
    // Do not set a persistent erase marker for an unknown/protected chip.
    if(!storage.detect()) { eraseFailed(3); return true; }
    const uint8_t pre=storage.preflight();
    if(pre) { eraseFailed(pre); return true; }
    if(!eraseMarker(true)) { eraseFailed(1); return true; }
    const uint8_t why=storage.beginErase();
    if(why) eraseFailed(why);
    else beginCheck();
    return true;
}
static void serviceErase() {
    if(workData.AppState!=APP_CLEAR_RAM) return;
    if(!verifying) {
        if(ztsMillis()-eraseStarted>storage.eraseTimeout()) { eraseFailed(7); return; }
        if(storage.status()&1) return;
        if(!storage.detect() || (storage.status()&3)) { eraseFailed(8); return; }
        verifying=true;
    }
    // One page per loop leaves UART service available throughout verification.
    if(!storage.blank(checkedPages++)) { eraseFailed(9); return; }
    if(checkedPages==storage.Pages) {
        verifying=false;
        if(!storage.identified() || !journal.mount() || journal.next ||
           !eraseMarker(false)) { eraseFailed(10); return; }
        workData.AppState=APP_IDLE;
        workData.time=0;
    }
}
// Extended 37 0D 46 4C + CRC, without waking the sensors.
static bool flashDiagnostic(uint16_t len) {
    if(len!=6 || Com.buf[0]!=(CMD_WORK) || (Com.buf[1]!=13 && Com.buf[1]!=17) ||
       Com.buf[2]!=0x46 || Com.buf[3]!=0x4c || (active && Com.buf[1]!=17)) return false;
    const uint8_t size=Com.buf[1];
    uint8_t d[17]={workData.AppState,eraseReason};
    d[2]=storage.status();
    uint32_t id=(d[2]&1)?storage.jedec:storage.chipId();
    d[3]=uint8_t(id>>16); d[4]=uint8_t(id>>8); d[5]=uint8_t(id);
    eep.Read(eraseOffset,d+6,1);
    memcpy(d+7,&checkedPages,4);
    d[11]='F'; d[12]='L';
    const uint32_t pages=storage.Pages;
    memcpy(d+13,&pages,4);
    Com.CRCSend(d,size);
    return true;
}
