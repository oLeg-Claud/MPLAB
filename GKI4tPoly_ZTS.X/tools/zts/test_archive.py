import csv
import io
import struct
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest.mock import patch
import archive_zts as archive
import protocol as proto
import zts_app as app
from test_battery import Device

class Eraser(Device):
    def __init__(self,states):
        super().__init__()
        self.states=iter(states)
    def write(self,tx):
        if tx==proto.FLASH_LAYOUT:
            if getattr(self,'old',False):self.reply=b''
            else:self.reply=proto.packet(bytes.fromhex('37 04 00 00 c8 47 1a ff 00 00 00 00 46 4c 00 00 04 00'))
            return len(tx)
        if tx==proto.FLASH_DIAG:
            self.reply=proto.packet(bytes.fromhex('37 05 03 00 ef 40 19 a6 00 00 00 00 46 4c'))
            return len(tx)
        if tx==bytes.fromhex('3A 47 5A 30 32 5D 77'):
            self.commands.append(58)
        else:
            assert tx==bytes.fromhex('37 05 D7 83')
            self.commands.append(55)
            s=next(self.states)
            self.reply=proto.packet(struct.pack('<BBi',55,s,123)) if s is not None else b''
        return len(tx)

class ArchiveTests(unittest.TestCase):
    def test_diag(self):
        dev=Eraser([])
        self.assertIn('64 МиБ',proto.flash_diag(dev))
        dev.old=True
        text=proto.flash_diag(dev)
        self.assertIn('EF 40 19',text)
        self.assertIn('неожиданный',text)
    def test_erase(self):
        for states,ok in [([4,1,1,4],True),([4,1,None,4],True),([5,1,4],True),
                           ([4,4],False),([4,5],False),([4,1,5],False),
                           ([4,1]+[None]*5,False),([3],False),([1],False),([0x84],False)]:
            dev=Eraser(states)
            stop=threading.Event()
            with patch.object(stop,'wait',return_value=False):
                if ok:proto.erase_flash(dev,stop,lambda s:None)
                else:self.assertRaises(IOError,proto.erase_flash,dev,stop,lambda s:None)
            self.assertEqual(dev.commands.count(58),int(states[0] in (4,5)))
            self.assertEqual(dev.commands.count(55),len(states))

    def test_ui_erase(self):
        dev=Eraser([4,1,4])
        with tempfile.TemporaryDirectory() as tmp, patch.object(app,'BASE',Path(tmp)), patch.object(app.serial,'Serial',return_value=dev), patch.object(app.messagebox,'askyesno',side_effect=[False,True]), patch.object(app.messagebox,'showerror') as err:
            root=app.tk.Tk()
            root.withdraw()
            try:
                gui=app.App(root)
                gui.port.set('TEST')
                gui.erase.invoke()
                self.assertFalse(dev.commands)
                gui.erase.invoke()
                self.assertTrue(gui.erase.instate(['disabled']))
                end=time.monotonic()+4
                while gui.running and time.monotonic()<end:
                    root.update()
                    time.sleep(.01)
                self.assertFalse(gui.running)
                self.assertFalse(err.called)
                self.assertEqual(dev.commands,[55,58,55,55])
                self.assertEqual(gui.cards[5]['text'],'0%')
                self.assertIn('стёрта и проверена',gui.info['text'])
                log=(Path(tmp)/'logs/control.log').read_text('utf8')
                self.assertIn('TX 3A 47 5A 30 32 5D 77',log)
                self.assertEqual(log.count('TX 37 05 D7 83'),3)
            finally: root.destroy()

    def test_sizes(self):
        class Chip(Device):
            def write(self,tx):
                if tx==proto.FLASH_LAYOUT:
                    self.reply=proto.packet(struct.pack('<BBBB3sBI2sI',55,4,0,0,self.jedec,255,0,b'FL',self.pages))
                else:
                    assert tx[0]==49 and not proto.crc(tx)
                    _,addr,size,_=struct.unpack('<BIIH',tx)
                    assert addr+size<=self.pages*256
                    self.reply=proto.packet(b'1'+(b'X' if addr<self.used*256 else bytes([255]))*size)
                return len(tx)
        dev=Chip()
        for dev.jedec,dev.pages in [(bytes.fromhex('c22019'),131072), (bytes.fromhex('ef4019'),131072),
                                    (b'XYZ',131072), (bytes.fromhex('c2201a'),262144),
                                    (bytes.fromhex('c8471a'),262144)]:
            self.assertEqual(proto.archive_capacity(dev,lambda _:None),dev.pages)
            self.assertEqual(proto.archive_capacity(dev,lambda _:None,erase=True),dev.pages)
            for dev.used in {0,1,131071,131072,dev.pages-1,dev.pages,min(dev.pages,131073)}:
                self.assertEqual(proto.used_pages(dev,threading.Event(),dev.pages),dev.used)
            dev.used=dev.pages
            self.assertEqual(proto.read_block(dev,dev.pages-1,1,dev.pages),b'X'*256)
            with self.assertRaises(ValueError):proto.read_block(dev,dev.pages-1,2,dev.pages)
            with self.assertRaises(ValueError):proto.read_block(dev,-1,1,dev.pages)
        dev.pages=131072
        with self.assertRaises(IOError):proto.archive_capacity(dev,print)
        dev.jedec=b'XYZ'
        dev.pages=262144
        with self.assertRaises(IOError):proto.archive_capacity(dev,print,erase=True)
        with patch.object(dev,'read',return_value=bytes(20)):
            with self.assertRaises(ValueError):proto.archive_capacity(dev,print)

    def test_legacy_capacity(self):
        dev=Device()
        def reply(n):
            if n==20:return b''
            return proto.packet(bytes.fromhex('37 04 00 00 c8 47 1a ff 00 00 00 00 46 4c'))
        with patch.object(dev,'read',side_effect=reply):
            self.assertEqual(proto.archive_capacity(dev,lambda _:None),131072)
            self.assertRaises(IOError,proto.archive_capacity,dev,print,True)
        with patch.object(dev,'read',return_value=b''):
            self.assertRaises(IOError,proto.archive_capacity,dev,print,True)
        self.assertNotIn(58,dev.commands)

    def test_packed(self):
        # Use the actual C++ writer, including all record-to-page alignments.
        for name,expected in [('fixture',128),('mixed',17)]:
            path=Path('../../dist/zts')/(name+'.raw')
            data=path.read_bytes()
            dev=Device()
            dev.memory=data
            tail=proto.read_tail(dev,1,threading.Event(),lambda _:None)
            seq=[(p,b) for p,b,e in archive.newest_first(tail) if not e]
            forward=list(archive.records(enumerate(data[i:i+256] for i in range(0,len(data),256))))
            self.assertFalse(any(e for _,_,e in forward))
            self.assertEqual(seq,[(p,b) for p,b,_ in reversed(forward)])
            out=io.StringIO()
            self.assertEqual(archive.export(io.BytesIO(data),csv.writer(out)),0)
            rows=list(csv.DictReader(io.StringIO(out.getvalue())))
            self.assertEqual(len(rows),expected)
            if name=='mixed':
                self.assertEqual(rows[0]['gamma_normalized'],'')
                self.assertEqual(rows[1]['gamma_normalized'],'20.0')
                self.assertEqual(rows[-1]['sample'],'15')
            else:
                self.assertEqual([int(r['page']) for r in rows],[1+i*76//256 for i in range(128)])
                broken=bytearray(data)
                broken[512]^=1 # fourth record spans two pages
                out=io.StringIO()
                self.assertEqual(archive.export(io.BytesIO(broken),csv.writer(out),io.StringIO()),1)
                self.assertEqual([int(r['sample']) for r in csv.DictReader(io.StringIO(out.getvalue()))],
                                 [n for n in range(1,129) if n!=4])
                out=io.StringIO()
                self.assertEqual(archive.export(io.BytesIO(data[:512]),csv.writer(out),io.StringIO()),1)
                self.assertEqual(len(out.getvalue().splitlines()),4)

if __name__=='__main__': unittest.main()
