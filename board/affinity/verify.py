"""Read ARM64e assembly objects on the temporary Intel runner. No ARM execution."""
from pathlib import Path
import os
import re
import struct
import subprocess
import sys
import tempfile

from attach import guard


# Each direct branch is measured in instructions from its own address.
# No indirect branch, load, store, stack use, or cross-section dependency.
WORDS = (
    0xd53800af,                                  # MRS x15, MPIDR_EL1
    0x37000000 | (30 << 19) | (6 << 5) | 15,     # TBNZ U -> stop
    0x36000000 | (31 << 19) | (5 << 5) | 15,     # TBZ RES1 -> stop
    0xd3400000 | (23 << 10) | (15 << 5) | 14,    # UBFX Aff2:Aff0
    0xb5000000 | (3 << 5) | 14,                  # CBNZ -> stop
    0xd3400000 | (32 << 16) | (39 << 10) | (15 << 5) | 14,  # UBFX Aff3
    0xb4000000 | (2 << 5) | 14,                  # CBZ -> continue
    0x14000000,                                  # B .
)
CODE = struct.pack('<8I',*WORDS)


def read_text(path):
    data = path.read_bytes()
    magic, cpu, sub, kind, ncmd, size = struct.unpack_from('<6I',data)
    if (magic,cpu,sub & 0xffffff,kind) != (0xfeedfacf,0x100000c,2,1):
        raise ValueError('Expected a thin ARM64e relocatable')
    pos = 32
    end = pos + size
    sections = []
    for _ in range(ncmd):
        cmd, length = struct.unpack_from('<II',data,pos)
        if length < 8 or pos + length > end or end > len(data):
            raise ValueError('Malformed load command')
        if cmd == 0x19:
            count, = struct.unpack_from('<I',data,pos+64)
            if length != 72 + 80*count:
                raise ValueError('Malformed segment')
            for n in range(count):
                sec,seg,base,nbytes,off,align,rel,nrel = struct.unpack_from(
                    '<16s16sQQIIII',data,pos+72+80*n)
                if (sec.rstrip(b'\0'),seg.rstrip(b'\0')) == (b'__text',b'__TEXT'):
                    if off+nbytes > len(data) or rel+8*nrel > len(data):
                        raise ValueError('Truncated text or relocations')
                    relocs = [struct.unpack_from('<I',data,rel+8*i)[0] for i in range(nrel)]
                    sections.append((base,data[off:off+nbytes],relocs))
        pos += length
    if pos != end or len(sections) != 1:
        raise ValueError('Ambiguous text section')
    return sections[0]


def verify_start(path):
    base, code, relocs = read_text(path)
    output = subprocess.check_output(['xcrun','nm','-n',path],text=True)
    labels = {name:int(addr,16)-base for addr,name in
              re.findall(r'^([0-9a-fA-F]+)\s+[Tt]\s+(\S+)$',output,re.M)}
    low, reset, end, entry, exc, cold = [labels[k] for k in (
        '_LowResetVectorBase','_reset_vector','_LowResetVectorEnd',
        '__start','_LowExceptionVectorBase','_start_first_cpu')]
    if not (0 <= low < reset < end <= entry < exc < cold < len(code) and
            (base+low) % 4096 == 0 and exc-low == 4096):
        raise ValueError('Changed low-vector page layout')
    if code.count(CODE) != 2:
        raise ValueError('Expected one cold and one reset affinity guard')
    for begin,limit in ((reset,end),(cold,len(code))):
        at = code.index(CODE,begin,limit)
        if at % 4 or any(at <= r < at+len(CODE) for r in relocs):
            raise ValueError('Unaligned or relocatable affinity guard')
    print('SWEET release start.o verified both CPU0 guards and low-vector page layout')


def test():
    source = Path('xnu/osfmk/arm64/start.s').read_text()
    warm = source[source.index('LEXT(reset_vector)\n'):source.index('[x19, CPU_DATA_ENTRIES]')]
    first = source.index('LEXT(start_first_cpu)\n')
    cold = source[first:source.index('[x20, BA_VIRT_BASE]',first)]
    cold_read = '#if defined(ARM64_BOARD_CONFIG_SWEET)\n    mrs x15, MPIDR_EL1\n#endif\n'
    if (not re.search(r'\tmrs\s+x15, MPIDR_EL1[^\n]*\n'+re.escape(guard('warm')),warm)
            or '\tMSR_VBAR_EL1_X0\n'+cold_read+guard('cold').split('Lsweet_cold_cpu0:\n#endif')[0]+'Lsweet_cold_cpu0:\n' not in cold
            or '    cmp x3, x14\n    b.ne Lsweet_cold_stop\n#endif\n' not in cold):
        raise ValueError('Unexpected affinity guard placement')
    with tempfile.TemporaryDirectory(dir=os.environ['RUNNER_TEMP']) as temp:
        obj = Path(temp)/'entry.o'
        asm = '.text\n' + ''.join('    mrs x15, MPIDR_EL1\n'+guard(stage)
                                  for stage in ('warm','cold'))
        subprocess.run(['xcrun','clang','-target','arm64e-apple-macos26.5',
                        '-DARM64_BOARD_CONFIG_SWEET','-x','assembler-with-cpp',
                        '-c','-o',obj,'-'],text=True,input=asm,check=True)
        _,code,relocs = read_text(obj)
        if code != CODE*2 or relocs:
            raise ValueError('Unexpected ARM64e stackless affinity guard instructions')

    checks = 0
    for shift in (0,8,16,32):
        for aff in range(256):
            for mt in range(2):
                for flags in range(4):
                    value = (aff << shift) | (mt << 24) | (flags << 30)
                    # Decode the tested bit indices and UBFM extracts.
                    u,one = ((value >> ((op >> 19) & 31)) & 1 for op in WORDS[1:3])
                    def extract(op):
                        lo,hi = (op >> 16) & 63,(op >> 10) & 63
                        return (value >> lo) & ((1 << (hi-lo+1))-1)
                    accepted = not u and one and not extract(WORDS[3]) and not extract(WORDS[5])
                    if bool(accepted) != (aff == 0 and flags == 2):
                        raise ValueError('Incorrect MPIDR classification')
                    checks += 1
    print('SWEET checked both ARM64e CPU0 guard encodings and',checks,'synthetic MPIDR cases')


if __name__ == '__main__':
    if os.environ.get('GITHUB_ACTIONS') != 'true' or os.environ.get('RUNNER_OS') != 'macOS':
        raise SystemExit('Temporary macOS runner only')
    if len(sys.argv) == 1:
        test()
    elif len(sys.argv) == 2:
        verify_start(Path(sys.argv[1]))
    else:
        raise SystemExit('Expected at most one release startup object')
