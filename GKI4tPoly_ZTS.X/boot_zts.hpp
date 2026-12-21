#pragma once
// BootAVR128 checks EEPROM[0] before jumping to the application.
// Capture a complete service packet at UART timeout, before RX buffer reuse.
// No sector operations, battery snapshot or session close on this path.
static volatile uint8_t bootTicks;

bool captureBoot(const uint8_t* p,uint16_t n) {
    if(n!=7 || p[0]!=(CMD_BOOT) || p[1]!=0x78 || p[2]!=0x56 ||
       p[3]!=0x34 || p[4]!=0x12 || zts::crc16(p,n)) return false;
    if(!bootTicks) bootTicks=4;
    return true;
}

static void serviceBoot() {
    if(!bootTicks) return;
    ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
        // Never interrupt a calibration or charge write with another NVM command.
        if(!bootTicks || !bootNvmReady()) return;
        bootTicks=0;
        for(uint8_t attempt=0;attempt<3;++attempt) {
            uint8_t flag=0;
            if(!eep.SaveBytes(0,&flag,1)) continue;
            if(bootFlag()==0) {
                bootReset();
                return;
            }
        }
        // If the flag cannot be set, leave UART operational for a new request.
    }
}

// Main normally runs first. TCA0 gives a second path when a peripheral
// stalls the foreground with interrupts enabled (4 overflows, ~98..131 ms).
static void bootTimerTick() {
    if(bootTicks>1) --bootTicks;
    else if(bootTicks) serviceBoot();
}
