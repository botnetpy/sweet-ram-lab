"""Add only SWEET-specific changes to a clean disposable Apple source checkout."""
from pathlib import Path
import os
import subprocess
import re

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
vm_flags, = re.findall(r'^MACHINE_FLAGS_ARM64_VMAPPLE = .+$', (root/defs).read_text(), re.M)
insert(defs, vm_flags, '\nMACHINE_FLAGS_ARM64_SWEET = -DARM64_BOARD_CONFIG_SWEET -march=armv8.2-a')
insert(config, '#ifndef HAS_UNCORE_CTRS', '''#ifdef ARM64_BOARD_CONFIG_SWEET
/* Capacity bounds for SM7150. Only the boot CPU is brought up initially.
 * These bounds imply no Apple-specific hardware capabilities. */
#define MAX_L2_CLINE 7
#define MAX_CPUS 8
#define MAX_CPU_CLUSTERS 2
#define MAX_CPU_CLUSTER_PHY_ID 7
#endif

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

changed = {defs,config,bsd}
if set(git('diff','--name-only').splitlines()) != changed:
    raise SystemExit('unexpected change to Apple sources')
for line in git('diff','--numstat').splitlines():
    add, remove, name = line.split('\t')
    if int(remove) != int(name == defs):
        raise SystemExit(f'unexpected removal in {name}')
if not git('grep','-F','IOSecureBSDRoot(', '--', bsd):
    raise SystemExit('secure BSD root validation missing')
git('diff','--exit-code','--','config','osfmk','security')
git('diff','--check')
print(git('diff','--stat'))
print('SWEET target staged. Upstream kernel security options and CPU implementation unchanged.')
