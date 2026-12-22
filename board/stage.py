"""Add only SWEET-specific changes to a clean disposable Apple source checkout."""
from pathlib import Path
import os
import subprocess
import re
import shutil
from storage import restrict_storage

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
insert(defs, '# Opt-ins:\nWARNFLAGS_STD :=', 'WARNFLAGS_STD := $(WARNFLAGS_STD) -Wno-error=reserved-identifier\n\n', before=True)
vm_flags, = re.findall(r'^MACHINE_FLAGS_ARM64_VMAPPLE = .+$', (root/defs).read_text(), re.M)
insert(defs, vm_flags, '\nMACHINE_FLAGS_ARM64_SWEET = -DARM64_BOARD_CONFIG_SWEET -march=armv8.2-a')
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
insert(init, 'boot_args const_boot_args BOOTARGS_SECTION_ATTR;', '''
#if defined(ARM64_BOARD_CONFIG_SWEET)
extern uint64_t sweet_original_args_va;
uint64_t sweet_original_args_va BOOTARGS_SECTION_ATTR;
#endif''')
insert(init, '\tconst_boot_args = *args;', '''#if defined(ARM64_BOARD_CONFIG_SWEET)
	sweet_original_args_va = (uintptr_t)args;
#endif
''', before=True)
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
for src in [Path('binding.h'), Path('ram_guard.h'), board/'handoff.h', board/'storage.h',
            board/'boot/sweet_boot.h', board/'irq/sweet_irq.h']:
    shutil.copyfile(src,dest/src.name)
for src in [Path('binding.c'), board/'handoff.c', board/'boot/sweet_boot.c',
            board/'irq/sweet_irq.c', board/'irq/sweet_irq_el1.c']:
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
    'iokit/Kernel/IOUserServer.cpp': {3255:'msgid',3560:'machid',4926:'ret',6598:'ret'},
    'osfmk/UserNotification/KUNCUserNotifications.c': {82:'kr'},
    'osfmk/kdp/kdp.c': {n:'cnt' for n in (444,478,512,934,976)}
}
for path, sites in release_locals.items():
    f = root/path
    lines = f.read_text().splitlines(keepends=True)
    for n, local in sorted(sites.items(), reverse=True):
        if not re.fullmatch(r'\s*\w+\s+'+local+r';\s*', lines[n-1]):
            raise ValueError(f'unexpected declaration in {path} at {n}')
        lines.insert(n, f'#if defined(ARM64_BOARD_CONFIG_SWEET) && RELEASE\n#pragma unused({local})\n#endif\n')
    f.write_text(''.join(lines))
changed = {defs,config,bsd,init,io,listing,cpu,mono,*release_locals}
changed |= restrict_storage(root,insert)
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
