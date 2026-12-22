"""Bring the public ARM64 platform units into the disposable SWEET build."""


def add_platform_sources(root, insert):
    listing = 'osfmk/conf/files.arm64'
    start = 'osfmk/arm64/start.s'
    pmap = 'osfmk/arm/pmap/pmap.c'
    rules = (root/listing).read_text().splitlines()
    # nos_arm_asm as a whole requires private Apple AMCC sources. Add only
    # the published platform sources, retaining the pmap_ppl selection.
    public = ['arm64/'+name for name in (
        'caches_asm.s','locore.s','iofilter_asm.s','iofilter.c','gxf_exceptions.s',
        'start.s','pinst.s','cswitch.s','machine_routines_asm.s','pcb.c')]
    public.append('arm/machine_routines_apple.c')
    selected = []
    for unit in public:
        src = 'osfmk/'+unit
        extras = ['config_pmap_ppl'] if src == start else []
        expected = [src,'optional','nos_arm_asm',*extras]
        if sum(line.split()==expected for line in rules)!=1 or not (root/src).is_file():
            raise ValueError('Review platform unit '+src)
        selected.append(' '.join([src,'optional','nos_arm_pmap',*extras]))
    physical = [line.split()[0] for line in rules if line.split()[1:]==['optional','nos_arm_pmap']]
    if len(physical)!=6 or not all((root/unit).is_file() for unit in physical) or pmap not in physical:
        raise ValueError('Review protected page map sources')
    with (root/listing).open('a') as out:
        out.write('\n'+'\n'.join(selected)+'\n')

    # Apple per-CPU tunables are unavailable. Require a dedicated routine
    # which validates the real CPU and applies its vendor errata policy.
    # x12 holds MIDR, x12 returns status, x19 holds the startup return PC.
    header = '#include <arm64/tunables/tunables.s>\n'
    insert(start,header,'#if !defined(ARM64_BOARD_CONFIG_SWEET)\n',before=True)
    insert(start,header,'#endif\n')
    call = '\tAPPLY_TUNABLES x12, x13, x14\n'
    insert(start,call,'''#if defined(ARM64_BOARD_CONFIG_SWEET)
    mov x19, lr
    bl EXT(sweet_vendor_cpu_tunables)
    mov lr, x19
    cbz x12, Lsweet_tunables_ready
    b EXT(sweet_vendor_cpu_reject)
Lsweet_tunables_ready:
    isb sy
#else
''',before=True)
    insert(start,call,'#endif\n')

    # The Apple SART and UAT interfaces are platform-specific. On this
    # target require actual IOMMU/DMA protection before the pmap can use
    # the bank. The provider authenticates the whole boot plan independently.
    headers = '#include <arm64/ppl/sart.h>\n#include <arm64/ppl/uat.h>\n'
    insert(pmap,headers,'''#if defined(ARM64_BOARD_CONFIG_SWEET)
extern int sweet_vendor_dma_bootstrap(void);
#if !CONFIG_PMAP_PPL || !CONFIG_KERNEL_INTEGRITY || !HAS_APPLE_PAC
#error Missing SWEET pmap security requirements
#endif
#if !defined(__ARM_VMSA__) && defined(__aarch64__) && __ARM_ARCH == 8 && __ARM_ARCH_PROFILE == 'A'
#define __ARM_VMSA__ 8
#endif
#else
''',before=True)
    insert(pmap,headers,'#endif\n')
    bootstrap = '\tsart_bootstrap();\n'
    insert(pmap,bootstrap,'''#if defined(ARM64_BOARD_CONFIG_SWEET)
    if (sweet_vendor_dma_bootstrap() != 0) {
        panic("SWEET unverified DMA isolation at pmap bootstrap");
    }
#else
''',before=True)
    insert(pmap,bootstrap,'#endif\n')
    print('SWEET selects six public pmap and eleven ARM platform sources. DMA and CPU providers required.')
    return {listing, start, pmap}
