#pragma once
#include <stdint.h>
#include <cassert>
#include <vector>

struct Nor {
    static inline std::vector<uint8_t> memory;
    static inline uint32_t id,addr,n,writes,erases,lastProgram;
    static inline uint8_t op,sr;
    static inline bool wel,ignoreErase,dropProgram;
    static void reset(uint32_t code,uint32_t size) {
        id=code;
        memory.assign(size,uint8_t(0xff));
        sr=0; writes=erases=0;
        wel=true; ignoreErase=dropProgram=false;
    }
    static void select() { n=addr=0; }
    static uint8_t exchange(uint8_t b) {
        if(++n==1) { op=b; return 0; }
        if(op==0x05) return sr;
        if(op==0x9f) return uint8_t(id>>(8*(4-n)));
        assert(op==0x13 || op==0x12);
        if(n<=5) { addr=addr*256+b; return 0; }
        assert(addr<memory.size());
        if(op==0x13) return memory[addr++];
        assert(sr==2 && (addr&255)==n-6);
        if(!dropProgram) memory[addr]&=b;
        ++addr;
        return 0;
    }
    static void finish() {
        if(op==6 && wel) sr|=2;
        if(op==0x12) { assert(n==261); lastProgram=addr-256; ++writes; sr=0; }
        if(op==0x60) { assert(sr==2); ++erases; sr=ignoreErase?0:1; }
    }
    static void waitPoll() {}
};
