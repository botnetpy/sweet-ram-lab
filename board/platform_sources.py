"""Bring the public ARM64 platform units into the disposable SWEET build."""
from pathlib import Path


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
    # Forward declarations match the existing definitions exactly.
    data = 'osfmk/arm/pmap/pmap_data.c'
    mark = 'void\npmap_mark_page_for_cache_flush(pmap_paddr_t pa)\n'
    insert(data,mark,'''#if defined(ARM64_BOARD_CONFIG_SWEET)
void pmap_mark_page_for_cache_flush(pmap_paddr_t pa);
#endif
''',before=True)
    disable = 'MARK_AS_PMAP_TEXT static void\npmap_phys_write_disable(vm_address_t va)\n'
    body = (root/pmap).read_text()
    if body.count(disable)!=1:
        raise ValueError('Review physical write protection')
    insert(pmap,'#if __ARM_VMSA__ != 8\n','''#if defined(ARM64_BOARD_CONFIG_SWEET)
MARK_AS_PMAP_TEXT static void pmap_phys_write_disable(vm_address_t va);
#endif

''',before=True)

    # The public PV table exposes an IOMMU marker. The private Apple
    # device lookup is used only for panic formatting. Preserve the panic
    # in both cases without dereferencing or disclosing the tagged pointer.
    diagnostics = [line for line in body.splitlines(keepends=True) if
                   'panic("pmap_page_protect:' in line and 'owned by iommu %p' in line]
    if len(diagnostics)!=2 or body.count('ptep_get_iommu(')!=2:
        raise ValueError('Review IOMMU ownership diagnostics')
    for line in diagnostics:
        ending = body[body.index(line)+len(line):].splitlines(keepends=True)[0]
        if ending.strip()!='ppnum, ptep_get_iommu(pte_p), pve_p);':
            raise ValueError('Unexpected IOMMU diagnostic')
        reason = 'locked' if 'locked down' in line else 'compression attempt on'
        insert(pmap,line+ending,'#if defined(ARM64_BOARD_CONFIG_SWEET)\n'
               '                panic("SWEET '+reason+' IOMMU page 0x%x", ppnum);\n#else\n',before=True)
        insert(pmap,line+ending,'#endif\n')

    # The non-Apple monitor must mediate these operations. No success
    # without a protected transaction and matching readback.
    target = root/'osfmk/arm/pmap/sweet_pages.h'
    with target.open('x') as stream:
        stream.write((Path(__file__).parent/'monitor/pages.h').read_text())
    insert(pmap,'extern int sweet_vendor_dma_bootstrap(void);\n','#include "sweet_pages.h"\n')
    for action in ('pin','unpin'):
        marker = 'pmap_'+action+'_kernel_pages(vm_offset_t kva __unused, size_t nbytes __unused)\n{\n'
        insert(pmap,marker,'''#if defined(ARM64_BOARD_CONFIG_SWEET)
    if (!sweet_checked_pages(SWEET_'''+action.upper()+''', kva, nbytes, 0)) {
        panic("SWEET page ownership transaction failed");
    }
#endif
''')
    for action,op in (('lockdown','SWEET_CS_PROTECT'),('unlockdown','SWEET_CS_RELEASE')):
        # The Apple monitor callers are conditional. Require both protected
        # bodies to be emitted so the object audit can inspect them even
        # while this board lacks those runtime services.
        signature = ('MARK_AS_PMAP_TEXT static inline void\npmap_cs_'+action+
                     '_pages(vm_address_t kva, vm_size_t size, bool ppl_writable)\n')
        insert(pmap,signature,'''#if defined(ARM64_BOARD_CONFIG_SWEET)
__attribute__((used))
#endif
''',before=True)
        marker = '\tpmap_ppl_'+action+'_pages(kva, size, 0, ppl_writable);\n'
        insert(pmap,marker,'''#if defined(ARM64_BOARD_CONFIG_SWEET)
    if (!sweet_checked_pages('''+op+''', kva, size, ppl_writable)) {
        panic("SWEET unverified code-signing page transition");
    }
#else
''',before=True)
        insert(pmap,marker,'#endif\n')
    print('SWEET requires protected page transactions and verified readback.')
    # Expose the active XNU code-signing policy and report the actual
    # guarded-I/O capability. Keep the upstream fatal write path intact.
    anchor = ('__attribute__((__noreturn__))\nvoid\n'
              'pmap_iofilter_protected_write(__unused vm_address_t addr, __unused uint64_t value, __unused uint64_t width)\n'
              '{\n\tpanic("%s called on an unsupported platform.", __FUNCTION__);\n}')
    insert(pmap,anchor,'''#if defined(ARM64_BOARD_CONFIG_SWEET)
#if HAS_GUARDED_IO_FILTER
#error SWEET requires a verified write provider before advertising guarded I/O
#endif
int
pmap_cs_configuration(void)
{
    code_signing_config_t active = 0;
    code_signing_configuration(NULL, &active);
    return (int)active;
}

bool
pmap_has_iofilter_protected_write(void)
{
    return false;
}
#endif

''',before=True)
    return {listing, start, pmap, data}
