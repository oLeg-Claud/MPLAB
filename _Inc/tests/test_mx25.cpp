// Host-side SPI NOR model. Build with a C++17 compiler and assertions enabled.
#include "../mx25l256.hpp"
#include <cassert>
#include <cstdio>
#include <vector>
#include <algorithm>
#include <initializer_list>

#include "nor.hpp"
using Ram=mx25::Buffered<Nor>;
// Nonzero stored capacity bytes make it possible to detect a missed A1 patch.
static const uint8_t meta[]={0x80,0xa1,0xe7,0xb9,0x82,7,18,0x83};
static void metadataChunk(Ram& r, uint16_t from, uint8_t count,
                          std::initializer_list<uint8_t> expected) {
    constexpr uint8_t guard=0x55;
    uint8_t dst[16];
    assert(count<sizeof dst-1);
    memset(dst,guard,sizeof dst);
    const auto actual=r.readMetadata(dst+1,count,from,meta);
    assert(actual==expected.size());
    assert(std::equal(expected.begin(),expected.end(),dst+1));
    assert(dst[0]==guard && std::all_of(dst+1+actual,dst+sizeof dst,
                                      [=](uint8_t v) {return v==guard;}));
}
static void metadataUnaffected(Ram& r) {
    metadataChunk(r,0,2,{0x80,0xa1}); // ends immediately before A1 value
    metadataChunk(r,4,6,{0x82,7,18,0x83,0,0}); // after A1; padded past the end
    metadataChunk(r,8,1,{});
    metadataChunk(r,2,0,{});
}
static void metadataRejected(Ram& r) {
    metadataChunk(r,2,1,{}); // low byte only
    metadataChunk(r,3,1,{}); // high byte only
    metadataChunk(r,0,3,{}); // leading bytes plus low byte
    metadataChunk(r,3,5,{}); // high byte plus trailing bytes
    metadataChunk(r,1,5,{}); // crosses both bytes
}
static void metadataSupported(uint32_t id,uint8_t sizeMiB) {
    Nor::reset(id,uint32_t(sizeMiB)<<20);
    Ram r;
    metadataUnaffected(r);
    assert(!r.capacity()); // reading around A1 must not mount the flash
    metadataChunk(r,2,1,{sizeMiB});
    metadataChunk(r,3,1,{0});
    metadataChunk(r,1,5,{0xa1,sizeMiB,0,0x82,7});
    metadataChunk(r,0,10,{0x80,0xa1,sizeMiB,0,0x82,7,18,0x83,0,0});
    assert(r.capacity()==uint32_t(sizeMiB)<<20);
    printf("PASS %06X A1: %u MiB, split and crossing chunks\n",id,unsigned(sizeMiB));
}
static void metadataUnsupported(uint32_t id) {
    Nor::reset(id,32u<<20);
    Ram r;
    metadataUnaffected(r);
    assert(!r.capacity());
    metadataRejected(r);
    assert(r.capacity()==32u<<20 && r.jedec==id); // internal fallback remains
    metadataUnaffected(r);
    metadataRejected(r); // a cached unsupported ID is still unsupported
    printf("PASS %06X A1 rejected without buffer changes, internal fallback 32 MiB\n",id);
}
static void metadataStaleId() {
    Nor::reset(0xc22019,32u<<20);
    Ram r;
    metadataChunk(r,2,2,{32,0});
    Nor::id=0xc2201a; // another valid ID, with a different capacity
    metadataUnaffected(r);
    metadataRejected(r);
    assert(r.capacity()==32u<<20 && r.jedec==0xc22019);
    Nor::id=0xc22019;
    metadataChunk(r,2,2,{32,0});
    puts("PASS stale ID rejected without buffer changes or remapping");
}
static void commands(uint32_t id,uint32_t size) {
    Nor::reset(id,size);
    Ram r;
    uint8_t buf[256]={},data[256];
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
    printf("PASS %06X address, retry, WEL, WIP, verify and erase\n",id);
}
static void fill(uint32_t id,uint32_t size) {
    Nor::reset(id,size);
    Ram r;
    assert(r.beginAuthorizedEmpty());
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
            assert(r.beginAuthorizedEmpty());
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
            if(!end || (end%len && end%len<4)) {
                assert(!after.Restore(len,&last) && last==0xffffffffu);
                assert(!after.writeRecord(rec,uint8_t(len)));
                assert(std::equal(prefix.begin(),prefix.end(),Nor::memory.begin()));
                continue;
            }
            assert(after.Restore(len,&last));
            assert(last==start+slots);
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
    puts("PASS 650 legacy recovery cases: proven suffix or fail closed, intact prefix");
}
static void uncertainMount() {
    Nor::reset(0xc22019,32u<<20);
    uint8_t rec[32]={};
    Ram unauthorized;
    uint32_t last=77;
    assert(!unauthorized.Restore(sizeof rec,&last) && last==77);
    assert(!unauthorized.writeRecord(rec,sizeof rec) && !Nor::writes && !Nor::erases);
    Ram writer;
    assert(writer.prepareClear() && writer.checkReadReady() && writer.beginAuthorizedEmpty());
    for(uint32_t n=1;n<=8;++n) {
        memcpy(rec,&n,4);
        assert(writer.writeRecord(rec,sizeof rec));
    }
    const std::vector<uint8_t> before(Nor::memory.begin(),Nor::memory.begin()+512);
    const auto reject=[&]() {
        Ram recovered;
        last=77;
        return !recovered.Restore(sizeof rec,&last) && last==77 &&
               !recovered.writeRecord(rec,sizeof rec) && Nor::writes==1 && !Nor::erases;
    };
    Nor::id=0; assert(reject());
    Nor::id=0xffffff; assert(reject());
    Nor::id=0xc22019;
    Nor::sr=1; assert(reject()); Nor::sr=0;
    Nor::readAllFF=true; assert(reject()); Nor::readAllFF=false;
    Nor::readAllZero=true; assert(reject()); Nor::readAllZero=false;
    Nor::ffReadTransactions=1;
    Ram clear;
    assert(!clear.prepareClear() && !clear.checkReadReady() && !Nor::erases);
    assert(std::equal(before.begin(),before.end(),Nor::memory.begin()));
    Ram resume;
    assert(resume.Restore(sizeof rec,&last) && last==8);
    for(uint32_t n=9;n<=16;++n) {
        memcpy(rec,&n,4);
        assert(resume.writeRecord(rec,sizeof rec));
    }
    assert(Nor::writes==2 && Nor::lastProgram==256);
    assert(std::equal(before.begin(),before.begin()+256,Nor::memory.begin()));
    puts("PASS invalid ID, busy, false FF, uncertain clear and explicit commissioning; old archive preserved");
}
int main() {
    uncertainMount();
    metadataSupported(0xc22019,32);
    metadataSupported(0xc2201a,64);
    metadataSupported(0xc8471a,64);
    metadataUnsupported(0xef4019);
    metadataUnsupported(0xab1234);
    metadataStaleId();
    commands(0xc22019,32u<<20);
    commands(0xc8471a,64u<<20);
    commands(0xef4019,32u<<20);
    commands(0xc2201a,64u<<20);
    commands(0xab1234,32u<<20);
    recover();
    fill(0xc22019,32u<<20);
    fill(0xc8471a,64u<<20);
}
