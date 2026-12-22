#!/bin/bash
# Inspect cross-compiled bytes on the temporary runner. No ARM execution.
set -euo pipefail
test "$GITHUB_ACTIONS" = true
test "$RUNNER_OS" = macOS
test "$(uname -m)" = x86_64
out=$(mktemp -d "$RUNNER_TEMP/reject-check.XXXXXX")
xcrun clang -target arm64e-apple-macos26.5 -mkernel -ffreestanding -O2 \
    -mgeneral-regs-only -mno-red-zone -c board/reject/reject.c -o "$out/reference.o"
for obj in "$out/reference.o" "$@"; do
    xcrun lipo "$obj" -verify_arch arm64e
done
python3 - "$out/reference.o" "$@" <<'PY'
from pathlib import Path
import struct
import sys


def check(obj):
    data = obj.read_bytes()
    magic, cpu, sub, kind, ncmd, nbytes = struct.unpack_from('<6I', data)
    if (magic, cpu, sub & 0xffffff, kind) != (0xfeedfacf,0x100000c,2,1):
        raise ValueError('Expected a thin ARM64e relocatable object')
    pos = 32
    end = pos+nbytes
    text = None
    sym = None
    for i in range(ncmd):
        cmd,size = struct.unpack_from('<II',data,pos)
        if size<8 or pos+size>end or pos+size>len(data):
            raise ValueError('Invalid load command')
        if cmd==0x19:  # LC_SEGMENT_64
            if text is not None or size != 72+80 or struct.unpack_from('<I',data,pos+64)[0]!=1:
                raise ValueError('Expected a single section')
            sec,seg,addr,length,offset,align,reloc,nrel = struct.unpack_from('<16s16sQQIIII',data,pos+72)
            if (sec.rstrip(b'\0'),seg.rstrip(b'\0'),length,nrel) != (b'__text',b'__TEXT',8,0):
                raise ValueError('Unexpected section, code size or relocations')
            text = data[offset:offset+length]
            # A64 B imm26, displacement zero from the current PC.
            if text != struct.pack('<II',0x14000000,0x14000000):
                raise ValueError('Both fatal entries must branch only to themselves')
        if cmd==2:  # LC_SYMTAB
            if sym is not None or size!=24:
                raise ValueError('Invalid symbol table command')
            sym = struct.unpack_from('<4I',data,pos+8)
        pos += size
    if pos!=end or sym is None or text is None:
        raise ValueError('Missing code or symbols')
    start,count,strings,nstrings = sym
    names = data[strings:strings+nstrings]
    exports = {}
    for i in range(count):
        index,typ,sect,desc,va = struct.unpack_from('<IBBHQ',data,start+16*i)
        if not typ & 1:  # local label
            continue
        name = names[index:names.index(b'\0',index)].decode('ascii')
        if typ!=0x0f or sect!=1 or desc & 0xc0 or name in exports:
            raise ValueError('Unexpected dependency, weak or duplicate label')
        exports[name] = va-addr
    if exports != {'_sweet_vendor_pac_reject':0,'_sweet_vendor_cpu_reject':4}:
        raise ValueError('Unexpected fatal branch entry points')


for path in sys.argv[1:]:
    check(Path(path))

# Keep the independent provider operation and its failure branch paired.
for unit,provider,reg,ok,reject in (
        ('start','pac_bootstrap','x0','keys_ready','pac'),
        ('start','cpu_tunables','x12','tunables_ready','cpu'),
        ('cswitch','pac_switch','x14',r'switch_done_\@','pac')):
    src = Path('xnu/osfmk/arm64/'+unit+'.s').read_text()
    lines = [s.strip() for s in src.splitlines()]
    call = 'bl EXT(sweet_vendor_'+provider+')'
    if lines.count(call)!=1:
        raise ValueError('Review mandatory hardware call '+provider)
    where = lines.index(call)
    label = 'Lsweet_'+ok
    if (lines[where+1] not in ('mov lr, x19', r'mov lr, \tmp_key') or
        lines[where+2:where+5] != ['cbz '+reg+', '+label,
            'b EXT(sweet_vendor_'+reject+'_reject)',label+':']):
        raise ValueError('Review rejection path '+provider)
print('SWEET verified two stackless fatal self-branches and three mandatory provider call sites. No ARM execution.')
PY
