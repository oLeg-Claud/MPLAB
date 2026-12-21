import struct
import tempfile
import threading
import time
import unittest
from pathlib import Path
from unittest.mock import patch
import protocol as p
import zts_app as app

class Device:
    def __init__(self):
        self.commands=[]
        self.memory=bytes(range(256))*19
        self.active=False
        self.reply=b''
        self.ignore_stop=False
    def __enter__(self): return self
    def __exit__(self,*args): pass
    def reset_input_buffer(self): self.reply=b''
    def flush(self): pass
    def write(self,tx):
        assert not p.crc(tx)
        self.commands.append(tx[0])
        if tx[0]==0x3b:
            self.active=True
            self.reply=p.packet(struct.pack('<BBHIH14fB',59,9,3,2,30,*([0.0]*14),5))
        elif tx==bytes.fromhex('37 05 d7 83'):
            self.reply=p.packet(struct.pack('<BBi',55,0x83 if self.active else 4,123456))
        elif tx==p.FLASH_LAYOUT:
            self.reply=p.packet(bytes.fromhex('37 04 00 00 c8 47 1a ff 00 00 00 00 46 4c 00 00 04 00'))
        elif tx==p.FLASH_DIAG:
            self.reply=b''
        elif tx[0]==0x37:
            assert tx==p.packet(bytes([55,115])) and self.active
            self.reply=p.packet(bytes([55,131])+bytes(90)+struct.pack('<BffBHfff',0,1.25,3.75,75,123,-12.5,3.625,30))
        elif tx[0]==0xf5:
            assert tx==bytes.fromhex('f5 00 00 00 00 a8 15')
            if not self.ignore_stop:self.active=False
        elif tx[0]==0x31:
            if not self.active:
                start,size=struct.unpack_from('<II',tx,1)
                self.reply=p.packet(b'1'+self.memory[start:start+size].ljust(size,b'\xff'))
        else: raise AssertionError(tx)
        return len(tx)
    def read(self,n):return self.reply[:n]

class BatteryTests(unittest.TestCase):
    def test_battery_crc_and_stop(self):
        dev=Device()
        dev.active=True
        d=p.read_battery(dev)
        self.assertEqual(d,dict(volts=3.625,temp=-12.5,current=30,pct=75,hours=123,left=3.75,used=1.25,status=0))
        with patch.object(dev,'read',return_value=dev.reply[:-1]+bytes([dev.reply[-1]^1])):
            with self.assertRaises(ValueError):p.read_battery(dev)
        dev.ignore_stop=True
        with self.assertRaises(IOError):p.stop_device(dev)
        self.assertTrue(dev.active)
        dev.ignore_stop=False
        p.stop_device(dev)
        self.assertFalse(dev.active)

    def test_short_state(self):
        dev=Device()
        def reply(state):
            return p.packet(struct.pack('<BBi',55,state,-10))
        with patch.object(p.time,'sleep'):
            for data in [b'', reply(4)[:-1],reply(4)[:-1]+b'X',reply(0x84),reply(3),p.packet(bytes([49,4,0,0,0,0]))]:
                dev.commands.clear()
                with patch.object(dev,'read',return_value=data):
                    with self.assertRaises(IOError):p.stop_device(dev)
                self.assertEqual(dev.commands,[245,55,55,55])
            with patch.object(dev,'read',side_effect=[b'',reply(3),reply(4)]):
                self.assertEqual(p.stop_device(dev),-10)

    def test_no_incomplete_dump(self):
        dev=Device()
        stop=threading.Event()
        with tempfile.TemporaryDirectory() as folder:
            out=Path(folder)/'dump.raw'
            with self.assertRaises(InterruptedError):
                p.save_flash(dev,out,stop,lambda s:stop.set())
            self.assertFalse(out.exists())
            dev.memory=b''
            with self.assertRaises(ValueError):
                p.save_flash(dev,out,threading.Event(),lambda _:None)

    def test_ui_stop_and_download(self):
        dev=Device()
        with tempfile.TemporaryDirectory() as tmp, patch.object(app,'BASE',Path(tmp)), patch.object(app.serial,'Serial',return_value=dev), patch.object(app.messagebox,'askokcancel',return_value=True) as confirm, patch.object(app.messagebox,'showerror') as error:
            root=app.tk.Tk()
            root.withdraw()
            gui=app.App(root)
            gui.port.set('TEST')
            def wait(fn):
                limit=time.monotonic()+3
                while time.monotonic()<limit:
                    root.update()
                    if fn():return
                    time.sleep(.01)
                self.fail(str(error.call_args))
            try:
                gui.run.invoke()
                wait(lambda:'3.625' in gui.battery['text'])
                gui.pause.invoke()
                gui.device.invoke()
                wait(lambda:not gui.running)
                self.assertIn('Остановка подтверждена по 0x37',gui.status['text'])
                self.assertIn('выключен (0x04)',gui.info['text'])
                self.assertIn('Кадр ГКИ 123456',gui.clock['text'])
                self.assertEqual(dev.commands,[55,59,55,245,55])
                self.assertIn('64 МиБ',gui.flash_title['text'])
                self.assertIn('TX F5 00 00 00 00 A8 15',gui.wire['text'])
                self.assertIn('TX 37 05 D7 83',gui.wire['text'])
                self.assertIn('RX 37 04',gui.wire['text'])
                gui.query.invoke()
                wait(lambda:not gui.running)
                self.assertEqual(dev.commands[-2:],[55,55])
                self.assertIn('CRC верна',gui.status['text'])
                self.assertIn('выключен',gui.info['text'])
                self.assertEqual((Path(tmp)/'logs/control.log').read_text('utf8').count('TX 37 05 D7 83'),2)
                gui.save.invoke()
                wait(lambda:not gui.running)
                self.assertEqual(next(Path(tmp).glob('logs/*.raw')).read_bytes(),dev.memory)
                self.assertNotIn(59,dev.commands[2:])
                gui.run.invoke()
                wait(lambda:dev.active)
                gui.stop.invoke()
                wait(lambda:not gui.running)
                self.assertTrue(dev.active)
                gui.device.invoke()
                wait(lambda:not gui.running)
                self.assertFalse(dev.active)
                confirm.assert_not_called()
                self.assertFalse(error.called)
            finally: root.destroy()

if __name__=='__main__':unittest.main()
