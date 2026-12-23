"""Check the 64-bit cache callback ABI in a synthetic hosted build."""
import os
from pathlib import Path
import re
import subprocess


def adapt(root, insert):
    # Retain cache operations for noncoherent devices. The
    # dispatcher's third and fourth arguments carry physical addresses and
    # kernel pointers. A SWEET provider must use the same 64-bit ABI.
    machine = 'osfmk/arm/machine_routines.h'
    cache = 'osfmk/arm/caches.c'
    def native_width(path, original, wide):
        if wide == original: raise ValueError('unchanged cache operation')
        insert(path, '\n'+original+'\n', '\n#if defined(ARM64_BOARD_CONFIG_SWEET)\n'+wide+'\n#else', before=True)
        insert(path, '\n#else\n'+original+'\n', '#endif\n')

    proto, = re.findall(r'^typedef void \(\*cache_dispatch_t\)\(.*;$', (root/machine).read_text(), re.M)
    native_width(machine, proto, proto.replace('unsigned int param','uintptr_t param'))
    sites = [s for s in (root/cache).read_text().splitlines()
             if '->cpu_cache_dispatch(' in s and ('(unsigned int) paddr' in s or '(unsigned int)&cache_size' in s)]
    if len(sites) != 5: raise ValueError('unexpected cache dispatch count')
    for site in sites:
        native_width(cache,site,site.replace('(unsigned int) paddr','(uintptr_t)paddr')
                                  .replace('(unsigned)count','(uintptr_t)count')
                                  .replace('(unsigned int)&cache_size','(uintptr_t)&cache_size'))

    prototype, = re.findall(r'^typedef void \(\*cache_dispatch_t\)\(.*uintptr_t param1\);$', (root/machine).read_text(), re.M)
    calls = [line.strip().replace('cpu_data_ptr->cpu_cache_dispatch(cpu_data_ptr->cpu_id,','dispatch(0,')
             for line in (root/cache).read_text().splitlines() if '->cpu_cache_dispatch(' in line and '(uintptr_t)' in line]
    if len(calls) != 5:
        raise ValueError('unexpected SWEET cache ABI')
    probe = '''#include <stdint.h>
    typedef int cpu_id_t;
    enum {CacheConfig, CacheConfigSize, CacheCleanRegion, CacheCleanFlushRegion};
    ''' + prototype + '''
    static int bad, seen;
    static uintptr_t expected;
    static void callback(cpu_id_t cpu, unsigned select, uintptr_t a, uintptr_t b) {
        if (cpu || (select == CacheConfig ? (a != CacheConfigSize || b != expected) :
            (a != UINT64_C(0x101100000) || b != 4096))) bad++;
        seen++;
    }
    int main(void) {
        cache_dispatch_t dispatch = callback;
        uintptr_t paddr = UINT64_C(0x101100000), count = 4096;
        unsigned int cache_size = 0;
        expected = (uintptr_t)&cache_size;
    ''' + '\n'.join(calls) + '''
        return bad || seen != 5;
    }
    '''
    out = Path(os.environ['RUNNER_TEMP'])/'cache_abi_check'
    subprocess.run(['xcrun','clang','-x','c','-std=c11','-Wall','-Wextra','-Werror','-','-o',str(out)],
                   input=probe,text=True,check=True)
    subprocess.run([out],check=True)
    print("Cache callback model passed five 64-bit address and pointer checks")
    # The caller has already disabled preemption. In 8796 the public
    # non-Apple assembly entry branches directly to the DC CVAC loop.
    asm = (root/'osfmk/arm64/caches_asm.s').read_text()
    if ('#else\n\tb\t\tEXT(CleanPoC_DcacheRegion_internal)\n#endif /* APPLE_ARM64_ARCH_FAMILY */' not in asm
            or 'dc\t\tcvac, x0' not in asm):
        raise ValueError('Recheck point-of-coherency assembly')
    body = 'osfmk/arm/pmap/pmap.c'
    call = '\t\t\tCleanPoC_DcacheRegion_Force_nopreempt_nohid(phystokv(paddr), PAGE_SIZE);'
    native_width(body, call, call.replace('_nopreempt_nohid', ''))
    print("SWEET16 chose the non-Apple point-of-coherency routine for validated pages")
