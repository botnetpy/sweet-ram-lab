"""Keep cold and reset-vector entry on the sole active SWEET core."""
import re


def guard(entry):
    # Mirrors the C check in sweet_cpu.py. Leave the entire MPIDR in x15
    # for the existing reset decoder. x14 is scratch on both paths.
    return f'''#if defined(ARM64_BOARD_CONFIG_SWEET)
    tbnz w15, #30, Lsweet_{entry}_stop
    tbz w15, #31, Lsweet_{entry}_stop
    ubfx x14, x15, #0, #24
    cbnz x14, Lsweet_{entry}_stop
    ubfx x14, x15, #32, #8
    cbz x14, Lsweet_{entry}_cpu0
Lsweet_{entry}_stop:
    b Lsweet_{entry}_stop
Lsweet_{entry}_cpu0:
#endif
'''


def attach(root, insert):
    path = 'osfmk/arm64/start.s'
    body = (root/path).read_text()
    warm, = re.findall(r'^\tmrs[ \t]+x15, MPIDR_EL1[^\n]*\n',body,re.M)
    cold = '\tMSR_VBAR_EL1_X0\n'
    first = body.index('LEXT(start_first_cpu)\n')
    # The other VBAR sites are for a different entry path or later state.
    pos = body.index(cold, first)
    anchor = body[first:pos+len(cold)]
    if not (body.index('LEXT(reset_vector)\n') < body.index(warm) <
            body.index('[x19, CPU_DATA_ENTRIES]') < body.index('LEXT(LowResetVectorEnd)\n') <
            first < pos < body.index('[x20, BA_VIRT_BASE]',first)):
        raise ValueError('Unexpected SWEET CPU entry sequence')
    insert(path, warm, guard('warm'))
    insert(path, anchor, '#if defined(ARM64_BOARD_CONFIG_SWEET)\n'
           '    mrs x15, MPIDR_EL1\n#endif\n' + guard('cold'))
    print('SWEET CPU0 affinity checks staged before boot-argument and reset-data loads')
    return {path}
