"""GKI4tPoly_ZTS.X v1. Times in milliseconds, little endian."""
from typing import NamedTuple
import csv
import math
import struct
import time
import zlib
from pathlib import Path
from archive_zts import header, good, newest_first, export

BAUD = 125000
MASK = 0xffffffff
CARRIERS = ('16','10','7,2','5','3,6')
# ZBT-2k-UNI: Src/transmitter_zts.c, Src/myTIM7.c and Inc/format*_2k.h.
# Timer periods, not the rounded labels of the carrier selector.
HALF_US=(30720,49152,69508,98304,139016)
FORMATS={1:(39,0),2:(97,7),11:(39,4),12:(33,0),13:(33,4),30:(34,0),31:(34,1)}
CODEBOOKS=('№1','№2')

class FrameTiming(NamedTuple):
    data:int
    slots:int
    per_slot:int
    period_us:int

def frame_timing(fmt,carrier,ncod):
    if fmt not in FORMATS or carrier not in range(len(HALF_US)) or ncod not in (0,1):
        raise ValueError('Неподдерживаемый формат, несущая или кодировка')
    data,slots=FORMATS[fmt]
    per_slot=(3,2,2,1,1)[carrier] if fmt==2 else int(bool(slots))
    # Ncod selects SP/vector contents, both codebooks use 4 x 32 and 32 bits.
    period=(128+32*(data+slots*per_slot))*HALF_US[carrier]
    return FrameTiming(data,slots,per_slot,period)

NAMES = 'ZU AZ OTK MOTK GK Gx Gy Gz Hx Hy Hz Gmod Hmod T'.split()
FIELDS = ('utc elapsed_ms request_ms format carrier frame sp_ms flags tx rx total_ms '
          'reply_ms result status session sample age_ms flash_pct events').split()+NAMES+['ncod','frame_us','pause_vectors']
STATUS = ['данные','прогрев','повтор','запись','заполнена','ошибка Flash','нет возраста','нет сеанса']

def crc(data):
    c = 65535
    for b in data:
        c ^= b
        for _ in range(8):
            c = (c >> 1) ^ (0xa001 if c & 1 else 0)
    return c

def packet(data):
    return data + struct.pack('<H',crc(data))

def request(ms,fmt,carrier,frame,sp,flags):
    return packet(struct.pack('<BBBBHIIB',59,1,fmt,carrier,frame,ms&MASK,sp&MASK,flags))

def schedule(elapsed_us,period_us,mode):
    if mode != 'auto':
        return 0,0,int(mode=='wait')
    i = elapsed_us//period_us
    return (i+1)&65535, (i*period_us//1000)&MASK, 3

class Timeline:
    """First request after enabling the transmitter starts a new frame."""
    def __init__(self):
        self.start=None
        self.base=self.last=0

    def next(self,us,period,mode):
        if mode!='auto':
            self.start=None
            return schedule(us,period,mode)
        if self.start is None:
            self.start=us
            self.base=self.last
        index=(us-self.start)//period
        self.last=(self.base+index+1)&65535
        return self.last,((self.start+index*period)//1000)&MASK,3

def decode(raw):
    if len(raw)!=69:
        raise ValueError('нет ответа' if not raw else 'длина '+str(len(raw)))
    if raw[0]!=59:
        raise ValueError('чужая команда')
    if crc(raw):
        raise ValueError('CRC16')
    vals=struct.unpack('<BBHIH14fBH',raw)
    return dict(status=vals[1],session=vals[2],sample=vals[3],age_ms=vals[4],
                flash_pct=vals[-2],**dict(zip(NAMES,vals[5:-2])))

class Tracker:
    def __init__(self):
        self.last=None
        self.session=None
        self.repeats=self.skips=self.changes=self.bad=self.off=0

    def check(self,d):
        s,n,b,a,u=(d[k] for k in ('session','sample','status','age_ms','flash_pct'))
        notes=[]
        errors=[]
        if b&32: errors.append('ошибка Flash')
        if b&16: notes.append('Flash заполнена')
        if not b&8:
            self.off+=1
            if s and not b&48: errors.append('запись выключена')
        if (b&8 and (not s or b&48)) or bool(b&128)!=bool(not s) or (100<u<255):
            errors.append('статус архива')
        if bool(b&64)!=(a==65535) or bool(b&2)!=(n==0) or (not n and (b&5 or a!=65535)):
            errors.append('статус замера')
        if b&1:
            if not all(math.isfinite(d[k]) for k in NAMES):
                errors.append('NaN/Inf')
            elif not (0<=d['ZU']<=180 and all(0<=d[k]<360 for k in ('AZ','OTK','MOTK'))):
                errors.append('углы')
            for axis in 'GH':
                v=math.hypot(*(d[axis+k] for k in 'xyz'))
                if not math.isclose(v,d[axis+'mod'],rel_tol=1e-4,abs_tol=0.001):
                    errors.append(axis+'mod')
        elif n:
            errors.append('замер недостоверен')
        if not s:
            self.last=None
        elif s!=self.session:
            if self.session is not None:
                self.changes+=1
                if s!=self.session+1: errors.append('скачок сеанса')
            self.session=s
            notes.append('сеанс '+str(s))
            self.last=None
        if self.last is not None:
            prev,age=self.last
            if n<prev: errors.append('номер назад')
            if n>prev+1:
                self.skips+=n-prev-1
                notes.append('не опрошено '+str(n-prev-1))
            if n and n==prev:
                self.repeats+=1
                if not b&4 or a<age: errors.append('повтор/возраст')
            elif b&4:
                notes.append('повтор после пропуска')
        if s: self.last=(n,a)
        if errors: self.bad+=1
        return ', '.join(errors+notes)

def poll(port,origin,fmt,carrier,period,mode,limit,timeline=None):
    port.reset_input_buffer()
    us=(time.perf_counter_ns()-origin)//1000
    frame,sp,flags=(timeline.next if timeline else schedule)(us,period,mode)
    ms=(us//1000)&MASK
    tx=request(ms,fmt,carrier,frame,sp,flags)
    start=time.perf_counter_ns()
    if port.write(tx)!=17: raise IOError('Неполная отправка')
    raw=port.read(69)
    total=(time.perf_counter_ns()-start)/1e6
    delay=total-1.36
    d=dict(utc=time.strftime('%Y-%m-%dT%H:%M:%SZ',time.gmtime()),elapsed_ms=us//1000,
           request_ms=ms,format=fmt,carrier=carrier,frame=frame,sp_ms=sp,flags=flags,
           tx=tx.hex(),rx=raw.hex(),total_ms=round(total,3),reply_ms=round(delay,3) if len(raw)==69 else '')
    try:
        d.update(decode(raw))
        d['result']='поздно' if delay>limit else 'OK'
    except ValueError as e:
        d['result']=str(e)
    return d

STOP_PACKET = packet(b'\xf5' + bytes(4))
# WorkData_t: 91 bytes before charge_t, with temperature in float degrees.
BATTERY = struct.Struct('<BffBHfff')

def read_battery(port):
    tx=packet(bytes((0x37,115)))
    port.reset_input_buffer()
    if port.write(tx)!=len(tx): raise IOError('Неполная отправка 0x37')
    raw=port.read(118)
    if len(raw)!=118 or raw[0]!=0x37 or crc(raw):
        raise ValueError('Нет ответа 0x37 с верной CRC')
    if (raw[1]&0x7f)!=3:
        raise ValueError('ГКИ вне режима записи')
    status,used,left,pct,hours,temp,volts,current=BATTERY.unpack_from(raw,92)
    if not all(map(math.isfinite,(used,left,temp,volts,current))) or not 0<volts<=6 or pct>100:
        raise ValueError(f'Нет данных LTC2942 (статус 0x{status:02X})')
    return dict(volts=volts,current=current,temp=temp,used=used,left=left,pct=pct,hours=hours,status=status)

STATE_PACKET = packet(bytes((0x37,5)))
APP_IDLE = 4
APP_CLEAR_RAM = 1
ERASE_ERROR = 5
ERASE_PACKET = packet(b'\x3aGZ02')

def read_state(port,trace=None):
    # WorkData_t starts with AppState and the signed local frame counter.
    port.reset_input_buffer()
    if port.write(STATE_PACKET)!=len(STATE_PACKET):
        raise IOError('Неполная отправка запроса состояния 0x37')
    if trace: trace("TX",STATE_PACKET)
    raw=port.read(8)
    if trace: trace("RX",raw)
    if len(raw)!=8 or raw[0]!=0x37 or crc(raw):
        raise ValueError('Нет полного ответа 0x37 с верной CRC')
    return struct.unpack_from('<Bi',raw,1)

def stop_device(port,trace=None):
    # F5 is a broadcast. Retry only the state query, never the stop.
    port.reset_input_buffer()
    if port.write(STOP_PACKET)!=len(STOP_PACKET):
        raise IOError('Неполная отправка 0xF5')
    if trace: trace("TX",STOP_PACKET)
    port.flush()
    time.sleep(.12)
    for attempt in range(3):
        if attempt: time.sleep(.05)
        try:
            state,frame=read_state(port,trace)
        except ValueError as e:
            detail=str(e)
            continue
        if state==APP_IDLE:
            return frame
        detail=f'Состояние 0x{state:02X}, кадр ГКИ {frame}'
    raise IOError(f'0xF5 отправлена, остановка не подтверждена. {detail}. Проверь внешнее питание и прошивку ГКИ.')

FLASH_DIAG=packet(bytes((0x37,13,70,76)))
ERRORS=['готова','запись метки EEPROM','Flash занята','нестабильный или изменившийся JEDEC ID',
        'защита от записи','не установлен WEL','нет WIP после Chip Erase',
        'превышено время стирания','нет готовности после стирания','найдена нестёртая страница',
        'ошибка завершения проверки или EEPROM']

FLASH_LAYOUT=packet(bytes((0x37,17,70,76)))
CHIPS={bytes.fromhex('C2 20 19'):('MX25L25635F',131072),
       bytes.fromhex('C8 47 1A'):('GD25B512',262144)}
LEGACY_PAGES=131072

class FlashInfo(NamedTuple):
    state:int
    reason:int
    sr:int
    jedec:bytes
    marker:int
    checked:int
    pages:int
    legacy:bool

    @property
    def label(self):
        name=CHIPS.get(self.jedec,('Неизвестная Flash',0))[0]
        if self.legacy:
            return f'{name} • доступно 32 МиБ (старая прошивка)'
        return f'{name} • {self.pages//4096} МиБ' if self.pages else 'Объём не определён'

def probe_flash(port,trace=None,*,legacy=True):
    # Downloads may open the serial port without a timeout. Bound both probes.
    original=getattr(port,'timeout',None)
    try:
        port.timeout=.3
        for tx in ((FLASH_LAYOUT,FLASH_DIAG) if legacy else (FLASH_LAYOUT,)):
            port.reset_input_buffer()
            if port.write(tx)!=len(tx):raise IOError('Запрос диагностики не отправлен')
            if trace:trace('TX',tx)
            b=port.read(tx[1]+3)
            if trace:trace('RX',b)
            if not b:continue
            if len(b)!=tx[1]+3 or b[0]!=55 or b[12:14]!=b'FL' or crc(b):
                raise ValueError('Ошибка длины, сигнатуры или CRC диагностики Flash')
            fields=struct.unpack_from('<BBBB3sBI',b)[1:]
            old=tx==FLASH_DIAG
            pages=LEGACY_PAGES if old else struct.unpack_from('<I',b,14)[0]
            return FlashInfo(*fields,pages,old)
    finally:
        port.timeout=original
    return None

def flash_diag(port,trace=None):
    info=probe_flash(port,trace)
    if not info:return 'Нет ответа диагностики Flash. Проверь версию прошивки.'
    reason=info.reason
    msg=ERRORS[reason] if reason<len(ERRORS) else 'неизвестная ошибка'
    if info.legacy and reason==3:msg='неожиданный JEDEC ID для старой прошивки'
    if reason==9:msg+=f' {info.checked-1}'
    return f'{info.label} • Flash {reason} — {msg} • JEDEC {info.jedec.hex(" ").upper()} • SR {info.sr:02X} • EEPROM {info.marker:02X}'

def archive_capacity(port,progress,erase=False):
    info=probe_flash(port)
    if not info:
        if erase:raise IOError('Не удалось определить Flash. Стирание отменено.')
        progress('Нет диагностики Flash. Чтение по старому протоколу до 32 МиБ.')
        return LEGACY_PAGES
    if info.state not in (APP_IDLE,ERASE_ERROR) or info.sr&1:
        raise IOError('ГКИ занят. Дождись завершения операции или останови запись.')
    expected=262144 if info.jedec[2]==0x1a else LEGACY_PAGES
    if not info.legacy and info.pages!=expected:
        raise IOError(f'Недопустимый объём Flash или JEDEC {info.jedec.hex(" ").upper()}. Проверь прошивку.')
    if erase and info.legacy and expected!=LEGACY_PAGES:
        raise IOError('Для стирания 64 МиБ обнови прошивку ГКИ.')
    progress(info.label)
    return info.pages

def erase_flash(port,stop,progress,trace=None):
    state,_=read_state(port,trace)
    if state not in (APP_IDLE,ERASE_ERROR):
        raise IOError('Стирание не запущено. Останови прибор и проверь состояние по 0x37.')
    if stop.is_set(): raise InterruptedError
    capacity=archive_capacity(port,progress,erase=True)
    if stop.is_set(): raise InterruptedError
    port.reset_input_buffer()
    if port.write(ERASE_PACKET)!=len(ERASE_PACKET):
        raise IOError('Неполная отправка 0x3A')
    if trace: trace('TX',ERASE_PACKET)
    port.flush()
    start=time.monotonic()
    seen_busy=False
    lost=0
    while True:
        if stop.wait(1 if seen_busy else .15):
            raise IOError('Контроль прекращён. Стирание на ГКИ продолжается. Сохрани питание и проверь состояние по 0x37.')
        elapsed=int(time.monotonic()-start)
        if elapsed>(1200 if capacity>LEGACY_PAGES else 600):
            raise IOError('Истекло время контроля стирания. Проверь состояние по 0x37, сохрани питание.')
        try:
            state,_=read_state(port,trace)
        except ValueError:
            lost+=1
            if lost<5: continue
            raise IOError('Потеряна связь. Сохрани питание, проверь состояние ГКИ по 0x37.')
        lost=0
        if state==APP_CLEAR_RAM:
            seen_busy=True
            progress(f'Стирание и проверка {capacity//4096} МиБ   •   0x37 → 0x01   •   {elapsed} с   •   Не отключай питание')
        elif state==APP_IDLE and seen_busy:
            return
        elif state==ERASE_ERROR:
            raise IOError('Ошибка стирания 0x05. '+flash_diag(port,trace))
        else:
            raise IOError(f'Не подтверждено стирание Flash. Состояние 0x{state:02X}. Проверь версию прошивки.')

def read_block(port,page,count,capacity):
    if not 0<=page<capacity or not 0<count<=capacity-page:
        raise ValueError('Чтение за границей Flash')
    addr=page*256
    size=count*256
    tx=packet(struct.pack('<BII',49,addr,size))
    port.reset_input_buffer()
    port.timeout=0.4+size/10000
    if port.write(tx)!=11: raise IOError('Неполная отправка 0x31')
    raw=port.read(size+3)
    if len(raw)!=size+3 or raw[0]!=49 or crc(raw):
        raise IOError(f'Страница {page}. Нет полного ответа 0x31 с верной CRC. Проверь внешнее питание и нажми «Остановить прибор».')
    return raw[1:-2]

def used_pages(port,stop,capacity):
    # Same contiguous page allocation invariant as Journal::mount.
    lo,hi=0,capacity
    while lo<hi:
        if stop.is_set(): raise InterruptedError
        mid=(lo+hi)//2
        if read_block(port,mid,1,capacity)==b'\xff'*256: hi=mid
        else: lo=mid+1
    # A lost layout response must not silently truncate a full GD dump to 32 MiB.
    if lo==capacity==LEGACY_PAGES:
        info=probe_flash(port)
        if not info or info.pages!=capacity or (not info.legacy and info.jedec[2]==0x1a):
            raise IOError('Не удалось подтвердить границу 32 МиБ. Проверь связь и версию прошивки.')
    return lo

def save_flash(port,path,stop,progress):
    capacity=archive_capacity(port,progress)
    count=used_pages(port,stop,capacity)
    if not count: raise ValueError('В памяти нет записанных страниц.')
    partial=path.with_suffix('.raw.part')
    with partial.open('xb') as out:
        for start in range(0,count,16):
            if stop.is_set(): raise InterruptedError
            n=min(16,count-start)
            out.write(read_block(port,start,n,capacity))
            progress(f'Flash {capacity//4096} МиБ   •   {start+n} из {count} страниц   •   {(start+n)*100//count}%')
    partial.rename(path)
    return count

def read_tail(port,first_session,stop,progress):
    capacity=archive_capacity(port,progress)
    end=used_pages(port,stop,capacity)
    while end:
        if stop.is_set(): raise InterruptedError
        start=max(0,end-16)
        data=read_block(port,start,end-start,capacity)
        progress(f'Проверка Flash   •   страницы {start}–{end-1}')
        for page in range(end-1,start-1,-1):
            block=data[(page-start)*256:][:256]
            yield page,block
            if header(block,page) and struct.unpack_from('<H',block,4)[0]<=first_session:
                return
        end=start

def references(path):
    polls={}
    samples={}
    sessions=set()
    with open(path,encoding='utf-8-sig',newline='') as f:
        for d in csv.DictReader(f):
            if d['result']!='OK': continue
            s,n,a=(int(d[k]) for k in ('session','sample','age_ms'))
            if not s: continue
            sessions.add(s)
            t=int(d['request_ms'])
            polls[s,t]=tuple(int(d[k]) for k in ('frame','sp_ms','format','carrier','flags'))
            if n: samples.setdefault((s,n),(t,a,float(d['GK']) if int(d['status'])&1 else None))
    if not samples: raise ValueError('В журнале нет принятых замеров с номером сеанса.')
    return polls,samples,sessions

def verify(blocks,refs,out):
    polls,samples,sessions=refs
    found=set()
    headers=set()
    seen=set()
    count=matches=errors=anchors=0
    previous={}
    out.writerow('page session sample local_ms request_ms since_ms frame sp_ms quality sp_to_sample_ms delta_ms check gamma_count gamma_us gamma_k gamma_normalized gamma_received'.split())
    for p,b,problem in newest_first(blocks):
        if problem:
            out.writerow([p]+['']*10+[problem])
            errors+=1
            continue
        if header(b,p):
            sid=struct.unpack_from('<H',b,4)[0]
            if sid in headers: errors+=1
            headers.add(sid)
            if sid in previous and previous[sid]!=1: errors+=1
            continue
        if b[56:60] not in (b'ZSD1',b'ZSD2'):
            errors+=1
            out.writerow([p]+['']*10+['неизвестная страница'])
            continue
        s,n,local,frame,t,sp,since=struct.unpack_from('<HIIHIIH',b)
        q,fmt,carrier=struct.unpack_from('<HBB',b,52)
        if s not in sessions: continue
        count+=1
        reasons=[]
        if not n or (s in previous and previous[s]!=n+1) or s in headers:
            reasons.append('порядок')
        previous[s]=n
        key=(s,n)
        if key in seen: reasons.append('дубликат')
        seen.add(key)
        if key in samples: found.add(key)
        ref=polls.get((s,t)) if q&2 else None
        offset=delta=''
        label='вне опор'
        pulses=struct.unpack_from('<H',b,50)[0]
        duration=k=gamma=''
        received=samples[key][2] if key in samples else None
        if q&128:
            ticks,k=struct.unpack_from('<If',b,64)
            duration=ticks*128
            if not ticks or q&256 or not math.isfinite(k):
                reasons.append('недостоверное окно ГК')
            else:
                gamma=pulses*k*16384/ticks
                if received is not None and not math.isclose(gamma,received,rel_tol=1e-5,abs_tol=1e-6):
                    reasons.append('расхождение ГК')
        if q&32: reasons.append('кварц')
        if q&4 and not q&2: reasons.append('СП без опроса')
        if key in samples and not ref:
            reasons.append('нет опоры в журнале')
        if ref:
            flags=int(bool(q&8))+2*int(bool(q&4))
            if (frame,sp,fmt,carrier,flags)!=ref or since>5000:
                reasons.append('метка опроса')
            else:
                matches+=1
                label='опрос'
                if q&4:
                    offset=((t-sp)&MASK)+since
                    label='СП'
            if key in samples:
                tr,age,_=samples[key]
                if age!=65535:
                    delta=((tr-age-t-since+2**31)&MASK)-2**31
                    if abs(delta)>10: reasons.append('время >10 мс')
        if not reasons and label=='СП': anchors+=1
        if reasons: errors+=1
        out.writerow([p,s,n,local,t,since,frame,sp,q,offset,delta,', '.join(reasons) or label,pulses,duration,k,gamma,received])
    for s,n in sorted(samples.keys()-found):
        out.writerow(['',s,n]+['']*8+['нет в архиве'])
    missing=len(samples)-len(found)
    missing_headers=len(sessions-headers)
    return dict(pages=count,found=len(found),missing=missing,headers=missing_headers,
                errors=errors,matched=matches,sp=anchors)

