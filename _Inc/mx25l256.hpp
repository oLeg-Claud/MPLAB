#pragma once
// MX25L25635F (32 MiB) / GD25B512 (64 MiB). Both use explicit four-byte commands.
// MX25L256=SP1,ALT1,PF,4,UART2 still describes the wiring, never the size.
#include <stdint.h>
#include <string.h>

#ifdef __AVR__
#include <avr/pgmspace.h>
#include <avr/io.h>
#include <util/delay.h>
#include <usarts.hpp>
#include <getarg.h>
#include <protokol.h>
#include <clock.hpp>
#include <tools.h>
#include <crc.h>

#define  SPI_UART_N GETARG_5(MX25L256)
#if   SPI_UART_N == 0
#define MX25L256_Uart serial0
#elif SPI_UART_N == 1
#define MX25L256_Uart serial1
#elif SPI_UART_N == 2
#define MX25L256_Uart serial2
#elif SPI_UART_N == 3
#define MX25L256_Uart serial3
#elif SPI_UART_N == 4
#define MX25L256_Uart serial4
#endif
#ifndef MX25L256
#error "Define MX25L256=SPn,muxAlt,PORTCS,BITCS,uart"
#endif
#endif

namespace mx25 {
enum { Read4B=0x13, Program4B=0x12, WriteEnable=0x06, ReadStatus=0x05,
       ReadId=0x9f, ChipErase=0x60 };

template<class Bus> class FlashDriver {
    Bus hardware; // GPIO/PORTMUX initialization only; identification is deferred.
    static void address(uint8_t op,uint32_t a) {
        Bus::select();
        Bus::exchange(op);
        Bus::exchange(uint8_t(a>>24));
        Bus::exchange(uint8_t(a>>16));
        Bus::exchange(uint8_t(a>>8));
        Bus::exchange(uint8_t(a));
    }
    static bool enableWrite() {
        Bus::select(); Bus::exchange(WriteEnable); Bus::finish();
        return (status()&3)==2;
    }
    static void readBytes(uint32_t a,void* dst,uint16_t n) {
        address(Read4B,a);
        uint8_t* p=(uint8_t*)dst;
        while(n--) *p++=Bus::exchange(0);
        Bus::finish();
    }
protected:
    bool ensure() { return Pages || detect(); }
public:
    static const uint32_t MacronixId=0xc22019UL, GigaDeviceId=0xc8471aUL;
    uint32_t Pages, jedec;
    FlashDriver():hardware(),Pages(0),jedec(0){}
    static uint32_t pagesFor(uint32_t id) {
        // Compatible 256/512 Mbit parts, regardless of manufacturer/type.
        // Retain the old 32 MiB address window for other density codes.
        return uint8_t(id)==0x1a ? 0x40000UL : 0x20000UL;
    }
    static uint8_t status() {
        Bus::select(); Bus::exchange(ReadStatus);
        uint8_t r=Bus::exchange(0);
        Bus::finish();
        return r;
    }
    static bool ready() {
        for(uint8_t n=0;n<100;++n) {
            if(!(status()&1)) return true;
            Bus::waitPoll();
        }
        return false;
    }
    static uint32_t chipId() {
        Bus::select(); Bus::exchange(ReadId);
        const uint8_t maker=Bus::exchange(0);
        const uint8_t type=Bus::exchange(0);
        const uint8_t capacity=Bus::exchange(0);
        Bus::finish();
        return ((uint32_t)maker<<16)|((uint16_t)type<<8)|capacity;
    }
    // Never remap an already mounted archive after a transient SPI fault.
    bool detect() {
        if(!ready()) return false;
        const uint32_t id=chipId();
        if(!(id>>16) || (id>>16)==255 || !uint8_t(id) || uint8_t(id)==255 ||
           chipId()!=id || (Pages && id!=jedec)) return false;
        jedec=id;
        Pages=pagesFor(id);
        return true;
    }
    bool identified() const { return Pages && chipId()==jedec; }
    uint32_t capacity() const { return Pages<<8; }
    uint32_t eraseTimeout() const { return jedec==MacronixId ? 160000UL : 520000UL; }
    bool contains(uint32_t addr,uint32_t len) const {
        const uint32_t end=capacity();
        return len && addr<end && len<=end-addr;
    }
    // Return codes are also reported in the ZTS erase diagnostics.
    uint8_t preflight() {
        if(!ready()) return 2;
        if(!identified()) return 3;
        if(status() & (jedec==GigaDeviceId ? 0x7c : 0x3c)) return 4;
        return 0;
    }
    uint8_t beginErase() {
        const uint8_t why=preflight();
        if(why) return why;
        if(!enableWrite()) return 5;
        Bus::select(); Bus::exchange(ChipErase); Bus::finish();
        for(uint8_t i=0;i<20;++i) {
            const uint8_t sr=status();
            if(sr!=0xff && (sr&1)) return 0;
            Bus::waitPoll();
        }
        return 6;
    }
    // Caller has waited for WIP before reading a sequence of pages.
    bool read(uint32_t page,void* dst,uint16_t size,uint8_t off=0) {
        const uint32_t a=(page<<8)+off;
        if(!dst || size>256) return false;
        if(page>=Pages || !contains(a,size)) {
            memset(dst,0,size);
            return false;
        }
        readBytes(a,dst,size);
        return true;
    }
    // Init and write decisions must distinguish an unreadable page from a blank one.
    bool responsive() const { return !(status()&1) && identified() && !(status()&1); }

    bool readChecked(uint32_t page,void* dst,uint16_t size,uint8_t off=0) {
        if(!responsive() || !read(page,dst,size,off)) return false;
        uint8_t check[32];
        uint32_t a=(page<<8)+off;
        const uint8_t* p=(const uint8_t*)dst;
        for(uint16_t i=0;i<size;i+=sizeof check) {
            const uint8_t n=size-i<sizeof check ? uint8_t(size-i) : sizeof check;
            readBytes(a+i,check,n);
            if(memcmp(p+i,check,n)) return false;
        }
        return responsive();
    }

    bool blankChecked(uint32_t page,bool& blankPage) {
        if(page>=Pages || !responsive()) return false;
        uint8_t first[32],again[32];
        bool empty=true;
        for(uint16_t off=0;off<256 && empty;off+=sizeof first) {
            const uint32_t a=(page<<8)+off;
            readBytes(a,first,sizeof first);
            readBytes(a,again,sizeof again);
            if(memcmp(first,again,sizeof first)) return false;
            for(uint8_t i=0;i<sizeof first;++i) if(first[i]!=255) { empty=false; break; }
        }
        if(!responsive()) return false;
        blankPage=empty;
        return true;
    }

    bool blank(uint32_t page) {
        bool empty;
        return blankChecked(page,empty) && empty;
    }

    bool program(uint32_t page,const void* src,uint16_t size) {
        if(page>=Pages || !src || !size || size>256 || preflight() || !enableWrite()) return false;
        address(Program4B,page<<8);
        for(uint16_t j=0;j<size;j++) Bus::exchange(((const uint8_t*)src)[j]);
        Bus::finish();
        return ready() && !(status()&3);
    }
    // Locate RamSize (A1 + uint16_t LE) in the generated metadata trailer.
    // GGKP format ends with A1 lo hi 82 07 <EEP structure index> 83.
    // Do not scan for A1 alone: this byte can also occur in other fields.
    template<size_t N> static bool findRamSize(const uint8_t (&meta)[N],
                                               uint16_t& valuePos) {
        if(N<7 || N>65535UL) return false;
        const uint16_t p=uint16_t(N-7);
#ifdef __AVR__
        if(pgm_read_byte(meta+p)!=0xa1 ||
           pgm_read_byte(meta+p+3)!=0x82 ||
           pgm_read_byte(meta+p+4)!=0x07 ||
           pgm_read_byte(meta+p+6)!=0x83) return false;
#else
        if(meta[p]!=0xa1 || meta[p+3]!=0x82 ||
           meta[p+4]!=0x07 || meta[p+6]!=0x83) return false;
#endif
        valuePos=p+1;
        return true;
    }

    // CMD_INFO: copy requested metadata chunk and replace RamSize in MiB.
    // Source cmetaAll is never modified. Both bytes may be requested separately.
    template<size_t N> uint8_t readMetadata(uint8_t* dst,uint8_t n,uint16_t from,
                                           const uint8_t (&meta)[N]) {
        if(!dst || !n || from>=N) return 0;
        uint16_t valuePos;
        if(!findRamSize(meta,valuePos)) return 0;
        const uint8_t take=n>N-from ? uint8_t(N-from) : n;
        const uint32_t end=uint32_t(from)+take;
        const bool overlap=from<=valuePos+1 && end>valuePos;
        uint16_t sizeMiB=0;
        if(overlap) {
            // Validate physical Flash at the time its size is requested.
            // Never send a guessed size for an unsupported or invalid ID.
            if(!detect()) return 0;
            switch(jedec) {
                case 0xc22019UL: // MX25L25635F
                case 0xc2201aUL: // MX25L51245G
                case 0xc8471aUL: // GD25B512, as specified by this driver
                    sizeMiB=uint16_t(capacity()>>20);
                    break;
                default: return 0;
            }
        }
        memset(dst,0,n);
#ifdef __AVR__
        memcpy_P(dst,meta+from,take);
#else
        memcpy(dst,meta+from,take);
#endif
        if(overlap) {
            for(uint8_t i=0;i<2;++i) {
                const uint16_t pos=valuePos+i;
                if(from<=pos && pos-from<take)
                    dst[pos-from]=uint8_t(sizeMiB>>(8*i));
            }
        }
        return n;
    }
#ifdef __AVR__
    template<size_t N> void sendMetadata(const uint8_t (&meta)[N]) {
        const uint16_t count=MX25L256_Uart.Count;
        if(count!=HEADER_LEN+1+CRC_LEN && count!=HEADER_LEN+3+CRC_LEN) return;
        uint8_t* p=MX25L256_Uart.buf+DATA_POS;
        uint16_t from=0;
        if(count==HEADER_LEN+3+CRC_LEN) memcpy(&from,p+1,2);
        const uint8_t n=p[0];
        if(uint16_t(n+HEADER_LEN+CRC_LEN)>sizeof MX25L256_Uart.buf) return;
        if(readMetadata(p,n,from,meta)) MX25L256_Uart.CRCSend(n+HEADER_LEN);
    }
    void readAndSendUart(uint8_t* rd) {
        if(MX25L256_Uart.Count!=HEADER_LEN+sizeof(ram_read_t)+CRC_LEN) return;
        ram_read_t request;
        memcpy(&request,rd,sizeof request);
        if(!ensure() || !contains(request.addr,request.len) || !ready() || !identified()) return;
        address(Read4B,request.addr);
        Bus::stream(request.len);
        Bus::finish();
    }
#endif
};

// Compatibility layer for the old packed, fixed-length records. A record
// starts with a 32-bit counter. Only whole 256-byte pages are programmed.
template<class Bus> class Buffered : public FlashDriver<Bus> {
    typedef FlashDriver<Bus> Base;
    uint8_t page[256];
    uint32_t base;
    uint16_t used;
    bool blocked;
    enum ClearState { Idle, Erasing, ClearFailed } clearState;
    bool commit() {
        const uint32_t index=base>>8;
        if(blocked || clearState!=Idle || !Base::ready() || !Base::blank(index) ||
           !Base::program(index,page,256)) return false;
        uint8_t check[64];
        for(uint16_t off=0;off<256;off+=64) {
            if(!Base::readChecked(index,check,64,uint8_t(off)) || memcmp(check,page+off,64))
                return false;
        }
        base+=256;
        used=0;
        return true;
    }
    bool append(const uint8_t* src,uint8_t len,bool record) {
        const uint8_t recordLength=len;
        if(!src || blocked || clearState!=Idle || !Base::ensure() ||
           !Base::contains(base+used,len)) return false;
        const uint16_t space=256-used;
        if(len>=space) {
            memcpy(page+used,src,space);
            // Commit advances the cursor only on verified success. The caller
            // can retry the same input without duplicating its prefix.
            if(!commit()) return false;
            src+=space;
            len=uint8_t(len-space);
        }
        memcpy(page+used,src,len);
        used+=len;
        if(record && used && Base::capacity()-base-used<recordLength) {
            memset(page+used,0xff,256-used);
            if(!commit()) return false;
        }
        return true;
    }
public:
    Buffered():base(0),used(0),blocked(true),clearState(Idle){}
    void ResetPageBase() { base=0; used=0; blocked=false; }
    void SetWritePage(uint8_t* addr) {
        uint32_t a;
        memcpy(&a,addr,4);
        blocked=true;
        if((a&255) || !Base::ensure() || !Base::contains(a,256)) return;
        base=a;
        used=0;
        blocked=false;
    }
    // Historical SPI interface: count==0 encodes one full page. A zero
    // length on the *UART* interface, in contrast, is always invalid.
    void read(uint8_t* addr,uint8_t* dst,uint8_t count) {
        uint32_t a;
        memcpy(&a,addr,4);
        const uint16_t n=count ? count : 256;
        if(!Base::ensure() || !Base::ready() || !Base::read(a>>8,dst,n,uint8_t(a)))
            memset(dst,0,n);
    }
    bool writePage() {
        if(!used || !Base::ensure()) return false;
        memset(page+used,0xff,256-used);
        return commit();
    }
    bool write(uint8_t* src,uint8_t len) { return append(src,len,false); }
    bool writeRecord(uint8_t* src,uint8_t len) {
        // Old acquisition loops advance time even if the write fails. Stop
        // here instead of silently filling a failed slot with a later sample.
        if(append(src,len,true)) return true;
        blocked=true;
        return false;
    }

    bool Restore(uint16_t len,uint32_t* lastKadr) {
        blocked=true;
        if(!lastKadr || len<4 || len>255 || clearState!=Idle || !Base::detect()) return false;
        bool empty;
        uint32_t lo=0,hi=Base::Pages;
        while(lo<hi) {
            const uint32_t mid=lo+(hi-lo)/2;
            if(!Base::blankChecked(mid,empty)) return false;
            if(empty) hi=mid; else lo=mid+1;
        }
        // Erased-looking storage never authorizes an implicit new run after reset.
        if(!lo || !Base::blankChecked(0,empty) || empty ||
           !Base::blankChecked(lo-1,empty) || empty) return false;
        if(lo<Base::Pages && (!Base::blankChecked(lo,empty) || !empty)) return false;
        if(lo+1<Base::Pages && (!Base::blankChecked(lo+1,empty) || !empty)) return false;
        if(Base::Pages>0x20000UL && lo>0x20000UL &&
           (!Base::blankChecked(0x1ffffUL,empty) || empty ||
            !Base::blankChecked(0x20000UL,empty) || empty)) return false;
        const uint32_t end=lo<<8;
        const uint32_t slots=end/len;
        if(!slots) return false;
        uint32_t firstFrame,number;
        if(!Base::readChecked(0,&firstFrame,4) || firstFrame>0x7fffffffUL) return false;
        const uint32_t last=(slots-1)*len;
        if(!Base::readChecked(last>>8,&number,4,uint8_t(last)) ||
           number>0x7fffffffUL) return false;
        uint16_t repair=0;
        const uint16_t prefix=uint16_t(end%len);
        if(end<Base::capacity() && prefix) {
            // Never synthesize missing bytes of a frame number following a power cut.
            if(prefix<4) return false;
            const uint32_t a=end-prefix;
            uint32_t partial;
            if(!Base::readChecked(a>>8,&partial,4,uint8_t(a)) ||
               partial>0x7fffffffUL) return false;
            number=partial;
            repair=len-prefix;
        }
        if(!number || firstFrame>number || !Base::responsive()) return false;
        base=end;
        used=repair;
        if(used) memset(page,0xff,used);
        *lastKadr=number;
        blocked=false;
        return true;
    }

    // Only the operator-command path calls this; uncertainty must not turn into erase.
    bool prepareClear() {
        blocked=true;
        clearState=ClearFailed;
        bool empty;
        if(!inspectClear(empty)) return false;
        if(!empty) return startClear();
        clearState=Idle;
        return true;
    }

    bool beginAuthorizedEmpty() {
        blocked=true;
        if(!cleared()) return false;
        ResetPageBase();
        return true;
    }

    bool cleared() {
        bool empty;
        if(!inspectClear(empty) || !empty) return false;
        clearState=Idle;
        return true;
    }

    bool inspectClear(bool& empty) {
        if(!Base::detect()) return false;
        bool first,middle,last;
        if(!Base::blankChecked(0,first) || !Base::blankChecked(Base::Pages/2,middle) ||
           !Base::blankChecked(Base::Pages-1,last)) return false;
        empty=first && middle && last;
        return true;
    }

    bool startClear() {
        blocked=true;
        if(!Base::ensure() || Base::beginErase()) {
            clearState=ClearFailed;
            return false;
        }
        clearState=Erasing;
        return true;
    }
    bool checkReadReady() {
        if(clearState==ClearFailed || !Base::ensure() || !Base::ready()) return false;
        if(clearState==Erasing) {
            if((Base::status()&3) || !cleared()) {
                clearState=ClearFailed;
                return false;
            }
        }
        return true;
    }
};
} // namespace mx25

#ifdef __AVR__
namespace mx25 {
template<uint8_t spiNo,uint8_t pmuxAlt,uint8_t portCS,uint8_t bitCS,uint8_t serialNo>
struct AvrSpi {
    // Compile-time pin validation also works in the old AVR C++98 projects.
    typedef char ValidRoute[((spiNo==SP1 && (pmuxAlt==DEF0 || pmuxAlt==ALT1 || pmuxAlt==ALT2)) ||
                             (spiNo==SP0 && (pmuxAlt==DEF0 || pmuxAlt==ALT1))) ? 1 : -1];
    static SPI_t& spi() { return *(SPI_t*)(0x0940+0x20*spiNo); }
    static PORT_t& cs() { return *(PORT_t*)(0x0400+0x20*portCS); }
    AvrSpi() {
        cs().OUTSET=1<<bitCS;
        cs().DIRSET=1<<bitCS;
        PORTMUX.SPIROUTEA=(PORTMUX.SPIROUTEA & ~(3<<(spiNo*2))) | (pmuxAlt<<(spiNo*2));
        PORT_t* port=spiNo==SP1 ? (pmuxAlt==ALT2 ? &PORTB : &PORTC)
                                : (pmuxAlt==ALT1 ? &PORTE : &PORTA);
        const uint8_t bit=spiNo==SP1 ? (pmuxAlt==DEF0 ? 0 : 4) : (pmuxAlt==DEF0 ? 4 : 0);
        *(((volatile uint8_t*)port)+0x10+bit+1)=PORT_ISC_INTDISABLE_gc | PORT_PULLUPEN_bm;
        port->DIRSET=5<<bit;
        spi().CTRLB=SPI_SSD_bm;
    }
    static void select() {
        spi().CTRLA=SPI_CLK2X_bm|SPI_ENABLE_bm|SPI_MASTER_bm|SPI_PRESC_DIV4_gc;
        cs().OUTCLR=1<<bitCS;
    }
    static void finish() { cs().OUTSET=1<<bitCS; spi().CTRLA=0; }
    static uint8_t exchange(uint8_t b) {
        spi().DATA=b;
        while(!(spi().INTFLAGS & SPI_IF_bm)) {}
        return spi().DATA;
    }
    static void waitPoll() { _delay_us(50); }
    static void stream(uint32_t n) {
        uint16_t crc=0xffff;
        const bool switchClock=!Clock.HiSpeedReady;
        if(switchClock) {
            Clock.MAXInternalClock();
            MX25L256_Uart.setBaud_MAXFSPU();
        }
        MX25L256_Uart.noIntMode();
        MX25L256_Uart.disableRxD();
        MX25L256_Uart.enableTxD();
        for(uint8_t i=0;i<HEADER_LEN;++i) {
            MX25L256_Uart.write(MX25L256_Uart.buf[i]);
            crc=crc16next(crc,MX25L256_Uart.buf[i]);
        }
        spi().DATA=0;
        do {
            while(!(spi().INTFLAGS & SPI_IF_bm)) {}
            const uint8_t d=spi().DATA;
            if(--n) spi().DATA=0;
            MX25L256_Uart.writeFast(d);
            crc=crc16next(crc,d);
            MX25L256_Uart.writeWait();
        } while(n);
        MX25L256_Uart.write(crc);
        MX25L256_Uart.writeTxC2(crc>>8);
        MX25L256_Uart.disableTxD();
        MX25L256_Uart.intMode();
        MX25L256_Uart.enableRxD();
        if(switchClock) {
            Clock.RestoreExternalClock();
            MX25L256_Uart.resetBaud_MAXFSPU();
        }
    }
};
} // namespace mx25

template<uint8_t S,uint8_t M,uint8_t P,uint8_t B,uint8_t U>
struct flash_t : mx25::FlashDriver<mx25::AvrSpi<S,M,P,B,U> > {};
template<uint8_t S,uint8_t M,uint8_t P,uint8_t B,uint8_t U>
struct ram_t : mx25::Buffered<mx25::AvrSpi<S,M,P,B,U> > {};
#undef MX25L256_Uart
#undef SPI_UART_N
#endif
