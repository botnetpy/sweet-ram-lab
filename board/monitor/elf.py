"""Check the compiler's own trusted-side objects. No device input."""
from pathlib import Path
import sys
import struct
import hashlib

root = Path(sys.argv[1])
expected = {
    'policy': {'sweet_seal_same','sweet_seal_plan_valid','sweet_seal_evidence'},
    'sweet_monitor': {'sweet_monitor_layout_ok'},
    'service': {'sweet_seal_request','sweet_seal_start','sweet_seal_readback'}
}
allowed = set.union(*expected.values()) | {
    'memcpy','memset','__stack_chk_fail','__stack_chk_guard'
}
for unit, exports in expected.items():
    b = (root / (unit+'.o')).read_bytes()
    if (b[:6] != b'\x7fELF\x02\x01' or struct.unpack_from('<HH',b,16) != (1,183)):
        raise SystemExit('Expected AArch64 little-endian relocatable ELF')
    base = struct.unpack_from('<Q',b,40)[0]
    stride,count = struct.unpack_from('<HH',b,58)
    if stride != 64 or not count or base+stride*count > len(b):
        raise SystemExit('Invalid section extent')
    sections = [struct.unpack_from('<IIQQQQIIQQ',b,base+i*stride) for i in range(count)]
    sym, = [x for x in sections if x[1]==2]
    strings = sections[sym[6]]
    if strings[1]!=3 or sym[9]!=24 or sym[5]%24:
        raise SystemExit('Invalid symbol layout')
    table = b[strings[4]:strings[4]+strings[5]]
    names, imports = set(), set()
    for pos in range(sym[4],sym[4]+sym[5],24):
        name,info,_,section,_,_ = struct.unpack_from('<IBBHQQ',b,pos)
        if not name or not (info >> 4):
            continue
        label = table[name:table.index(b'\0',name)].decode('ascii')
        if section:
            names.add(label)
        else:
            imports.add(label)
    if names != exports or imports-allowed:
        raise SystemExit(f'Unexpected policy symbols {unit} {names} {imports-allowed}')
    print('AArch64 monitor object',unit,len(b),hashlib.sha256(b).hexdigest())
print('Checked three freestanding monitor objects and seven exports. No hardware backend.')
