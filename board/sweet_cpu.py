"""Select the architectural ARMv8 path for SWEET on the pinned XNU checkout."""
import re


def apply_cpu(root, insert):
    config = 'pexpert/pexpert/arm64/board_config.h'
    init = 'osfmk/arm/arm_init.c'
    common = 'osfmk/arm/machine_routines_common.c'
    serial = 'pexpert/arm/pe_serial.c'
    consumers = (common, 'osfmk/arm64/pcb.c', 'osfmk/arm64/sleh.c')
    include = '#include <pexpert/arm64/apple_arm64_cpu.h>\n'
    # Apple uses __ARM_ARCH__ for its CPUID and L2 selection. Clang's
    # ACLE __ARM_ARCH has no trailing underscores. Require both consumers
    # to keep the upstream version checks, including the error branches.
    for path, condition in (('osfmk/arm/cpuid.c', '=='), (common, '>=')):
        body = (root / path).read_text()
        if (body.count(f'#if (__ARM_ARCH__ {condition} 8)') != 1 or
                '#error Unsupported arch' not in body):
            raise ValueError(f'Unexpected CPU architecture selection in {path}')

    # These three files include the Apple-only Aff2 decoder without using
    # it. Refuse to hide an actual dependency should the callers change.
    apple = re.compile(r'\b(?:arm64_core_type\w*|arm64_is_[emp]_core|[EMP]_CORE|MPIDR_CORETYPE_\w+)\b')
    for path in consumers:
        body = (root / path).read_text()
        if body.count(include) != 1 or apple.search(body):
            raise ValueError(f'Review Apple core type dependency in {path}')
        insert(path, include, '#if !defined(ARM64_BOARD_CONFIG_SWEET)\n', before=True)
        insert(path, include, '#endif\n')

    # None of Apple's UART, dock channel or PL011 backends is selected
    # for SWEET. Keep their private registration helper with those targets.
    # Any future active call site must be reviewed with its real hardware.
    helper = ('static void\nregister_serial_functions(struct pe_serial_functions *fns)\n'
              '{\n\tfns->next = gPESF;\n\tgPESF = fns;\n}\n')
    serial_text = (root / serial).read_text()
    calls = re.findall(r'^\s*register_serial_functions\(&(\w+)\);',serial_text,re.M)
    if calls != ['apple_serial_functions','dockchannel_serial_functions','pl011_uart_serial_functions']:
        raise ValueError('review the platform serial drivers')
    insert(serial, helper, '#if !defined(ARM64_BOARD_CONFIG_SWEET)\n',before=True)
    insert(serial, helper, '#endif\n')

    # ACLE documents the major architecture version, profile and ISA.
    # This does not establish any optional extensions or an Apple CPU ID.
    insert(config, '#ifndef HAS_UNCORE_CTRS', '''#if defined(ARM64_BOARD_CONFIG_SWEET) && defined(__arm64__)
#if !defined(__ARM_ARCH) || __ARM_ARCH != 8 || __ARM_ARCH_ISA_A64 != 1 || __ARM_ARCH_PROFILE != 'A'
#error SWEET requires a verified ARMv8-A AArch64 compiler target
#endif
#if defined(__ARM_ARCH__) && __ARM_ARCH__ != __ARM_ARCH
#error SWEET conflicting ARM architecture versions
#endif
#ifndef __ARM_ARCH__
#define __ARM_ARCH__ __ARM_ARCH
#endif
#endif

''', before=True)

    # MiCode 758bb7ef50af360e728662a1ed3b3a1b977a2f13
    # arch/arm64/boot/dts/qcom/sdmmagpie.dtsi CPU0 has reg = <0 0>.
    # arch/arm64/include/asm/cputype.h defines the full hardware ID mask.
    # Do not use Apple's Aff2 core types or confuse Aff1 with a cluster.
    pe = '\tPE_init_platform(FALSE, args); /* Get platform expert set up */'
    insert(init, pe, '''#if defined(ARM64_BOARD_CONFIG_SWEET)
	/* Only CPU0 can enter arm_init in the single-CPU SWEET profile.
	 * Check Aff3 and Aff2:Aff0. Bit 31 is RES1, bit 30 must indicate
	 * a multiprocessor, and MT is independent of the affinity fields. */
	const uint64_t sweet_mpidr = __builtin_arm_rsr64("MPIDR_EL1");
	if ((sweet_mpidr & 0xff00ffffffULL) != 0 ||
	    (sweet_mpidr & (3ULL << 30)) != (1ULL << 31)) {
		panic("SWEET unexpected boot CPU affinity");
	}
#endif
''', before=True)
    startup = (root / init).read_text()
    if startup.index('const uint64_t sweet_mpidr =') >= startup.index(pe):
        raise ValueError('SWEET boot affinity check must precede PE initialization')
    print('SWEET ARMv8-A compiler and boot CPU checks staged. Apple core IDs unused.')
    return {config, init, serial, *consumers}
