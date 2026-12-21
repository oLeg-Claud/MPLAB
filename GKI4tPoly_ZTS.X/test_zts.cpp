#include "zts.hpp"
#include <cassert>
#include <cstdio>
#include "../_Inc/mx25l256.hpp"
using mx25::FlashDriver;
using namespace zts;
#include <vector>
#include "../_Inc/tests/nor.hpp"
static void testSpi(){
    using Dev=FlashDriver<Nor>;
    uint8_t data[256]={};
    for(uint32_t id:{0xc22019u,0xc8471au,0xc2201au,0xef4019u,0xab1234u}){
        Dev d;
        const bool gd=(id&255)==0x1a;
        const uint32_t end=gd?0x04000000UL:0x02000000UL;
        Nor::reset(id,end);
        assert(d.detect() && d.Pages==end/256);
        assert(d.contains(end-1,1) && !d.contains(end-1,2) && !d.contains(end,1));
        assert(!d.contains(0,0) && !d.contains(0x100,0xffffffff));
        {
            Journal<Dev> original(d);
            Header h={};
            Record record={};
            assert(!original.mount(false) && original.failed && !original.open(h) && !Nor::writes);
            assert(original.mount(true) && original.open(h) && h.session==1);
            const auto before=std::vector<uint8_t>(Nor::memory.begin(),Nor::memory.begin()+256);
            Nor::readAllFF=true;
            Journal<Dev> rejected(d);
            assert(!rejected.mount(false) && rejected.failed && !rejected.open(h) && Nor::writes==1);
            assert(std::equal(before.begin(),before.end(),Nor::memory.begin()));
            Nor::readAllFF=false;
            for(record.sample=1;record.sample<=40;++record.sample) assert(original.append(record));
            original.close();
            Dev reboot;
            Journal<Dev> resumed(reboot);
            assert(reboot.detect() && resumed.mount(false) && resumed.open(h) && h.session==2);
            assert(!memcmp(Nor::memory.data(),"GZ02",4));
        }
        const uint32_t before=Nor::writes;
        assert(d.program(0x20000,data,256)==gd);
        if(gd)assert(Nor::lastProgram==0x02000000);
        assert(d.program(d.Pages-1,data,256) && Nor::lastProgram==end-256);
        assert(!d.program(d.Pages,data,1));
        d.read(d.Pages-1,data,1,255);assert(Nor::addr==end && data[0]==0);
        assert(d.eraseTimeout()==(id==0xc22019?160000u:520000u));
        Nor::sr=id==0xc8471a?0x40:0x04;assert(d.beginErase()==4);
        Nor::sr=0;assert(d.beginErase()==0);
        assert(Nor::erases==1 && Nor::writes==before+(gd?2:1));
        Nor::sr=0;Nor::id=gd?0xc22019:0xc8471a;
        assert(!d.detect() && d.Pages==end/256 && d.beginErase()==3);
    }
    Nor::sr=0xff; Dev absent;
    assert(!absent.detect() && !absent.program(0,data,256) && absent.beginErase()==2);
    puts("PASS ZTS journal via SPI, JEDEC including unknown vendors, chip change, absent device, 4-byte addresses, BP and CE");
}
template<unsigned N> struct Fake {
    static const unsigned Pages=N;
    unsigned cut=256;
    std::vector<uint8_t> b;
    Fake():b(N*256,255){}
    bool ready(){ return true; }
    bool blank(unsigned i){
        assert(i<N);
        for(unsigned k=0;k<256;++k) if(b[i*256+k]!=255) return false;
        return true;
    }
    bool blankChecked(unsigned i,bool& empty){if(i>=Pages)return false;empty=blank(i);return true;}
    bool readChecked(unsigned i,void* p,uint16_t n,uint8_t off=0){
        if(i*256+off+n>b.size())return false;
        read(i,p,n,off);return true;
    }
    void read(unsigned i,void* p,uint16_t n,uint8_t off=0){
        assert(i*256+off+n<=b.size()); memcpy(p,b.data()+i*256+off,n);
    }
    bool program(unsigned i,const void* p,uint16_t n){
        assert(blank(i) && n==256); memcpy(b.data()+i*256,p,cut<n?cut:n);return cut>=n;
    }
    void dump(const char* file){
        std::FILE* out=nullptr;assert(!fopen_s(&out,file,"wb"));
        assert(fwrite(b.data(),1,b.size(),out)==b.size());fclose(out);
    }
};
static void testKmul() {
    assert(effectiveKmul(0.0f)==1.0f && effectiveKmul(-0.0f)==1.0f);
    assert(effectiveKmul(0.25f)==0.25f && effectiveKmul(250.0f)==250.0f);
    // Unexpected values must reach the existing model checks unchanged.
    assert(effectiveKmul(-1.0f)<0 && isnan(effectiveKmul(NAN)));
    assert(!isfinite(effectiveKmul(INFINITY)));
    puts("PASS zero Kmul fallback, calibrated scale and invalid coefficients");
}
static void testGamma() {
    Gamma g={};
    uint32_t now=0xfffff000;
    g.sample(now,100,0.25f,false);
    assert(!g.valid && !g.ticks);
    const uint32_t windows[]={8192,16384,24576,15906,22828,16320,16448};
    for(unsigned ticks:windows){
        now+=ticks;
        g.sample(now,160,0.25f,false);
        assert(g.valid && g.ticks==ticks);
        assert(fabs(g.value-40.0*2097.152/(ticks*0.128))<0.00001);
    }
    g.sample(now,100,0.25f,false);
    assert(!g.valid && g.value==0);
    g.sample(now+=16384,0,0.25f,false);
    assert(g.valid && g.value==0);
    g.sample(now+=16384,123,0.25f,true);
    Record invalid={}; invalid.quality=DataOk;
    g.store(invalid);
    assert(!g.valid && (invalid.quality&GammaFault) && !(invalid.quality&DataOk));
    g.sample(now+=16384,123,NAN,false);
    assert(!g.valid);
    g.sample(now+=8192,40,0.25f,false);
    assert(g.value==20);
    puts("PASS gamma normalization, rollover and invalid inputs");
}
template<unsigned N> static void testCapacity(const char* path);
int main(int argc,char** argv){
    testSpi();
    testKmul();
    testGamma();
    assert(crc32("123456789",9)==0xcbf43926);
    const unsigned char q[]={0x3B,1,13,0,5,0,13,34,3,0,200,32,3,0,3,139,172};
    Request r={};
    assert(parse(q,sizeof q,r)&&r.requestMs==205325&&r.spMs==205000);
    assert(!parse(q,sizeof q-1,r));
    Request bad=r; bad.version=2; bad.crc=crc16(&bad,15);
    Request tmp; assert(!parse(&bad,17,tmp));
    bad=r; bad.cmd=0x37; bad.crc=crc16(&bad,15);
    assert(!parse(&bad,17,tmp));
    for(int i=0;i<136;++i){ bad=r; ((unsigned char*)&bad)[i/8]^=1<<(i%8); assert(!parse(&bad,17,tmp)); }
    Link l={};
    assert(l.receive(r,10,NoSession,0,0).status==(NoSession|Warm|NoAge));
    l.latest={{90,120.5f,45.25f,270,12.5f,{0,-1000.25f,0},{0,0,46500.5f},1000.25f,46500.5f,37.5f},1000,100,true};
    Response a=l.receive(r,1075,Recording,15,42);
    const char* golden="3B090F00640000004B000000B4420000F1420000354200008743000048410000000000107AC400000000000000000000000080A4354700107A4480A43547000016422A905E";
    char hex[139];
    for(unsigned i=0;i<69;i++) snprintf(hex+2*i,3,"%02X",((unsigned char*)&a)[i]);
    assert(!strcmp(hex,golden)&&!crc16(&a,69));
    l.previous=l.latest; ++l.latest.number; l.latest.ms=1100;
    a=l.receive(r,1080,Recording,15,42);
    assert(a.sample==100&&a.age==80&&(a.status&Repeat));
    a=l.receive(r,1101,Error,15,255);
    assert(a.sample==101&&a.age==1&&a.status==(Valid|Error));
    Record d={}; d.ms=1220; d.sample=1; l.stamp(d);
    assert(d.frame==5&&d.sincePoll==119&&d.quality==(PollOk|SpOk|TxActive));
    Record stale={}; stale.ms=6102; l.stamp(stale); assert(!stale.quality&&stale.sincePoll==65535);
    r.requestMs=100; r.flags=0; l.receive(r,6200,Full,15,100);
    stale.ms=6201; l.stamp(stale); assert(stale.quality==(TimeBreak|PollOk));
    l.latest.ms=0xfffffff0; assert(l.receive(r,2,Full,15,100).age==18);
    assert(l.receive(r,70000,Full,15,100).status&NoAge);
    Header h={};
    for(unsigned stage=0;stage<3;stage++) for(unsigned n=0;n<=256;n++){
        Fake<12> f; Journal<Fake<12>> j(f); assert(j.mount(true));
        if(stage){
            assert(j.open(h));
            for(d.sample=1;d.sample<=7;d.sample++) assert(j.append(d));
        }
        const auto before=f.b;
        f.cut=n;
        if(stage==1) {
            for(;d.sample<=10;d.sample++) assert(j.append(d));
            assert(j.append(d)==(n==256));
        } else {
            Journal<Fake<12>> k(f);assert(k.mount(true));
            assert(k.open(h)==(n==256));
        }
        f.cut=256;
        Journal<Fake<12>> m(f);
        const unsigned prefix=(stage?3:0)+(n!=0);
        const auto cutImage=f.b;
        assert(m.mount(true) && m.next==prefix && m.open(h));
        assert(m.session==1+(stage!=0)+(stage!=1&&n>=64));
        assert(!memcmp(f.b.data(),before.data(),(stage?3:0)*256));
        assert(!memcmp(f.b.data(),cutImage.data(),prefix*256));
    }
    // Cover all 64 possible packing phases and partial final pages.
    for(unsigned n=0;n<=128;++n) for(bool stop:{false,true}){
        Fake<64> f;Journal<Fake<64>> j(f); assert(j.mount(true) && j.open(h));
        for(d.sample=1;d.sample<=n;d.sample++)assert(j.append(d));
        if(stop)j.close();
        assert(j.next==1+(n*76+(stop?255:0))/256);
        Journal<Fake<64>> k(f);assert(k.mount(true) && k.open(h) && h.session==2);
        for(unsigned i=0;i<(stop?n:(n*76/256*256/76));++i){
            Record v;memcpy(&v,f.b.data()+256+76*i,76);
            assert(k.validPage(v) && v.sample==i+1 && v.session==1);
        }
        if(stop && n==128) f.dump("dist/zts/fixture.raw");
    }
    Fake<12> legacy;
    memcpy(h.magic,"GZ01",4);h.version=1;h.page=0;h.session=1;h.tag=HeaderTag;h.crc=crc32(&h,60);
    memcpy(legacy.b.data(),&h,64);
    d.session=1;d.sample=1;d.tag=DataTag;d.quality=0;d.crc=crc32(&d,60);
    memcpy(legacy.b.data()+256,&d,64);
    d.sample=2;d.quality=GammaWindow;d.gamma=40;d.gammaTicks=8192;d.gammaK=.25f;
    d.crc=crc32(&d,60);d.windowCRC=crc32(&d,72);
    memcpy(legacy.b.data()+512,&d,76);
    Journal<Fake<12>> mix(legacy);assert(mix.mount(true) && mix.open(h) && mix.session==2);
    for(d.sample=1;d.sample<=15;++d.sample) assert(mix.append(d));
    mix.close();legacy.dump("dist/zts/mixed.raw");
    Journal<Fake<12>> again(legacy);assert(again.mount(true) && again.open(h) && h.session==3);
    Fake<12> broken; Journal<Fake<12>> bj(broken);d.sample=1;
    assert(bj.mount(true)&&bj.open(h)&&bj.append(d)&&!bj.append(d)&&bj.failed);
    Fake<12> foreign;foreign.b[0]=0;Journal<Fake<12>> old(foreign);
    assert(!old.mount(true)&&old.failed&&!old.open(h));
    puts("PASS protocol, CRC, 771 cuts, 258 stop/reset cases, mixed v1/v2, duplicates and foreign flash");
    testCapacity<131072>(argc>=2?argv[1]:nullptr);
    testCapacity<262144>(argc>=3?argv[2]:nullptr);
}
template<unsigned N> static void testCapacity(const char* path) {
    Header h={}; Record d={}; d.quality=GammaWindow;d.gammaK=25;d.gammaTicks=16384;
    Fake<N> f;Journal<Fake<N>> j(f);
    assert(j.mount(true) && j.open(h));
    unsigned capacity=(N-1)*256/76;
    for(d.sample=1;d.sample<=capacity;++d.sample) {
        if(d.sample==((0x2000000UL-256)/76)+5) {
            Journal<Fake<N>> cross(f);
            assert(cross.mount(true) && cross.next==j.next && cross.next>131072);
            assert(j.percent()==50);
        }
        assert(!j.full() && j.percent()<100 && j.append(d));
    }
    assert(j.full() && !j.append(d) && j.percent()==100 && j.status()==Full);
    j.close();
    Journal<Fake<N>> reboot(f);
    assert(!reboot.mount(true) && reboot.full() && !reboot.failed && !reboot.open(h));
    for(unsigned i=0;i<capacity;++i){
        Record v;memcpy(&v,f.b.data()+256+i*76,76);
        assert(reboot.validPage(v) && v.sample==i+1 && v.session==1);
    }
    if(path) f.dump(path);
    if(N==131072) {
        // A GD board can already contain a sealed archive from the old 32 MiB build.
        Fake<262144> wide;
        memcpy(wide.b.data(),f.b.data(),f.b.size());
        Journal<Fake<262144>> upgraded(wide);
        assert(upgraded.mount(true) && upgraded.percent()==50 && upgraded.next==131072);
        assert(upgraded.open(h) && h.session==2 && h.page==131072);
        d.sample=1;assert(upgraded.append(d));upgraded.close();
        Journal<Fake<262144>> after(wide);
        assert(after.mount(true) && after.next==131074 && after.open(h) && h.session==3);
        assert(!memcmp(f.b.data(),wide.b.data(),f.b.size()));
        memset(wide.b.data()+0x1ffff00,255,256);
        Journal<Fake<262144>> gap(wide);
        assert(!gap.mount(true) && gap.failed);
        puts("PASS migration from full 32 MiB to 64 MiB, no lower-half changes, gap rejected");
    }
    uint8_t last[256];
    uint8_t* edge=f.b.data()+f.b.size()-256;
    memcpy(last,edge,256);
    for(unsigned cut=0;cut<=256;++cut){
        memcpy(edge,last,cut);
        memset(edge+cut,255,256-cut);
        const bool written=!f.blank(f.Pages-1);
        Journal<Fake<N>> restart(f);
        assert(restart.mount(true)==!written && !restart.failed);
        assert(restart.full()==written && restart.next==f.Pages-!written);
        assert(restart.open(h)==!written);
        if(!written)assert(h.session==2 && h.page==f.Pages-1 && restart.full());
        else assert(!memcmp(edge,last,cut));
        assert(restart.percent()==100 && !restart.append(d));
        assert(!memcmp(f.b.data(),"GZ02",4));
    }
    puts("PASS 257 last-page power cuts including empty and complete last page");
    printf("PASS all %u MiB, %u samples, 100%%, reboot, every CRC and sequence checked\n",N/4096,capacity);
}
