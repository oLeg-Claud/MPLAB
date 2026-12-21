#pragma once
#include <stdint.h>

namespace zts {
// TCA0 runs continuously at 128 us/tick. Only measurement deadlines move.
// Unsigned subtraction is intentional (32-bit tick and ms wrap).
struct Phase {
    enum { Period=16384, Target=30, MaxShift=64 }; // 2097.152 ms, +/-8.192 ms
    enum Step { Idle, Acc, Mag, Finish };
    uint32_t finish, lastPoll;
    Step next;
    int16_t pending;
    bool adjusted,finishedAdjusted;

    void start(uint32_t firstTick,uint32_t firstMs) {
        // Reserve 4 ms for angle computation. Discard the first partial window.
        finish=firstTick+Period-266;
        lastPoll=firstMs;
        next=Acc;
        pending=0;
        adjusted=finishedAdjusted=false;
    }
    uint32_t due() const {
        return finish-(next==Acc ? 512 : next==Mag ? 256 : 0);
    }
    Step advance(uint32_t now) {
        if(int32_t(now-due())<0) return Idle;
        Step s=next;
        if(s==Acc) next=Mag;
        else if(s==Mag) next=Finish;
        else {
            finishedAdjusted=adjusted;
            adjusted=pending>MaxShift || pending< -MaxShift;
            finish+=Period+pending;
            pending=0;
            next=Acc;
        }
        return s;
    }
    void observe(uint32_t now,uint32_t ms,uint16_t age,bool valid,uint32_t firstTick) {
        uint32_t dt=ms-lastPoll;
        lastPoll=ms;
        if(!valid || dt<2065 || age>2130) return;
        // A pause is not necessarily an integer number of cycles. Aim the
        // next publication at the next request, without rewriting the past.
        if(dt>3000 && (age<24 || age>36)) {
            const uint32_t target=firstTick+Period-266;
            const int32_t delta=int32_t(target-finish);
            if(delta>Period/2 || next!=Acc || int32_t(due()-now)<=256) {
                // Keep a measurement already in progress. Shorten only the
                // following window, never the ongoing computation.
                const int32_t later=delta-Period;
                if(later>=-Period/2 && later<=Period/2) pending=int16_t(later);
            } else if(delta>=-Period/2) {
                finish=target;
                adjusted=delta>MaxShift || delta< -MaxShift;
                pending=0;
            }
            return;
        }
        if(dt>2129 && dt<3001) return;
        int16_t err=int16_t(age)-Target;
        if(err>1048) err-=2097;
        if(err>=-2 && err<=2) return;
        int16_t shift=err>=16 ? MaxShift : err<=-16 ? -MaxShift : int16_t(err*4);
        // Never move a deadline inside an already started processing window.
        if(next==Acc && int32_t(due()-now)>256) finish+=shift;
        else pending=shift;
    }
};
}
