// Host-side SPI NOR model. Build with a C++17 compiler and assertions enabled.
#include "../mx25l256.hpp"
#include <cassert>
#include <cstdio>
#include <vector>
#include <algorithm>

#include "nor.hpp"
using Ram=mx25::Buffered<Nor>;
static void commands(uint32_t id,uint32_t size) {
    Nor::reset(id,size);
    Ram r;
    uint8_t buf[256]={},data[256];
    const uint8_t meta[]={0x80,0xa1,0,1,0x82,7,18,0x83};
    assert(r.readMetadata(data,1,2,meta)==1 && data[0]==size>>20);
    assert(r.readMetadata(data,1,3,meta)==1 && data[0]==0);
    assert(r.readMetadata(data,4,7,meta)==4 && data[0]==0x83 && data[1]==0);
    assert(!r.readMetadata(data,1,8,meta));
    assert(r.cleared() && r.capacity()==size);
    uint32_t addr=size-256;
    r.SetWritePage((uint8_t*)&addr);
    memset(buf,0x53,256);
    assert(r.write(buf,255));
    Nor::wel=false;
    assert(!r.write(buf,1) && !Nor::writes);
    Nor::wel=true;
    assert(r.write(buf,1) && Nor::writes==1);
    assert(!r.write(buf,1));
    r.read((uint8_t*)&addr,data,0);
    assert(!memcmp(buf,data,256) && !r.cleared());
    ++addr;
    r.SetWritePage((uint8_t*)&addr);
    assert(!r.write(buf,1));
    assert(!r.contains(size-1,2) && !r.contains(1,0xffffffffu));
    assert(!r.contains(1,0) && !r.contains(size,1));
    r.ResetPageBase();
    Nor::dropProgram=true;
    assert(r.write(buf,255) && !r.write(buf,1));
    Nor::dropProgram=false;
    assert(r.write(buf,1) && !memcmp(Nor::memory.data(),buf,256));
    Nor::ignoreErase=true;
    assert(!r.startClear() && !r.checkReadReady());
    Nor::ignoreErase=false;
    assert(r.startClear() && !r.checkReadReady());
    Nor::sr=0;
    assert(!r.checkReadReady()); // WIP cleared but flash is still dirty
    assert(r.startClear());
    std::fill(Nor::memory.begin(),Nor::memory.end(),uint8_t(0xff));
    Nor::sr=0;
    assert(r.checkReadReady() && r.cleared());
    Nor::id^=0x010000;
    assert(!r.startClear());
    printf("PASS %06X metadata, address, retry, WEL, WIP, verify and erase\n",id);
}
static void fill(uint32_t id,uint32_t size) {
    Nor::reset(id,size);
    Ram r;
    uint8_t rec[110]={};
    const uint32_t limit=size/sizeof rec;
    for(uint32_t i=1;i<=limit;++i) {
        memcpy(rec,&i,4);
        assert(r.writeRecord(rec,sizeof rec));
    }
    assert(!r.writeRecord(rec,sizeof rec));
    assert(Nor::writes==size/256);
    for(uint32_t i=1;i<=limit;++i)
        assert(!memcmp(&i,&Nor::memory[(i-1)*sizeof rec],4));
    Ram after;
    uint32_t last=0;
    assert(after.Restore(sizeof rec,&last) && last==limit);
    assert(!after.writeRecord(rec,sizeof rec));
    printf("PASS legacy full %u MiB, %u records, no wrap, reboot\n",size>>20,limit);
}
static void recover() {
    Nor::reset(0xef4019,32u<<20);
    const uint16_t lengths[]={32,76,110,127,255};
    for(uint16_t len:lengths) {
        for(unsigned count=1;count<=130;++count) {
            std::fill_n(Nor::memory.begin(),65536,uint8_t(0xff));
            Ram r;
            uint8_t rec[255]={};
            const uint32_t start=500;
            for(uint32_t i=start+1;i<=start+count;++i) {
                memcpy(rec,&i,4);
                assert(r.writeRecord(rec,uint8_t(len)));
            }
            const uint32_t end=count*len/256*256;
            const uint32_t slots=(end+len-1)/len;
            std::vector<uint8_t> prefix(Nor::memory.begin(),Nor::memory.begin()+end);
            Ram after;
            uint32_t last=0xffffffffu;
            assert(after.Restore(len,&last));
            assert(last==(end ? start+slots : 0));
            for(uint32_t i=1;i<=20;++i) {
                uint32_t v=last+i;
                memcpy(rec,&v,4);
                assert(after.writeRecord(rec,uint8_t(len)));
            }
            assert(std::equal(prefix.begin(),prefix.end(),Nor::memory.begin()));
            for(uint32_t i=1;i<=18 && (slots+i)*len<=(slots+20)*len/256*256;++i) {
                uint32_t v=last+i;
                assert(!memcmp(&v,&Nor::memory[(slots+i-1)*len],4));
            }
        }
    }
    puts("PASS 650 legacy restarts, page splits, nonzero clock offset, intact prefix");
}
int main() {
    commands(0xc22019,32u<<20);
    commands(0xc8471a,64u<<20);
    commands(0xef4019,32u<<20);
    commands(0xc2201a,64u<<20);
    commands(0xab1234,32u<<20);
    recover();
    fill(0xc22019,32u<<20);
    fill(0xc8471a,64u<<20);
}
