import csv,io,struct,subprocess,threading,unittest,tempfile
from pathlib import Path
from unittest.mock import patch
import protocol as p

class Port:
    def __init__(self,data):
        self.data=data
    def reset_input_buffer(self): pass
    def write(self,tx):
        assert not p.crc(tx)
        if tx==p.FLASH_LAYOUT:
            self.data_out=p.packet(bytes.fromhex('37 04 00 00 c2 20 19 ff 00 00 00 00 46 4c 00 00 02 00'))
        elif tx[0]==49:
            _,addr,n,_=struct.unpack('<BIIH',tx)
            self.data_out=p.packet(b'1'+self.data[addr:addr+n].ljust(n,b'\xff'))
        else:
            self.data_out=self.data
        return len(tx)
    def read(self,n): return self.data_out[:n]

class Test(unittest.TestCase):
    def test_golden(self):
        self.assertEqual(p.request(205325,13,0,5,205000,3).hex(),'3b010d0005000d220300c8200300038bac')
        a=bytes.fromhex('3B090F00640000004B000000B4420000F1420000354200008743000048410000000000107AC400000000000000000000000080A4354700107A4480A43547000016422A905E')
        d=p.decode(a)
        self.assertEqual((d['session'],d['sample'],d['age_ms'],d['Hmod']),(15,100,75,46500.5))
        for raw in [a[:-1],a[:-1]+b'x',b'',b'7'+a[1:]]:
            self.assertRaises(ValueError,p.decode,raw)
        for ns,expected in [(13360000,'OK'),(13360001,'поздно')]:
            with patch('protocol.time.perf_counter_ns',side_effect=[0,0,ns]):
                self.assertEqual(p.poll(Port(a),0,13,0,41000000,'auto',12)['result'],expected)
        tr=p.Tracker()
        self.assertIn('сеанс',tr.check(d))
        tr.check(dict(d,status=13,age_ms=90))
        tr.check(dict(d,sample=103))
        self.assertEqual((tr.bad,tr.repeats,tr.skips),(0,1,2))
        tr.check(dict(d,sample=1,status=33))
        self.assertEqual(tr.bad,1)

    def test_frame_periods(self):
        # Total 32-bit intervals, including four for SP, from ZBT-2k-UNI.
        lengths={1:[43]*5,2:[122,115,115,108,108],11:[47]*5,
                 12:[37]*5,13:[41]*5,30:[38]*5,31:[39]*5}
        for fmt,lens in lengths.items():
            for carrier,vector_us in enumerate((983040,1572864,2224256,3145728,4448512)):
                for ncod in (0,1):
                    t=p.frame_timing(fmt,carrier,ncod)
                    period=vector_us*lens[carrier]
                    self.assertEqual(t.period_us,period)
                    clock=p.Timeline()
                    self.assertEqual(clock.next(0,period,'auto'),(1,0,3))
                    self.assertEqual(clock.next(period-1,period,'auto'),(1,0,3))
                    self.assertEqual(clock.next(period,period,'auto'),(2,period//1000,3))
                    self.assertEqual(clock.next(period*10000,period,'auto'),(10001,(period*10)&p.MASK,3))
        for args in [(3,0,0),(1,-1,0),(1,5,0),(13,0,2)]:
            self.assertRaises(ValueError,p.frame_timing,*args)

    def test_schedule(self):
        self.assertEqual(p.schedule(2100000,2097152,'auto'),(2,2097,3))
        self.assertEqual(p.schedule(1,1000,'off'),(0,0,0))
        self.assertEqual(p.schedule(1,1000,'wait'),(0,0,1))
        self.assertEqual(p.schedule(65535*1000,1000,'auto'),(0,65535,3))

        clock=p.Timeline()
        self.assertEqual(clock.next(1500,4000,'auto'),(1,1,3))
        self.assertEqual(clock.next(6100,4000,'auto'),(2,5,3))
        self.assertEqual(clock.next(7100,4000,'off'),(0,0,0))
        self.assertEqual(clock.next(16200,4000,'auto'),(3,16,3))

    def test_window(self):
        import zts_app as app
        import time
        raw=p.packet(struct.pack('<BBHIH14fB',59,9,1,2,100,*([0.0]*14),5))
        class MockPort(Port):
            def __enter__(self): return self
            def __exit__(self,*args): pass
        with tempfile.TemporaryDirectory() as tmp, patch.object(app,'BASE',Path(tmp)), patch.object(app.serial,'Serial',return_value=MockPort(raw)):
            root=app.tk.Tk()
            root.withdraw()
            gui=app.App(root)
            self.assertIn('40,304640',gui.timing['text'])
            gui.car.set('5')
            self.assertIn('128,974848',gui.timing['text'])
            gui.fmt.set('2')
            gui.car.set('16')
            gui.code.set('№2')
            self.assertIn('119,930880',gui.timing['text'])
            self.assertIn('7 × 3',gui.timing['text'])
            gui.port.set('TEST')
            gui.interval.set('100')
            gui.start()
            def wait(pred):
                end=time.monotonic()+3
                while time.monotonic()<end:
                    root.update()
                    if pred(): return
                    time.sleep(.005)
                self.fail('UI timeout')
            wait(lambda:len(gui.grid.get_children())>=2)
            gui.toggle()
            gui.toggle()
            gui.cancel.set()
            wait(lambda:not gui.running)
            self.assertEqual(str(gui.cards[3]['text']),'2')
            self.assertEqual(p.references(next(Path(tmp).glob('logs/*.csv')))[2],{1})
            with next(Path(tmp).glob('logs/*.csv')).open(encoding='utf-8-sig') as f:
                row=next(csv.DictReader(f))
                self.assertEqual((row['ncod'],row['frame_us'],row['pause_vectors']),('1','119930880','21'))
                self.assertEqual(len(bytes.fromhex(row['tx'])),17)
            root.destroy()

    def test_firmware(self):
        queries=[]
        for i in range(8):
            t=i*2097
            frame,sp,flags=p.schedule(t*1000,4100000,'auto')
            queries.append(p.request(t,13,2,frame,sp,flags))
        result=subprocess.check_output([str(Path('fixture.exe').resolve())],input=b''.join(queries))
        flash=result[8*69:]
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/'test.csv'
            tr=p.Tracker()
            with path.open('w',newline='') as f:
                w=csv.DictWriter(f,fieldnames=p.FIELDS)
                w.writeheader()
                for i,tx in enumerate(queries):
                    port=Port(result[69*i:][:69])
                    with patch('protocol.time.perf_counter_ns',side_effect=[i*2097000000,0,9000000]):
                        d=p.poll(port,0,13,2,4100000,'auto',12)
                    self.assertEqual(d['tx'],tx.hex())
                    if i%4>=2: self.assertEqual(d['GK'],20.0)
                    tr.check(d)
                    w.writerow(d)
            refs=p.references(path)
        self.assertEqual((tr.changes,tr.bad),(1,0))
        def verify(buf):
            blocks=p.read_tail(Port(buf),1,threading.Event(),lambda s:None)
            return p.verify(blocks,refs,csv.writer(io.StringIO()))
        self.assertEqual(verify(flash),dict(pages=6,found=4,missing=0,headers=0,errors=0,matched=6,sp=6))
        broken=bytearray(flash)
        broken[256+16]^=1
        self.assertEqual(verify(broken)['missing'],1)
        struct.pack_into('<I',broken,316,p.zlib.crc32(broken[256:316]))
        struct.pack_into('<I',broken,328,p.zlib.crc32(broken[256:328]))
        self.assertEqual(verify(broken)['errors'],1)
        self.assertEqual(verify(broken)['sp'],5)
        for j in range(1,4):
            self.assertEqual(struct.unpack_from('<H',flash,256+(j-1)*76+50)[0],40*j)
            self.assertEqual(struct.unpack_from('<If',flash,256+(j-1)*76+64),(8192*j,0.25))
        broken=bytearray(flash)
        broken[320]^=1
        self.assertEqual(verify(broken)['missing'],1)
        struct.pack_into('<I',broken,320,16384)
        struct.pack_into('<I',broken,328,p.zlib.crc32(broken[256:328]))
        self.assertEqual(verify(broken)['errors'],1)

if __name__=='__main__':unittest.main()

