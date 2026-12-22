"""Add only SWEET-specific changes to a clean disposable Apple source checkout."""
from pathlib import Path
import os
import subprocess
import re
import shutil
from storage import restrict_storage
from sweet_arithmetic import apply_arithmetic
from sweet_cpu import apply_cpu
from protected_cpu import require_protected_cpu
from platform_sources import add_platform_sources
from sweet_selectors import apply_selectors
from sweet_width import apply_width
from monitor.attach import attach
from affinity.attach import attach as attach_affinity
from export_view import stage_view

root = Path('xnu')
board = Path('board')
revision = 'ac9718fb1af618d5ce8678d0dc6e8a58f252216f'

def git(*args):
    return subprocess.check_output(['git', '-C', str(root), *args], text=True).strip()

def insert(path, anchor, extra, before=False):
    f = root / path
    s = f.read_text()
    if s.count(anchor) != 1:
        raise ValueError(f'upstream anchor mismatch in {path}')
    i = s.index(anchor) + (0 if before else len(anchor))
    f.write_text(s[:i] + extra + s[i:])

if os.getenv('GITHUB_ACTIONS') != 'true' or git('rev-parse','HEAD') != revision or git('status','--porcelain'):
    raise SystemExit('require a clean pinned runner checkout')

defs = 'makedefs/MakeInc.def'
config = 'pexpert/pexpert/arm64/board_config.h'
bsd = 'bsd/kern/bsd_init.c'
machines, = re.findall(r'^SUPPORTED_ARM64_MACHINE_CONFIGS = T.* VMAPPLE$', (root/defs).read_text(), re.M)
insert(defs, machines, ' SWEET')
# Apple defines many reserved identifiers in its own system headers.
# Keep the diagnostics visible without failing on just this naming convention.
insert(defs, '# Opt-ins:\nWARNFLAGS_STD :=', '''WARNFLAGS_STD := $(WARNFLAGS_STD) -Wno-error=reserved-identifier
ifeq ($(CURRENT_MACHINE_CONFIG),SWEET)
# Keep every diagnostic visible. Generated DriverKit and release-only
# debug counters report unused assignments in this toolchain.
WARNFLAGS_STD := $(WARNFLAGS_STD) -Wno-error=unused-but-set-variable -Wno-error=gnu-folding-constant -fno-caret-diagnostics
endif

''', before=True)
vm_flags, = re.findall(r'^MACHINE_FLAGS_ARM64_VMAPPLE = .+$', (root/defs).read_text(), re.M)
insert(defs, vm_flags, '\nMACHINE_FLAGS_ARM64_SWEET = -DARM64_BOARD_CONFIG_SWEET -DSWEET_REQUIRES_PAC=1 -march=armv8.2-a+pauth')
# Resolve the actual experimental board archive only for the new machine.
# The signed KDK and existing machine rules are never overwritten.
apple_link, = re.findall(r'^ +LDFLAGS_KERNEL_ONLY \+= -rdynamic -Wl,-force_load,\$\(KDKROOT\)/System/Library/KernelSupport/lib.*$', (root/defs).read_text(), re.M)
insert(defs, apple_link, '''ifeq ($(CURRENT_MACHINE_CONFIG),SWEET)
        LDFLAGS_KERNEL_ONLY += -rdynamic -Wl,-force_load,$(SWEET_BOARD_ARCHIVE)
else
''',before=True)
insert(defs, apple_link, '\nendif')
insert(config, '#ifndef HAS_UNCORE_CTRS', '''#ifdef ARM64_BOARD_CONFIG_SWEET
/* Capacity bounds for SM7150. Only the boot CPU is brought up initially.
 * These bounds imply no Apple-specific hardware capabilities. */
#define MAX_L2_CLINE 7
#define MAX_CPUS 8
#define MAX_CPU_CLUSTERS 2
#define MAX_CPU_CLUSTER_PHY_ID 7
#define __ARM_16K_PG__ 1
#endif

''', before=True)
cpu = 'osfmk/arm64/proc_reg.h'
insert(cpu, '#elif defined (VMAPPLE)\n\n/* I-Cache. */', '''#elif defined(ARM64_BOARD_CONFIG_SWEET)
/* Required geometry, checked independently before any future boot. */
#define MMU_I_CLINE 6
#define MMU_CLINE 6

''', before=True)

insert(bsd, 'err = IOFindBSDRoot(rootdevice, sizeof(rootdevice), &rootdev, &flags);', '''
#if defined(ARM64_BOARD_CONFIG_SWEET)
	if (err || flags != 0 || strcmp(rootdevice, "md0") != 0 || rootdev == NODEV) {
		panic("SWEET requires the validated RAM root");
	}
#endif''')
insert(bsd, 'if (0 == (err = vfs_mountroot())) {\n\t\t\tbreak;\n\t\t}', '''
#if defined(ARM64_BOARD_CONFIG_SWEET)
		panic("SWEET RAM mount failed (%d)", err);
#endif''')

init = 'osfmk/arm/arm_init.c'
io = 'iokit/bsddev/IOKitBSDInit.cpp'
listing = 'pexpert/conf/files.arm64'
insert(init, '#include <pexpert/pexpert.h>', '''
#if defined(ARM64_BOARD_CONFIG_SWEET)
#include "../../pexpert/arm/sweet/sweet_early.h"
#endif''')
pe_entry = '\tPE_init_platform(FALSE, args); /* Get platform expert set up */'
insert(init, pe_entry, '''#if defined(ARM64_BOARD_CONFIG_SWEET)
	if (!sweet_early_tree_ok(args, sweet_original_args_va)) {
		panic("SWEET rejected inconsistent hardware tree");
	}
#endif
''', before=True)
insert(init, 'boot_args const_boot_args BOOTARGS_SECTION_ATTR;', '''
#if defined(ARM64_BOARD_CONFIG_SWEET)
extern uint64_t sweet_original_args_va;
uint64_t sweet_original_args_va BOOTARGS_SECTION_ATTR;
#endif''')
insert(init, '\tconst_boot_args = *args;', '''#if defined(ARM64_BOARD_CONFIG_SWEET)
	sweet_original_args_va = (uintptr_t)args;
#endif
''', before=True)
startup = (root/init).read_text()
if not (startup.index('sweet_original_args_va = (uintptr_t)args;') <
        startup.index('!sweet_early_tree_ok(') <
        startup.index(pe_entry)):
    raise SystemExit('SWEET must check the tree before the platform expert reads it')
print('Checked argument capture, tree bounds and parser order before PE initialization')
insert(io, '#include <pexpert/pexpert.h>', '''
#if defined(ARM64_BOARD_CONFIG_SWEET)
#if !CONFIG_PMAP_PPL && !CONFIG_SPTM
#error SWEET requires protected page tables
#endif
#if !defined(__arm64e__) || !__has_feature(ptrauth_calls)
#error SWEET requires the protected ARM64e calling convention
#endif
#include <arm/machine_routines.h>
#include "../../pexpert/arm/sweet/handoff.h"
extern uint64_t sweet_original_args_va;
extern vm_offset_t end_kern;
static uint64_t sweet_to_virtual(uint64_t p) { return ml_static_ptovirt(p); }
static uint64_t sweet_to_physical(uint64_t v) { return ml_static_vtop(v); }
#endif''')
insert(io, '\tif ((regEntry = IORegistryEntry::fromPath( "/chosen", gIODTPlane ))) {',
       (board/'root.inc').read_text() + '\n', before=True)
lookup, = re.findall(r'^\s*\*root = mdevlookup\(xchar\);[^\n]*', (root/io).read_text(), re.M)
insert(io, lookup, '''
#if defined(ARM64_BOARD_CONFIG_SWEET)
			if (xchar != 0 || *root != sweet_root) {
				panic("SWEET changed RAM device");
			}
#endif
''')
insert(io, '\tif ((!matching) && rdBootVar[0]) {', '''#if defined(ARM64_BOARD_CONFIG_SWEET)
	panic("SWEET rejected fallback device search");
#endif
''', before=True)
insert(io, '\tif (result == kIOReturnNotPrivileged) {\n\t\tmdevremoveall();\n\t}', '''
#if defined(ARM64_BOARD_CONFIG_SWEET)
	if (result != kIOReturnSuccess) {
		panic("SWEET requires affirmative platform root validation");
	}
#endif''')

# Keep the three upstream API declarations pinned to this release. Compile
# original C modules under the same kernel flags as pexpert, never as tests.
dest = root/'pexpert/arm/sweet'
dest.mkdir()
api = (root/io).read_text()
decls = []
for sym in ('mdevadd', 'mdevlookup', 'mdevgetrange'):
    decl, = re.findall(r'^extern (?:dev_t|int) '+sym+r'\([\w ,*]+\);$',api,re.M)
    decls.append(decl)
decls.append(decls[0].replace('mdevadd(', 'sweet_md0_add('))
(dest/'md_api.h').write_text('\n'.join(decls)+'\n')
for src in [Path('binding.h'), Path('ram_guard.h'), board/'handoff.h', board/'storage.h', board/'platform/adt/sweet_adt.h',
            board/'platform/adt/sweet_early.h',
            board/'boot/sweet_boot.h', board/'irq/sweet_irq.h']:
    shutil.copyfile(src,dest/src.name)
for src in [Path('binding.c'), board/'handoff.c']:
    target = dest/('sweet_binding.c' if src.name == 'binding.c' else src.name)
    target.write_text('#if defined(ARM64_BOARD_CONFIG_SWEET)\n'+src.read_text()+'\n#endif\n')
    with (root/listing).open('a') as f:
        f.write('\n'+target.relative_to(root).as_posix()+' standard\n')

mono = 'bsd/dev/monotonic.c'
selector = '\tswitch ((enum mt_sysctl)arg1) {'
insert(mono, selector, '#if defined(ARM64_BOARD_CONFIG_SWEET)\n\tswitch ((uintptr_t)arg1) {\n#else\n', before=True)
insert(mono, selector, '\n#endif')

# These locals are assigned by live operations and consumed only by
# particular debugging configurations. Preserve assignments and checks.
release_locals = {
    'bsd/vfs/vfs_cache.c': {3491:'chain_len'},
    'iokit/bsddev/skywalk/IOSkywalkSupport.cpp': {416:'kr',839:'ret'},
    'iokit/Kernel/IOUserServer.cpp': {3255:'msgid',3560:'machid',4926:'ret',6598:'ret',7519:'ret'},
    'osfmk/UserNotification/KUNCUserNotifications.c': {82:'kr'},
    'osfmk/kdp/kdp.c': {n:'cnt' for n in (444,478,512,934,976)}
}
for path, sites in release_locals.items():
    f = root/path
    lines = f.read_text().splitlines(keepends=True)
    for n, local in sorted(sites.items(), reverse=True):
        suffix = r' = 0' if local == 'chain_len' else ''
        if not re.fullmatch(r'\s*\w+\s+'+local+suffix+r';\s*', lines[n-1]):
            raise ValueError(f'unexpected declaration in {path} at {n}')
        lines.insert(n, f'#if defined(ARM64_BOARD_CONFIG_SWEET) && RELEASE\n#pragma unused({local})\n#endif\n')
    f.write_text(''.join(lines))
sky = 'iokit/bsddev/skywalk/IOSkywalkSupport.cpp'
for line in ('kr = mapOverwrite(addr, fRegion->getSegmentSize(), prot);',
             'assert(KERN_SUCCESS == kr);',
             'ret = region->updateMappingsForArena(this, true, (const void *)mapper);',
             'assert(kIOReturnSuccess == ret);'):
    if line not in (root/sky).read_text():
        raise SystemExit('missing Skywalk operation or check')
print('SWEET release local annotations checked. Skywalk operations and assertions preserved.')
changed = {defs,config,bsd,init,io,listing,cpu,mono,*release_locals}

# A Qualcomm CPU has no Apple CPMU. Give doconf a board-specific profile
# without Apple's performance-event, CPI or energy telemetry drivers.
# Keep the complete upstream protection, logging and tracing settings.
profile = (root/'config/MASTER.arm64.MacOSX').read_text()
apple_pmu = '#  CPU_COUNTERS_BASE = [ config_cpu_counters config_pervasive_cpi config_pervasive_energy ]'
if profile.count(apple_pmu) != 1:
    raise SystemExit('unexpected Apple performance counter profile')
ppl = '#  ARM_EXTRAS_BASE = [ config_pmap_ppl ]'
local_ppl = '#  ARM_EXTRAS_BASE = [ config_pmap_ppl nos_arm_pmap ]'
sweet_profile = profile.replace(apple_pmu, '#  CPU_COUNTERS_BASE = [ ]').replace(ppl, local_ppl)
changes = [(a,b) for a,b in zip(profile.splitlines(),sweet_profile.splitlines()) if a!=b]
if changes != [(ppl,local_ppl),(apple_pmu,'#  CPU_COUNTERS_BASE = [ ]')]:
    raise SystemExit('unexpected configuration change')
with (root/'config/MASTER.arm64.sweet.MacOSX').open('x') as f:
    f.write(sweet_profile)

# Do not pretend all DMA is coherent. Retain actual cache operations. The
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
changed.update({machine,cache})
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
changed |= restrict_storage(root,insert)
changed |= apply_cpu(root,insert)
changed |= require_protected_cpu(root,insert)
changed |= add_platform_sources(root,insert)
changed |= attach_affinity(root,insert)
# Cold entry must be an explicit launch under the new monitor contract.
# This marker only prevents accidental invocation. No authentication
# decision is based on it. The firmware must authenticate before launch.
insert('osfmk/arm64/start.s','Lsweet_cold_cpu0:\n','''    movz x14, #0x0001
    movk x14, #0x5445, lsl #16
    movk x14, #0x4545, lsl #32
    movk x14, #0x5357, lsl #48
    cmp x3, x14
    b.ne Lsweet_cold_stop
''')
changed |= apply_arithmetic(root,insert)
changed |= apply_width(root,insert)
changed |= apply_selectors(root,insert)
changed |= attach(root,dest,listing,insert)
shutil.copyfile(board/'hfsx/sweet_hfsx.h',dest/'sweet_hfsx.h')
handoff = (dest/'handoff.c').relative_to(root)
insert(handoff,'#include "gate.h"\n','#include "sweet_hfsx.h"\n')
insert(handoff,'    struct lab_input request = {\n','''    /* Only after the protected mapping and each translation are verified. */
    if (sweet_hfsx_preflight((const void *)(uintptr_t)va, (size_t)SWEET_LAB_DISK_BYTES)
        != SWEET_HFSX_CANDIDATE) return 0;
''',before=True)
changed |= stage_view(root,insert)
if set(git('diff','--name-only').splitlines()) != changed:
    raise SystemExit('unexpected change to Apple sources')
for line in git('diff','--numstat').splitlines():
    add, remove, name = line.split('\t')
    if int(remove) != int(name == defs):
        raise SystemExit(f'unexpected removal in {name}')
if not git('grep','-F','IOSecureBSDRoot(', '--', bsd):
    raise SystemExit('secure BSD root validation missing')
git('diff','--exit-code','--','config','security')
git('diff','--check')
print(git('diff','--stat'))
print('SWEET target staged. Upstream kernel security options unchanged.')
