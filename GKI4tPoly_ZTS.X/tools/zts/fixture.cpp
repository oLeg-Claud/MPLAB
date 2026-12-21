// Test only. Use actual firmware serialization and Flash layout.
#include "../../zts.hpp"
#include <cstdio>
#include <cassert>
#include <fcntl.h>
#include <io.h>
using namespace zts;
struct Memory {
    static const unsigned Pages=131072;
    unsigned char data[16][256];
    Memory(){memset(data,255,sizeof data);}
    bool ready(){return true;}
    bool blank(unsigned p){return p>=16 || data[p][0]==255;}
    void read(unsigned p,void* d,uint16_t n,uint8_t off=0){assert(p<16); memcpy(d,data[p]+off,n);}
    bool program(unsigned p,const void* d,uint16_t n){assert(p<16);memcpy(data[p],d,n);return true;}
};
int main(){
    _setmode(_fileno(stdin),_O_BINARY); _setmode(_fileno(stdout),_O_BINARY);
    Memory f;
    for(unsigned s=1;s<=2;s++){
        Link link={};
        Journal<Memory> journal(f);
        Header h={};
        Gamma gamma={};
        unsigned tick=0;
        gamma.sample(tick,0,0.25f,false);
        assert(journal.mount());
        for(unsigned i=0;i<4;i++){
            unsigned char bytes[17];
            assert(fread(bytes,1,17,stdin)==17);
            Request r;
            assert(parse(bytes,17,r));
            unsigned now=i*2097;
            Response a=link.receive(r,now,journal.status(),journal.session,journal.percent());
            fwrite(&a,1,69,stdout);
            if(!i){assert(journal.open(h));continue;}
            Record d={}; d.sample=i; d.ms=now+100;
            d.quality=DataOk;
            tick+=i*8192;
            gamma.sample(tick,uint16_t(40*i),0.25f,false);
            gamma.store(d);
            link.stamp(d);
            assert(journal.append(d));
            link.previous=link.latest;
            link.latest.number=i; link.latest.ms=d.ms;
            link.latest.valid=gamma.valid;
            link.latest.v.gamma=gamma.value;
            link.latest.v.g[2]=link.latest.v.gmod=1000;
            link.latest.v.h[2]=link.latest.v.hmod=45000;
        }
        journal.close();
    }
    fwrite(f.data,1,sizeof f.data,stdout);
}

