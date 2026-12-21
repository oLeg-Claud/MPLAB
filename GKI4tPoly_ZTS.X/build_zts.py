"""Reproducible offline AVR build using this clone's MPLAB flags. No programmer."""
from pathlib import Path
from subprocess import run
import os,re,shlex
os.chdir(Path(__file__).resolve().parent)
out=Path('dist/zts')
out.mkdir(parents=True, exist_ok=True)
import shutil,sys
meta=out/'meta'
meta.mkdir(exist_ok=True)
# The calibration model includes DataRtc.h. Only change the exported archive layout.
src=Path('_I/DataRtc.h').read_bytes()
end=src.index(b'} RamData_t;')
src=src[:src.rindex(b'{',0,end)+1]+b'\n    uint8_t Page[256];\n'+src[end:]
(meta/'DataZts.h').write_bytes(src.replace(b'RTC UNI',b'ZTS 3B v1').replace(b'InclGK5',b'InclGK5ZTS'))
for name in ['Patern.h','meta.xsl']:
    shutil.copyfile(Path('_I')/name,meta/name)
target=meta/'MetaZts.h'
target.unlink(missing_ok=True)
run([Path('../h2meta.exe').resolve(),'DataZts.h','MetaZts.h','Patern.h','newFormat'],cwd=meta,check=True)
# The runtime metadata reply patches the RamSize word at size-6.
if not (meta/'MetaZts.h.bin').read_bytes().endswith(bytes([161,32,0,130,7,19,131])):
    raise RuntimeError('Unexpected RamSize tag offset in metadata')
shutil.copyfile(target,'_I/MetaZts.h')
if '--metadata' in sys.argv:
    sys.exit()
local=Path('nbproject/Makefile-local-default.mk').read_text(errors='replace')
def setting(k):
    return re.search('^'+k+'=(.+)$',local,re.M)[1].strip('"')
cc=Path(setting('MP_CPPC'))
dfp=Path(setting('DFP_DIR'))
flags=Path('nbproject/Makefile-default.mk').read_text(errors='replace')
args=shlex.split(re.search(r'(-funsigned-char .*?) -MD ',flags)[1])
common=['-mmcu=avr128db48','-I'+str(dfp/'include'),'-B'+str(dfp/'gcc/dev/avr128db48'),'-I_I','-I../_Inc']
objs=[]
for name in ['../_Lib/crc.S','../_Lib/protected_io.S','serial_zts.cpp','main.cpp']:
    obj=out/(Path(name).stem+'.o')
    opts=args+['-fno-strict-aliasing'] if name.endswith('cpp') else []
    run([cc,*common,*opts,'-c',name,'-o',obj],check=True)
    objs.append(obj)
elf=out/'GKI4tPoly_ZTS.elf'
run([cc,*common,'-T','../avrxmega4.x','-Wl,-section-start=.text=0x2000','-Wl,--gc-sections',*objs,'-lm','-o',elf],check=True)
run([cc.with_name('avr-size.exe'),elf],check=True)
for fmt,ext in [('ihex','hex'),('binary','bin')]:
    run([cc.with_name('avr-objcopy.exe'),'-O',fmt,'-R','.eeprom','-R','.fuse','-R','.lock',elf,elf.with_suffix('.'+ext)],check=True)
