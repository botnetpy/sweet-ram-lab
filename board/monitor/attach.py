"""Require SWEET monitor transactions and authenticated hardware readback."""
from pathlib import Path
import shutil


def attach(root, dest, listing, insert):
    here = Path(__file__).resolve().parent
    for name in ('seal.h', 'gate.h', 'client.h', 'pages.h'):
        shutil.copyfile(here/name, dest/name)
    shutil.copyfile(here.parent/'platform/sweet_monitor.h', dest/'sweet_monitor.h')
    for name in ('policy', 'gate', 'client'):
        path = here/(name+'.c')
        target = dest/('sweet_'+name+'.c')
        target.write_text('#if defined(ARM64_BOARD_CONFIG_SWEET)\n'+path.read_text()+'\n#endif\n')
        with (root/listing).open('a') as stream:
            stream.write('\n'+target.relative_to(root).as_posix()+' standard\n')

    cpu = 'osfmk/arm64/cpu.c'
    machine = 'osfmk/arm64/machine_routines.c'
    header = '''#if defined(ARM64_BOARD_CONFIG_SWEET)
#if defined(NO_MONITOR) || defined(MONITOR)
#error SWEET requires its own authenticated monitor transport
#endif
#if !CONFIG_KERNEL_INTEGRITY
#error SWEET requires kernel integrity
#endif
#include "../../pexpert/arm/sweet/gate.h"
#endif
'''
    insert(cpu, '#include <pexpert/arm64/board_config.h>\n', header)
    insert(machine, '#include <arm64/machine_machdep.h>\n', header)
    with (root/machine).open('a') as out:
        out.write('''
#if defined(ARM64_BOARD_CONFIG_SWEET)
#include "../../pexpert/arm/sweet/client.h"
void
ml_enable_monitor(void)
{
    if (sweet_client_activate() != 0) {
        panic("SWEET monitor activation or readback failed");
    }
}

boolean_t
ml_device_is_prod_fused(void)
{
    unsigned production = 0;
    if (sweet_client_fuse(&production) != 0) {
        panic("SWEET missing authenticated lifecycle");
    }
    return production ? TRUE : FALSE;
}
#endif
''')
    # The Apple monitor commands are not a Qualcomm firmware ABI. Keep the
    # entire original branch, including the unsupported-target diagnostic.
    original = (root/cpu).read_text()
    if original.count('#error MONITOR undefined') != 1:
        raise ValueError('unexpected upstream monitor guard')
    install = next(line+'\n' for line in original.splitlines()
                   if 'monitor_call(MONITOR_SET_ENTRY' in line and '&LowResetVectorBase' in line)
    apple = '#ifdef MONITOR\n' + install
    end = '#endif /* MONITOR */\n'
    insert(cpu, apple, '''#if defined(ARM64_BOARD_CONFIG_SWEET)
		if (!sweet_gate_entry((uint64_t)ml_static_vtop((vm_offset_t)&LowResetVectorBase))) {
			panic("SWEET reset entry lacks authenticated confirmation");
		}
#else
''', before=True)
    insert(cpu, end, '#endif /* ARM64_BOARD_CONFIG_SWEET */\n')
    early = (root/cpu).read_text()
    preserved = original[original.index(apple):original.index(end)+len(end)]
    if ('#else\n'+preserved+'#endif /* ARM64_BOARD_CONFIG_SWEET */\n' not in early or
            not (early.index('cpu_machine_idle_init(boolean_t from_boot)') <
                 early.index('!sweet_gate_entry(') < early.index(apple))):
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
    init = (root/'osfmk/arm/arm_init.c').read_text()
    vm = (root/'osfmk/arm64/arm_vm_init.c').read_text()
    if (vm.count('ml_enable_monitor();') != 1 or
            vm.index('ml_enable_monitor();') >= vm.index('\tpmap_bootstrap(') or
            init.index('\tarm_vm_init(') >= init.index('cpu_machine_idle_init(TRUE);')):
        raise ValueError('Monitor activation must precede pmap bootstrap and CPU reset setup')
    print('SWEET initial DMA confirmation required before pmap bootstrap, pre-boot isolation still mandatory.')
    if (init.count('cpu_machine_idle_init(TRUE);') != 1 or
            init.index('cpu_machine_idle_init(TRUE);') >= init.index('machine_startup(args);') or
            boot.index('machine_lockdown();') >= boot.index('bsd_init();')):
        raise ValueError('startup order changed')
    print('SWEET reset, lockdown and RAM monitor requests staged. Original Apple branch preserved.')
    return {cpu, machine}
