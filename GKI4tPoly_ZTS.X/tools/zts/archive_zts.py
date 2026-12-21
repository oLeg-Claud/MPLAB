"""Shared decoder for physical MX25L25635F and GD25B512 pages, old and packed sessions."""
import csv, struct, sys, zlib

BLANK = b'\xff'*256

def good(b):
    if len(b)<64 or struct.unpack_from('<I',b,60)[0]!=zlib.crc32(b[:60]):
        return False
    if b[56:60]==b'ZSD2' or (b[56:60]==b'ZSD1' and b[52]&128):
        return len(b)>=76 and struct.unpack_from('<I',b,72)[0]==zlib.crc32(b[:72])
    return True

def header(b,p):
    if len(b)!=256 or b[:2]!=b'GZ': return False
    sid,ver,addr=struct.unpack_from('<HHI',b,4)
    return bool(sid and addr==p and (b[:4],ver,b[56:60]) in
        ((b'GZ01',1,b'ZSH1'),(b'GZ02',2,b'ZSH2')) and good(b))

def records(pages):
    """Forward pages -> (starting page, header or record, diagnostic)."""
    packed=False
    tail=b''
    prev=None
    ended=False
    for p,b in pages:
        if len(b)!=256:
            yield p,b'', 'Incomplete page'
            break
        if b==BLANK:
            ended=True
            continue
        if ended or (prev is not None and prev+1!=p):
            yield p,b'', 'Gap in archive'
            packed=False
            tail=b''
            ended=False
        prev=p
        if header(b,p):
            if tail and tail.strip(b'\xff'):
                yield p-1,b'', 'Incomplete record at session end'
            tail=b''
            packed=b[:4]==b'GZ02'
            yield p,b,''
        elif not packed:
            if b[56:60]==b'ZSD1' and good(b):
                yield p,b,''
            else:
                yield p,b'', 'Bad page or CRC'
        else:
            data=tail+b
            start=p*256-len(tail)
            i=0
            while i+76<=len(data):
                rec=data[i:i+76]
                pos=(start+i)//256
                if rec==BLANK[:76] and not data[i:].strip(b'\xff'):
                    i=len(data)
                    packed=False
                    break
                if rec[56:60]!=b'ZSD2' or not good(rec):
                    yield pos,b'', 'Bad packed record or CRC'
                else:
                    yield pos,rec,''
                i+=76
            tail=data[i:]
    if tail and tail.strip(b'\xff'):
        yield prev,b'', 'Incomplete record at session end'

def newest_first(blocks):
    # COM and dump checks fetch pages in reverse. Buffer at most one
    # physical session, then walk its 76-byte slots backwards.
    chunks=[]
    top=None
    for p,b in blocks:
        if top is not None and p!=top-1:
            yield p,b'', 'Gap in archive'
        top=p
        if not header(b,p):
            chunks.append((p,b))
            continue
        if b[:4]==b'GZ02':
            data=b''.join(block for _,block in reversed(chunks))
            n,rest=divmod(len(data),76)
            if rest and data[n*76:].strip(b'\xff'):
                yield p+1+n*76//256,b'', 'Incomplete record at session end'
            padding=True
            for i in reversed(range(n)):
                rec=data[i*76:i*76+76]
                if padding and rec==BLANK[:76]: continue
                padding=False
                pos=p+1+i*76//256
                if rec[56:60]!=b'ZSD2' or not good(rec):
                    yield pos,b'', 'Bad packed record or CRC'
                else:
                    yield pos,rec,''
        else:
            for pos,rec in chunks:
                if rec[56:60]!=b'ZSD1' or not good(rec):
                    yield pos,b'', 'Bad page or CRC'
                else:
                    yield pos,rec,''
        chunks.clear()
        yield p,b,''
    for pos,_ in chunks:
        yield pos,b'', 'Missing header'

def export(raw, out, err=None):
    out.writerow("page session sample local_ms frame request_ms sp_ms since_poll_ms ax ay az hx hy hz temp_c gamma_count quality format carrier uid reset build calibration_crc gamma_ticks gamma_us gamma_k gamma_normalized".split())
    if err is None: err=sys.stderr
    session = number = errors = 0
    for pos,block,problem in records(enumerate(iter(lambda:raw.read(256),b''))):
        if problem:
            print(problem,pos,file=err)
            errors+=1
            continue
        tag=block[56:60]
        if tag in (b'ZSH1', b'ZSH2'):
            magic, sid, ver, addr, ms, cal, uid, reset, build = struct.unpack_from('<4sHHIII16sB19s', block)
            if sid <= session:
                print("Invalid header", pos, file=err)
                errors += 1
                session = 0
                continue
            session, number = sid, 0
            meta = [uid.hex(),reset,build.rstrip(b'\0').decode('ascii','replace'),f'{cal:08X}']
        elif tag in (b'ZSD1', b'ZSD2'):
            fields = list(struct.unpack_from('<HIIHIIH7fHHBB', block))
            sid, seq = fields[:2]
            if not session or sid != session or seq <= number:
                print("Orphan or duplicate", pos, file=err)
                errors += 1
                continue
            if seq != number+1:
                print("Missing sample before", pos, file=err)
                errors += 1
            number = seq
            quality = fields[15]
            if not quality & 4:
                fields[3] = fields[5] = ''
            if not quality & 2:
                fields[4] = fields[6] = fields[16] = fields[17] = ''
            extra = ['', '', '', '']
            if quality & 128:
                ticks,k,window_crc = struct.unpack_from('<IfI',block,64)
                if zlib.crc32(block[:72]) != window_crc:
                    print("Bad gamma extension CRC",pos,file=err)
                    errors += 1
                    continue
                normalized = fields[14]*k*16384/ticks if ticks and not quality & 256 else ''
                extra = [ticks,ticks*128,k,normalized]
            out.writerow([pos,*fields,*meta,*extra])
        else:
            print("Unknown page",pos,file=err)
            errors += 1
    if not session:
        print("No valid session",file=err)
        return 1
    return int(bool(errors))

