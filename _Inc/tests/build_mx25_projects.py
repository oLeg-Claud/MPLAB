"""Compile and link all current MX25 projects without touching MPLAB outputs."""
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import re, shlex, tempfile, subprocess

root=Path(__file__).resolve().parents[2]
settings=(root/'GKI4tPoly_ZTS.X/nbproject/Makefile-local-default.mk').read_text(errors='replace')
def setting(key):
    return Path(re.search('^'+key+'=(.*)$',settings,re.M)[1].strip('"'))
cc=setting('MP_CPPC')
dfp=setting('DFP_DIR')
def build(mk):
    project=mk.parents[1]
    text=mk.read_text(errors='replace')
    src=re.search('^SOURCEFILES=(.*)$',text,re.M)[1].split()
    args=shlex.split(re.search(r'(-funsigned-char .*?) -MD ',text)[1])
    common=['-mmcu=avr128db48','-I'+str(dfp/'include'),'-B'+str(dfp/'gcc/dev/avr128db48'),'-I_I','-I../_Inc']
    def run(argv):
        return subprocess.run(argv,cwd=project,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,encoding='utf8',errors='replace',check=True).stdout
    name=project.name+'/'+mk.stem
    try:
        with tempfile.TemporaryDirectory() as tmp:
            objs=[]
            for f in src:
                obj=Path(tmp)/(Path(f).stem+'.o')
                opts=args+['-fno-strict-aliasing'] if f.endswith('.cpp') else []
                log=run([cc,*common,*opts,'-c',f,'-o',obj])
                if 'mx25l256.hpp:' in log:print(name,log[:800])
                objs.append(obj)
            elf=Path(tmp)/'image.elf'
            run([cc,*common,'-T','../avrxmega4.x','-Wl,-section-start=.text=0x2000','-Wl,--gc-sections',*objs,'-lm','-o',elf])
            return name+' OK '+ ' '.join(run([cc.with_name('avr-size.exe'),elf]).splitlines()[-1].split()[:3])
    except subprocess.CalledProcessError as exc:
        return name+' FAIL '+exc.stdout[:700]
if __name__=='__main__':
    configs=[mk for mk in sorted(root.glob('*.X/nbproject/Makefile-*.mk'))
             if 'MX25L256=' in mk.read_text(errors='replace') and 'mx25l256.hpp' in (mk.parents[1]/'main.cpp').read_text(errors='replace')]
    with ThreadPoolExecutor(3) as pool:
        results=list(pool.map(build,configs))
    print(*results,sep='\n')
    raise SystemExit(not results or any(' FAIL ' in result for result in results))
