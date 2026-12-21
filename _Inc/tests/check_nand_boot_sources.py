"""Static integration gate. Run: python check_nand_boot_sources.py PATH_TO_MPLAB

Complements the host policy test: checks where writes may be called in the
real applications and driver. It cannot prove SPI opcodes or timing on hardware.
"""
from pathlib import Path
import argparse
import re

APPS = 'BK', 'Cart', 'DTR', 'IND'
COMMENTS = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'', re.S)
CALLS = re.compile(r'\b(NAND_Format|InitNewReis|startClear|ResetPageBase|Restore|MountArchive)\s*\(')
MUTATORS = re.compile(r'\b(NAND_Format|InitNewReis|startClear|ResetPageBase|NextEraseToGood|'
                      r'BlockEraseWithMarkBad|markBadBlock|_BlErase|_writeReis|write)\s*\(')
HEAD = re.compile(r'^\s*case\s+((?:CMD|APP)_\w+)\s*:', re.M)


def strip_comments(code):
    # Preserve line numbers and treat literal text as inert to the checks.
    return COMMENTS.sub(lambda m: ' '*(len(m[0])-m[0].count('\n'))+
                        '\n'*m[0].count('\n'), code)


def source(path):
    return strip_comments(path.read_bytes().decode('latin-1').replace('\r\n','\n'))


def body(code, decl):
    m = re.search(decl + r'[^\{;]*\{', code)
    if not m:
        return None
    level = 1
    start = m.end()
    for i in range(start,len(code)):
        if code[i] == '{':
            level += 1
        elif code[i] == '}':
            level -= 1
            if level == 0:
                return code[start:i]
    raise ValueError(f'Unclosed declaration matching {decl!r}')


def section(code, name):
    tags = list(HEAD.finditer(code))
    for i,tag in enumerate(tags):
        if tag[1] == name:
            end = tags[i+1].start() if i+1 < len(tags) else len(code)
            return code[tag.end():end]
    return ''


def actual_calls(pattern, body):
    return {m[1] for m in pattern.finditer(body)}


def check(path):
    test = []
    driver = source(path/'_Inc'/'mt29f4g.hpp')
    for name in ('MountArchive','Restore'):
        b = body(driver, rf'\bbool\s+{name}\s*\(')
        bad = actual_calls(MUTATORS,b or '')
        test.append((f'driver {name} exists and does not directly mutate archive',
                     b is not None and not bad, str(sorted(bad))))
    b = body(driver, r'\bvoid\s+ResetPageBase\s*\(') or ''
    # A boolean API is equally valid after separating activation/allocation.
    b = b or body(driver, r'\bbool\s+ResetPageBase\s*\(') or ''
    bad = actual_calls(MUTATORS,b)
    test.append(('driver ResetPageBase does not directly allocate or erase',
                 bool(b) and not bad, str(sorted(bad))))

    for app in APPS:
        code = source(path/(app+'.X')/'main.cpp')
        main = body(code, r'\bint\s+main\s*\(')
        if main is None:
            test.append((f'{app} main available',False,'not found'))
            continue
        boot = re.split(r'\bwhile\s*\(\s*1\s*\)', main, maxsplit=1)[0]
        boot_calls = actual_calls(CALLS,boot)
        bad = boot_calls & {'NAND_Format','InitNewReis','startClear','ResetPageBase'}
        test.append((f'{app} startup has no direct destructive/allocating call',
                     not bad,str(sorted(bad))))
        test.append((f'{app} uses read-only mount and keeps reset diagnostic',
                     'MountArchive' in boot_calls and bool(re.search(r'\bSaveResetInEEP\s*\(',boot)),''))
        commands = body(code, r'\bvoid\s+RunCmd\s*\(') or ''
        non_clear = code
        clear = section(commands,'CMD_ERAM_CLEAR')
        if clear:
            non_clear = code.replace(clear,'',1)
        test.append((f'{app} whole NAND format restricted to explicit clear case',
                     'NAND_Format' in actual_calls(CALLS,clear)
                     and 'NAND_Format' not in actual_calls(CALLS,non_clear),''))
        format_call = re.search(r'\bNAND_Format\s*\(',clear)
        preceding = clear[:format_call.start()] if format_call else ''
        explicit_idle = bool(re.search(r'workData\.AppState\s*==\s*APP_IDLE',preceding))
        explicit_size = bool(re.search(r'Com\.Count\s*==\s*HEADER_LEN\s*\+\s*4\s*\+\s*CRC_LEN',preceding))
        explicit_confirm = bool(re.search(r'\*\(uint32_t\s*\*\).*?==\s*0x[0-9a-fA-F]{8}',preceding,re.S))
        test.append((f'{app} explicit clear checks idle, full length and confirmation',
                     explicit_idle and explicit_size and explicit_confirm,''))
        if app in {'Cart','DTR'}:
            selector = section(commands,'CMD_WRITE_EE')
            mount = re.search(r'\bMountArchive\s*\(',selector)
            before = selector[:mount.start()] if mount else ''
            idle = bool(re.search(r'workData\.AppState\s*!=\s*APP_IDLE',before))
            size = bool(re.search(r'Com\.Count\s*!=\s*HEADER_LEN\s*\+\s*4\s*\+\s*CRC_LEN',before))
            saved = bool(re.search(r'\beep\.Save\b|\bSaveState30ToEEP',selector))
            ack = bool(re.search(r'if\s*\(\s*ArchiveReadSelected\s*\)\s*Com\.CRCSend',selector))
            test.append((f'{app} archive selector requires idle/full length; no restart EEPROM write',
                         bool(mount) and idle and size and not saved and ack,''))
        elif app=='IND':
            selector = section(commands,'CMD_WRITE_EE')
            bad = actual_calls(CALLS,selector)
            test.append(('IND CMD_WRITE_EE does not touch the NAND archive',
                         bool(selector) and not bad,str(sorted(bad))))
        for s in ('CMD_INFO','CMD_ERAM','CMD_READ_EE','APP_DELAY'):
            span = section(main if s.startswith('APP_') else commands,s)
            # ResetPageBase is allowed for activation; the driver check above
            # requires that it no longer implicitly allocates a block.
            bad = actual_calls(MUTATORS,span)-{'ResetPageBase'}
            test.append((f'{app} {s} has no direct media mutation or allocation',
                         bool(span) and not bad,str(sorted(bad))))
    return test


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('root',type=Path)
    args=p.parse_args()
    results=check(args.root)
    bad=0
    for label,passed,hint in results:
        if passed:
            print('PASS',label)
        else:
            print('FAIL',label,hint)
            bad+=1
    print(f'{len(results)-bad}/{len(results)} source checks passed')
    raise SystemExit(bool(bad))
