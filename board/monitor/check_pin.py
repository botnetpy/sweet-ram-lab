"""Check XNU's late-constant declaration before final linkage."""
from pathlib import Path
import re
import subprocess
import sys


def inspect_ir(ir, client=False):
    symbol, kind = ('sweet_session_pin','sweet_session') if client else ('sweet_pinned_plan','sweet_seal_plan')
    records = [s for s in ir.splitlines() if s.startswith('@'+symbol+' = ')]
    if len(records) != 1 or not re.search(
        r'\bglobal\s+%struct\.'+kind+r'(?:\.\d+)?\s+zeroinitializer,\s+section "__DATA,__const"(?:,|$)',
        records[0]):
        raise ValueError('Missing late-constant plan declaration in LLVM IR')
    if not any(re.match(r'@llvm\.(?:compiler\.)?used\s*=',s) and
               re.search(r'@'+symbol+r'\b',s) for s in ir.splitlines()):
        raise ValueError('Missing retained plan in LLVM IR')


def inspect(path, client=False):
    with path.open('rb') as stream:
        magic = stream.read(4)
    if magic in (b'BC\xc0\xde', b'\xde\xc0\x17\x0b'):
        # XNU builds RELEASE with -flto. Native nm has no final section
        # for a private bitcode variable. Read the LLVM section attribute.
        cmd = ['xcrun','clang','-target','arm64e-apple-macos26.5','-x','ir',
               '-S','-emit-llvm',str(path),'-o','-']
        ir = subprocess.check_output(cmd, text=True)
        inspect_ir(ir,client)
        return 'LLVM bitcode'
    if magic == b'\xcf\xfa\xed\xfe':
        lines = subprocess.check_output(['xcrun','nm','-m',str(path)],text=True)
        suffix = ' _sweet_session_pin' if client else ' _sweet_pinned_plan'
        hits = [s for s in lines.splitlines() if s.endswith(suffix)]
        if len(hits) != 1 or '(__DATA,__const)' not in hits[0]:
            raise ValueError('Missing late-constant plan in the Mach-O object')
        return 'Mach-O'
    raise ValueError('Unexpected release object format')


def inspect_pages(path):
    ir = subprocess.check_output(['xcrun','clang','-target','arm64e-apple-macos26.5',
        '-x','ir','-S','-emit-llvm',str(path),'-o','-'],text=True)
    functions = dict(re.findall(r'^define [^\n]*?@([a-zA-Z0-9_.$]+)\([^\n]*\{\n(.*?)^\}',ir,re.M|re.S))
    for name in ('pmap_cs_lockdown_pages','pmap_cs_unlockdown_pages'):
        body = functions.get(name,'')
        if '@sweet_checked_pages(' in body:
            body += functions.get('sweet_checked_pages','')
        operations = ('@sweet_vendor_change_pages(', '@sweet_vendor_check_pages(')
        if not all(op in body for op in operations):
            raise ValueError('Review transaction and readback in '+name)
        print('SWEET retained protected body',name,'in bitcode. Runtime use unverified.')


if __name__ == '__main__':
    marker = '@sweet_pinned_plan = internal global %struct.sweet_seal_plan zeroinitializer, section "__DATA,__const", align 8'
    retain = '@llvm.compiler.used = appending global [1 x ptr] [ptr @sweet_pinned_plan], section "llvm.metadata"'
    good = marker+'\n'+retain
    inspect_ir(good)
    inspect_ir(good.replace('sweet_pinned_plan','sweet_session_pin').replace('sweet_seal_plan','sweet_session'),True)
    for bad in (marker, retain, good.replace('__const','__data'),
                good.replace('sweet_pinned_plan','other_object'), marker+'\n'+good):
        try:
            inspect_ir(bad)
        except ValueError:
            continue
        raise SystemExit('Accepted a missing, misplaced or ambiguous test declaration')
    for arg in sys.argv[1:]:
        label = inspect(Path(arg))
        print('SWEET pin checked in',label,'__DATA,__const')
