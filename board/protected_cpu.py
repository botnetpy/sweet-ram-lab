"""Require protected ARM64e state across C and assembly. No hardware claim."""
from pathlib import Path
import os
import subprocess


def require_protected_cpu(root, insert):
    config = 'pexpert/pexpert/arm64/board_config.h'
    start = 'osfmk/arm64/start.s'
    switch = 'osfmk/arm64/cswitch.s'
    routines = 'osfmk/arm64/machine_routines_asm.s'

    # XNU's legacy guard selects the entire signed-state ABI. Never claim
    # a specific Apple processor or VMM. Key providers are mandatory below.
    insert(config, '#ifndef HAS_UNCORE_CTRS', '''#if defined(ARM64_BOARD_CONFIG_SWEET) && defined(__arm64__)
#if SWEET_REQUIRES_PAC != 1 || !defined(__arm64e__)
#error SWEET requires protected ARM64e code generation
#endif
#if defined(CPU_HAS_APPLE_PAC) || defined(HAS_PARAVIRTUALIZED_PAC) || defined(VMAPPLE)
#error SWEET requires its own protected key service
#endif
#if !defined(__ASSEMBLER__) && !__has_feature(ptrauth_calls)
#error Missing authenticated calling convention
#endif
#define HAS_APPLE_PAC 1
#endif

''', before=True)

    # Both cold and warm starts require authenticated CPU features,
    # granule and key state. Stackless pre-MMU provider preserves x19-x29.
    init = '\tPAC_INIT_KEY_STATE tmp=x0, tmp2=x1\n'
    if (root/start).read_text().count('#if HAS_APPLE_PAC\n'+init) != 1:
        raise ValueError('Unexpected startup PAC selection')
    insert(start, init, '''#if defined(ARM64_BOARD_CONFIG_SWEET)
    mov x19, lr
    bl EXT(sweet_vendor_pac_bootstrap)
    mov lr, x19
    cbz x0, Lsweet_keys_ready
    b EXT(sweet_vendor_pac_reject)
Lsweet_keys_ready:
    isb sy
#else
''', before=True)
    insert(start, init, '#endif\n')

    # No fallthrough between two empty routines. Platform tail calls have
    # the original ABI, and must never return on failure.
    for op in ('enable', 'disable'):
        marker = 'LEXT(ml_'+op+'_user_jop_key)\n\tARM64_PROLOG\n'
        if (root/routines).read_text().count(marker+'#if HAS_PARAVIRTUALIZED_PAC') != 1:
            raise ValueError('Unexpected JOP key switch')
        insert(routines, marker, '#if defined(ARM64_BOARD_CONFIG_SWEET)\n'
               '    b EXT(sweet_vendor_pac_'+op+'_jop)\n#endif\n')

    # The provider takes the incoming thread in x14, returns status in x14,
    # and must preserve x0-x13, x18-x29, SP and DAIF. Both ROP and JOP keys
    # and per-CPU bookkeeping are required. Retain XNU's context sync.
    prev = (root/switch).read_text()
    calls = [line.split()[-5:] for line in prev.splitlines()
             if line.startswith('\tset_process_dependent_keys_and_sync_context\t')]
    if calls != [['x0,','x1,','x2,','x3,','w4'],['x4,','x5,','x6,','x7,','w20'],
                 ['x2,','x3,','x4,','x5,','w6'],['x0,','x1,','x2,','x3,','w4']]:
        raise ValueError('Review protected context switch sites')
    insert(switch, '#if CSWITCH_ROP_KEYS\n', r'''#if defined(ARM64_BOARD_CONFIG_SWEET)
#if !HAS_APPLE_PAC || CSWITCH_ROP_KEYS || CSWITCH_JOP_KEYS
#error Inconsistent key management providers
#endif
    mov \tmp_key, lr
    mov x14, \thread
    bl EXT(sweet_vendor_pac_switch)
    mov lr, \tmp_key
    cbz x14, Lsweet_switch_done_\@
    b EXT(sweet_vendor_pac_reject)
Lsweet_switch_done_\@:
    mov \wsync, #1
#endif

''', before=True)

    # Exercise the assembler and ABI together. Never execute ARM instructions.
    out = Path(os.environ['RUNNER_TEMP'])/'sweet_pac_probe.o'
    flags = ['xcrun','clang','-arch','arm64e','-march=armv8.2-a+pauth','-c','-o',str(out)]
    subprocess.run(flags+['-x','assembler-with-cpp','-'], input='''
#if !defined(__arm64e__)
#error SWEET needs ARM64e
#endif
.text
.p2align 2
.globl _sweet_probe_only
_sweet_probe_only:
    pacia x0, x1
    pacga x2, x0, x1
    braa x0, x1
''',text=True,check=True)
    subprocess.run(['xcrun','lipo',str(out),'-verify_arch','arm64e'],check=True)
    print('SWEET ARM64e code generation checked for PACIA, PACGA and BRAA. No hardware execution.')
    return {config, start, switch, routines}
