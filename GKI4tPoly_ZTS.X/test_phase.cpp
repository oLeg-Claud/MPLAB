#include "phase_zts.hpp"
#include "zts.hpp"
#include <cstdio>
#include <cassert>
using namespace zts;

static void simulate(int intervalUs) {
    Phase p={};
    Link link={};
    Request req={};
    const uint32_t tick0=0xffff1000UL, ms0=0xfffff000UL;
    p.start(tick0,ms0);
    uint32_t last=0;
    unsigned cycles=0,checked=0,low=9999,high=0;
    for(unsigned i=1;i<=3000;++i) {
        // +/- 4 ms of polling jitter, 1..7 ms for computation.
        int64_t us=int64_t(i)*intervalUs+(int(i*73%9)-4)*1000;
        uint32_t poll=tick0+uint32_t(us/128);
        while(int32_t(poll-p.finish)>=0){
            uint32_t f=p.finish;
            if(cycles) {
                const uint32_t limit=i==811 ? Phase::Period/2 : Phase::MaxShift;
                assert(f-last>=Phase::Period-limit && f-last<=Phase::Period+limit);
            }
            last=f;
            assert(p.advance(f-513)==Phase::Idle);
            assert(p.advance(f-512)==Phase::Acc);
            assert(p.advance(f-256)==Phase::Mag);
            assert(p.advance(f)==Phase::Finish);
            if(++cycles>1) {
                link.previous=link.latest;
                link.latest.valid=true;
                link.latest.number++;
                link.latest.ms=ms0+uint32_t(uint64_t(f-tick0)*128/1000)+1+(cycles*3%7);
            }
        }
        if(i>=800 && i<810) continue; // powered, no polls
        const uint32_t ms=ms0+uint32_t(us/1000);
        req.requestMs=ms;
        Response r=link.receive(req,ms,Recording,1,10);
        p.observe(poll+20,ms,r.age,(r.status&Valid) && !(r.status&Repeat),poll);
        if(i<2) continue;
        assert(r.sample==i-1 && !(r.status&Repeat));
        assert(r.age>=10 && r.age<=50);
        ++checked;
        if(r.age<low) low=r.age;
        if(r.age>high) high=r.age;
    }
    assert(cycles==3000 && link.latest.number==2999);
    printf("poll %d us: %u ages %u..%u ms, %u samples\n",intervalUs,checked,low,high,link.latest.number);
}
// Polling stops after a locked sample at t=0. Resume at every millisecond
// of a 10..15 second gap, including during the ACC/MAG calculation.
static void resume(unsigned gap,int jitter) {
    Phase p={};
    const uint32_t base=0xffff9000UL;
    p.start(base,0);
    uint32_t last=base-266;
    unsigned changed=0;
    unsigned previous=0;
    for(unsigned k=0;k<4;++k) {
        const uint32_t ms=gap+k*2097+(k ? jitter : 0);
        const uint32_t poll=base+(ms*125UL)/16;
        const uint32_t now=poll+20;
        while(int32_t(now-p.due())>=0) {
            const uint32_t f=p.finish;
            if(p.advance(now)==Phase::Finish) {
                uint32_t span=f-last;
                assert(span>=Phase::Period/2 && span<=Phase::Period*3/2);
                bool large=span>Phase::Period+Phase::MaxShift || span<Phase::Period-Phase::MaxShift;
                assert(large==p.finishedAdjusted);
                changed+=large;
                previous=last;
                last=f;
            }
        }
        const uint32_t ready=int32_t(poll-last)<32 ? previous : last;
        uint16_t age=uint16_t(uint32_t(poll-ready)*128/1000-4);
        if(k && (age<10 || age>50)) {
            printf("gap %u jitter %d k %u age %u\n",gap,jitter,k,age);
            fflush(stdout); assert(false);
        }
        p.observe(now,ms,age,true,poll);
    }
    assert(changed<=1);
}
int main(){
    for(unsigned gap=10000;gap<=15000;++gap) {
        resume(gap,0); resume(gap,-14); resume(gap,14);
    }
    puts("PASS 15003 arbitrary pauses");
    simulate(2097000);
    simulate(2096000);
    simulate(2098200);
    Phase p={}; p.start(0,0);
    uint32_t ref=p.finish;
    for(uint32_t i=1;i<=4;++i) p.observe(i*3906,i*500,1000,true,0);
    assert(p.finish==ref && !p.pending);
    p.observe(ref-12,4097,65535,false,0);
    assert(p.finish==ref && !p.pending);
    p.observe(ref-10,6194,2080,true,0);
    assert(p.finish==ref && p.pending==-64);
    assert(p.advance(ref-1)==Phase::Acc);
    assert(p.advance(ref-1)==Phase::Mag);
    assert(p.advance(ref)==Phase::Finish);
    assert(p.finish==ref+Phase::Period-64 && p.pending==0);
    ref=p.finish;
    p.observe(ref-10000,8291,150,true,0);
    assert(p.finish==ref+64);
    p.observe(ref-9000,10388,10,true,0);
    assert(p.finish==ref);
    p.observe(ref-8000,12485,31,true,0);
    assert(p.finish==ref);
    puts("PASS service polls, warmup, phase wrap, bounded adjustment and deadband");
}
