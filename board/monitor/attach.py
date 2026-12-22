"""Additional authenticated readback. Keep all upstream protection requirements."""
from pathlib import Path
import shutil


def attach(root, dest, listing, insert):
    here = Path(__file__).resolve().parent
    for name in ('seal.h', 'gate.h'):
        shutil.copyfile(here/name, dest/name)
    shutil.copyfile(here.parent/'platform/sweet_monitor.h', dest/'sweet_monitor.h')
    for name in ('policy', 'gate'):
        path = here/(name+'.c')
        target = dest/('sweet_'+name+'.c')
        target.write_text('#if defined(ARM64_BOARD_CONFIG_SWEET)\n'+path.read_text()+'\n#endif\n')
        with (root/listing).open('a') as stream:
            stream.write('\n'+target.relative_to(root).as_posix()+' standard\n')

    cpu = 'osfmk/arm64/cpu.c'
    machine = 'osfmk/arm64/machine_routines.c'
    header = '''#if defined(ARM64_BOARD_CONFIG_SWEET)
#ifdef NO_MONITOR
#error SWEET cannot omit the hardware monitor
#endif
#include "../../pexpert/arm/sweet/gate.h"
#endif
'''
    insert(cpu, '#include <pexpert/arm64/board_config.h>\n', header)
    insert(machine, '#include <arm64/machine_machdep.h>\n', header)
    # Do not replace the MONITOR API, its explicit error, or any calls.
    original = (root/cpu).read_text()
    if original.count('#error MONITOR undefined') != 1:
        raise ValueError('unexpected upstream monitor guard')
    install = next(line+'\n' for line in original.splitlines()
                   if 'monitor_call(MONITOR_SET_ENTRY' in line and '&LowResetVectorBase' in line)
    insert(cpu, install, '''#if defined(ARM64_BOARD_CONFIG_SWEET)
		if (!sweet_gate_entry((uint64_t)ml_static_vtop((vm_offset_t)&LowResetVectorBase))) {
			panic("SWEET reset entry lacks authenticated confirmation");
		}
#endif
''')
    early = (root/cpu).read_text()
    if not (early.index('monitor_call(MONITOR_SET_ENTRY') < early.index('!sweet_gate_entry(')
            < early.index('#error MONITOR undefined')):
        raise ValueError('reset order')
    lock = '#endif /* CONFIG_KERNEL_INTEGRITY */\n\n\n\t/**\n\t * For platforms that use SEP-backed hibernation'
    insert(machine, lock, '''#if defined(ARM64_BOARD_CONFIG_SWEET)
	if (!sweet_gate_lock()) {
		panic("SWEET missing authenticated hardware protection");
	}
#endif
''', before=True)
    final = (root/machine).read_text()
    if not (final.index('monitor_call(MONITOR_LOCKDOWN') < final.index('pmap_lockdown_ppl();')
            < final.index('!sweet_gate_lock(')):
        raise ValueError('lock order')
    # Within the original CONFIG_KERNEL_INTEGRITY block, which SWEET requires.
    handoff = (dest/'handoff.c').relative_to(root)
    insert(handoff, '#include "handoff.h"\n', '#include "gate.h"\n')
    insert(handoff, '    const uint64_t va = map->to_virtual(span.reserved_start);',
           '''    if (!sweet_gate_root(ba->physBase, ba->memSize,
                         span.reserved_start, span.reserved_end)) return 0;
''', before=True)
    boot = (root/'osfmk/kern/startup.c').read_text()
    if boot.index('machine_lockdown();') >= boot.index('bsd_init();'):
        raise ValueError('startup order changed')
    print('Additional reset, lockdown and RAM range checks staged. Upstream monitor error retained.')
    return {cpu, machine}
