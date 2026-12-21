#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>

// Protocol 0x3B draft 0.1. Only little-endian AVR and x86 test hosts.
namespace zts {
enum Status { Valid=1, Warm=2, Repeat=4, Recording=8, Full=16, Error=32, NoAge=64, NoSession=128 };
enum Quality { DataOk=1, PollOk=2, SpOk=4, TxActive=8, TimeBreak=16, ClockFault=32, WindowChanged=64, GammaWindow=128, GammaFault=256 };
#ifndef __AVR__
#pragma pack(push,1)
#endif
struct Request {
    uint8_t cmd,version,format,carrier;
    uint16_t frame;
    uint32_t requestMs,spMs;
    uint8_t flags;
    uint16_t crc;
};
struct Values {
    float zenith,azimuth,otk,magOtk,gamma,g[3],h[3],gmod,hmod,temp;
};
struct Response {
    uint8_t cmd,status;
    uint16_t session;
    uint32_t sample;
    uint16_t age;
    Values v;
    uint8_t used;
    uint16_t crc;
};
struct Record {
    uint16_t session;
    uint32_t sample,ms;
    uint16_t frame;
    uint32_t requestMs,spMs;
    uint16_t sincePoll;
    float accel[3],mag[3];
    float temp;
    uint16_t gamma,quality;
    uint8_t format,carrier;
    uint32_t tag,crc;
    // Extended data pages keep the original 64-byte prefix.
    uint32_t gammaTicks;
    float gammaK;
    uint32_t windowCRC;
};
struct Header {
    char magic[4];
    uint16_t session,version;
    uint32_t page,ms,calCRC;
    uint8_t uid[16],reset;
    char build[19];
    uint32_t tag,crc;
};
#ifndef __AVR__
#pragma pack(pop)
#endif
typedef char wireLayout[(sizeof(Request)==17 && sizeof(Response)==69 && sizeof(Values)==56)?1:-1];
typedef char archiveLayout[(sizeof(Record)==76 && sizeof(Header)==64)?1:-1];
inline uint16_t crc16(const void* data,uint16_t size) {
    uint16_t c=0xffff;
    const uint8_t* p=(const uint8_t*)data;
    while(size--) {
        c^=*p++;
        for(uint8_t j=0;j<8;j++) c=(c>>1)^((c&1)?0xa001:0);
    }
    return c;
}
inline uint32_t crc32(const void* data,uint16_t size,uint32_t c=0) {
    const uint8_t* p=(const uint8_t*)data;
    c=~c;
    while(size--) {
        c^=*p++;
        for(uint8_t j=0;j<8;j++) c=(c>>1)^((c&1)?0xedb88320UL:0UL);
    }
    return ~c;
}
// Zero means the optional conversion to nT is unset. Keep native units.
inline float effectiveKmul(float stored) {
    return stored==0.0f ? 1.0f : stored;
}

// Calibration is per nominal 2.097152 s (16384 ticks of TCA0).
struct Gamma {
    uint32_t last,ticks;
    uint16_t count;
    float k,value;
    bool started,valid;
    void sample(uint32_t now,uint16_t pulses,float coefficient,bool overflow) {
        ticks=started ? now-last : 0;
        last=now;
        started=true;
        count=pulses;
        k=coefficient;
        valid=ticks && !overflow && isfinite(k);
        value=valid ? (count*k)*(16384.0f/ticks) : 0;
        if(!isfinite(value)) { valid=false; value=0; }
    }
    void store(Record& d) const {
        d.gamma=count;
        d.gammaTicks=ticks;
        d.gammaK=k;
        d.quality|=GammaWindow;
        if(!valid) {
            d.quality|=GammaFault;
            d.quality&=~DataOk;
        }
    }
};
inline bool parse(const void *p,uint16_t n,Request& r) {
    if(n!=sizeof r || crc16(p,n)) return false;
    memcpy(&r,p,n);
    return r.cmd==0x3b && r.version==1 && r.carrier<=4 && !(r.flags&0xfc)
        && (!(r.flags&2) || ((r.flags&1) && int32_t(r.requestMs-r.spMs)>=0));
}
inline uint16_t age(uint32_t dt) { return dt>=65535 ? 65535 : (uint16_t)dt; }
inline float norm(float x,float y,float z) { return sqrtf(x*x+y*y+z*z); }
struct Snapshot {
    Values v;
    uint32_t ms,number;
    bool valid;
};
struct Link {
    Snapshot latest,previous;
    uint32_t lastSent,pollMs;
    Request poll;
    bool connected,discontinuity;

    Response receive(const Request& r,uint32_t ms,uint8_t state,uint16_t session,uint8_t percent) {
        if(connected && (int32_t(r.requestMs-poll.requestMs)<0 ||
            ((r.flags&poll.flags&2) && (int16_t)(r.frame-poll.frame)<0)))
            discontinuity=true;
        connected=true;
        poll=r;
        pollMs=ms;
        Response a={};
        a.cmd=0x3b; a.session=session; a.used=percent; a.status=state;
        const Snapshot& x=int32_t(ms-latest.ms)<0 ? previous : latest;
        a.age=65535;
        if(!x.number) a.status|=Warm;
        else {
            a.sample=x.number;
            a.age=age(ms-x.ms);
            if(x.valid) { a.v=x.v; a.status|=Valid; }
            if(x.number==lastSent) a.status|=Repeat;
            lastSent=x.number;
        }
        if(a.age==65535) a.status|=NoAge;
        a.crc=crc16(&a,67);
        return a;
    }
    void stamp(Record& d) {
        d.sincePoll=65535;
        if(discontinuity) { d.quality|=TimeBreak; discontinuity=false; }
        if(!connected || d.ms-pollMs>5000) return;
        d.sincePoll=age(d.ms-pollMs);
        d.requestMs=poll.requestMs;
        d.format=poll.format; d.carrier=poll.carrier;
        d.quality|=PollOk;
        if(poll.flags&1) d.quality|=TxActive;
        if(poll.flags&2) { d.quality|=SpOk; d.frame=poll.frame; d.spMs=poll.spMs; }
    }
};

// Each programming operation owns a fresh physical page. No erase or rewrite.
const uint32_t HeaderTag=0x3148535aUL, DataTag=0x3144535aUL;
const uint32_t PackedHeader=0x3248535aUL, PackedData=0x3244535aUL;

template<class Flash> struct Journal {
    Flash* flash;
    uint32_t next;
    uint16_t session;
    bool failed;
    explicit Journal(Flash& f):flash(&f),next(0),session(0),failed(false),id(0),used(0),number(0){}
    bool full() const { return flash->Pages && next>=flash->Pages; }
    uint8_t percent() const { return failed || !flash->Pages ? 255 : uint8_t(next*100UL/flash->Pages); }
    uint8_t status() const {
        return (failed?Error:full()?Full:session?Recording:0) | (session?0:NoSession);
    }
    bool validHeader(const Header& h,uint32_t page) const {
        return h.session && h.page==page &&
            ((h.version==1 && h.tag==HeaderTag && !memcmp(h.magic,"GZ01",4)) ||
             (h.version==2 && h.tag==PackedHeader && !memcmp(h.magic,"GZ02",4))) &&
            h.crc==crc32(&h,60);
    }
    bool validPage(const Record& r) const {
        return (r.tag==DataTag || r.tag==PackedData) && r.crc==crc32(&r,60) &&
            ((r.tag==DataTag && !(r.quality&GammaWindow)) || r.windowCRC==crc32(&r,72));
    }
    bool mount(bool allowEmpty=false) {
        next=0; session=id=used=0; number=0; failed=false;
        if(!flash->Pages || !flash->ready()) return fail();
        bool empty;
        uint32_t hi=flash->Pages;
        while(next<hi) {
            uint32_t mid=next+(hi-next)/2;
            if(!flash->blankChecked(mid,empty)) return fail();
            if(empty) hi=mid; else next=mid+1;
        }
        if(!next) {
            // A healthy empty archive is commissioning, not implicit recovery.
            if(!allowEmpty || !flash->blankChecked(0,empty) || !empty ||
               !flash->blankChecked(flash->Pages-1,empty) || !empty) return fail();
            id=1;
            return true;
        }
        if(!flash->blankChecked(0,empty) || empty ||
           !flash->blankChecked(next-1,empty) || empty) return fail();
        if(next<flash->Pages && (!flash->blankChecked(next,empty) || !empty)) return fail();
        if(next+1<flash->Pages && (!flash->blankChecked(next+1,empty) || !empty)) return fail();
        // Legacy runs used only the low 32 MiB on GD. Refuse a disconnected upper region.
        if(flash->Pages>0x20000UL && next>0x20000UL &&
           (!flash->blankChecked(0x1ffffUL,empty) || empty ||
            !flash->blankChecked(0x20000UL,empty) || empty)) return fail();
        uint32_t first=0;
        Header h;
        for(;first<next;++first) {
            if(!flash->readChecked(first,&h,sizeof h)) return fail();
            if(validHeader(h,first)) {
                if(h.session!=1) return fail();
                break;
            }
            // An interrupted first header must be recognisable, never overwrite it.
            const uint8_t* p=(const uint8_t*)&h;
            if(first>=32 || p[0]!='G') return fail();
            for(uint8_t i=1;i<4;++i) {
                if(p[i]==255) {
                    for(;i<64;++i) if(p[i]!=255) return fail();
                    break;
                }
                if(p[i]!="GZ01"[i] && p[i]!="GZ02"[i]) return fail();
            }
        }
        id=1;
        // Every complete packed page contains at least two whole records.
        // Recover the header address from sample number, never rewrite a torn page.
        for(uint32_t i=next;i>first;) {
            --i;
            if(next-i>33 || !flash->blankChecked(i,empty) || empty) return fail();
            if(!flash->readChecked(i,buf,256)) return fail();
            memcpy(&h,buf,sizeof h);
            if(validHeader(h,i)) return resume(h.session);
            for(int off=180;off>=0;off-=4) {
                uint32_t tag; memcpy(&tag,buf+off+56,4);
                if(tag!=PackedData && (off || tag!=DataTag)) continue;
                Record r; memcpy(&r,buf+off,sizeof r);
                if(!validPage(r)) continue;
                const bool packed=tag==PackedData;
                if(!r.sample || !r.session || r.sample>flash->Pages*256UL/sizeof r) return fail();
                const uint32_t delta=(r.sample-1)*(packed?76UL:256UL);
                if((delta&255)!=(unsigned)off || i<=delta/256) return fail();
                const uint32_t base=i-1-delta/256;
                if(!flash->readChecked(base,&h,sizeof h)) return fail();
                if(!validHeader(h,base) || h.session!=r.session || h.version!=(packed?2:1)) return fail();
                if(r.sample>1) {
                    Record prev;
                    const uint32_t a=i*256UL+off-(packed?76:256);
                    if(!flash->readChecked(a/256,&prev,sizeof prev,uint8_t(a))) return fail();
                    if(!validPage(prev) || prev.tag!=tag || prev.session!=r.session ||
                       prev.sample+1!=r.sample) return fail();
                }
                return resume(r.session);
            }
        }
        return first==next && allowEmpty ? !full() : fail();
    }
    void close() {
        if(!session) return;
        if(used && !failed) flush();
        id=uint16_t(session+1);
        session=0;
        if(!id) failed=true;
    }
    bool canOpen() const { return !failed && !full() && !session && id; }
    bool open(Header& h) {
        if(!canOpen()) return false;
        memcpy(h.magic,"GZ02",4); h.session=id; h.version=2; h.page=next;
        h.tag=PackedHeader; h.crc=crc32(&h,60);
        memcpy(buf,&h,sizeof h); used=sizeof h;
        if(!flush()) return false;
        session=id; number=0;
        return true;
    }
    bool append(Record& d) {
        if(!session || failed || full()) return false;
        if(d.sample!=number+1) return fail();
        d.session=session; d.tag=PackedData; d.crc=crc32(&d,60);
        d.windowCRC=crc32(&d,72);
        const uint8_t* src=(const uint8_t*)&d;
        uint16_t n=sizeof d;
        if(used+n>=256) {
            const uint16_t take=256-used;
            memcpy(buf+used,src,take); used=256;
            if(!flush()) return false;
            src+=take; n-=take;
        }
        if(n) { memcpy(buf+used,src,n); used+=n; }
        ++number;
        // Seal the last page as soon as another whole record cannot fit.
        return !(next+1==flash->Pages && used+sizeof d>256) || flush();
    }
private:
    uint16_t id,used;
    uint32_t number;
    uint8_t buf[256];
    bool fail() { failed=true; return false; }
    bool resume(uint16_t sid) {
        if(sid==65535) return fail();
        id=sid+1;
        return !full();
    }
    bool flush() {
        bool empty;
        if(full() || !used || !flash->blankChecked(next,empty) || !empty) return fail();
        memset(buf+used,255,256-used);
        if(!flash->program(next,buf,256)) return fail();
        uint8_t check[64];
        for(uint16_t i=0;i<256;i+=64) {
            if(!flash->readChecked(next,check,64,uint8_t(i)) || memcmp(check,buf+i,64)) return fail();
        }
        ++next; used=0;
        return true;
    }
};
}
