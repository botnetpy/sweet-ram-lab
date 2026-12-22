"""Stage SWEET ARM64 modules on the disposable 8796 tree."""
from pathlib import Path
import shutil
from source import ROOT as root, verify

declarations = verify()
if "sweet_md0_add(" not in (root/"bsd/dev/memdev.c").read_text() or \
   "sweet_register_root(" not in (root/"iokit/bsddev/IOKitBSDInit.cpp").read_text():
    raise SystemExit("Stage RAM restrictions first")


def insert(path, anchor, code, before=False):
    f = root/path
    s = f.read_text()
    if s.count(anchor) != 1:
        raise SystemExit(f"Unexpected anchor in {path}: {anchor!r}")
    i = s.index(anchor) + (0 if before else len(anchor))
    f.write_text(s[:i]+code+s[i:])


defs = "makedefs/MakeInc.def"
insert(defs, "SUPPORTED_ARM64_MACHINE_CONFIGS = BCM2837 T6000 T8101 T8103 VMAPPLE", " SWEET")
insert(defs, "MACHINE_FLAGS_ARM64_BCM2837 = -DARM64_BOARD_CONFIG_BCM2837", """
MACHINE_FLAGS_ARM64_SWEET = -DARM64_BOARD_CONFIG_SWEET -DSWEET_XNU_8796 -march=armv8.2-a""")
insert("pexpert/pexpert/arm64/board_config.h", "#ifndef HAS_UNCORE_CTRS", """#ifdef ARM64_BOARD_CONFIG_SWEET
/* Capacity only. All secondaries must remain parked for the diagnostic. */
#define MAX_L2_CLINE 7
#define MAX_CPUS 8
#define MAX_CPU_CLUSTERS 2
#define MAX_CPU_CLUSTER_PHY_ID 7
#define __ARM_16K_PG__ 1
#define ARM_ARCH_TIMER 1
#endif

""", True)
insert("osfmk/arm64/proc_reg.h", "#elif defined (BCM2837) /* Raspberry Pi 3 */", """#elif defined(ARM64_BOARD_CONFIG_SWEET)
#define MMU_I_CLINE 6
#define MMU_CLINE   6

""", True)

# Keep the full mobile profile. Trust providers still have to be supplied.
mobile = (root/"config/MASTER.arm64").read_text()
for flag in ("config_pmap_ppl", "config_enforce_signed_code", "config_embedded",
             "config_secure_bsd_root", "kernel_integrity"):
    if flag not in mobile:
        raise SystemExit("Missing policy "+flag)
with (root/"config/MASTER.arm64.sweet.MacOSX").open("x") as out:
    out.write(mobile)

init = 'osfmk/arm/arm_init.c'
listing = 'pexpert/conf/files.arm64'
insert(init, '#include <pexpert/pexpert.h>', '''
#if defined(ARM64_BOARD_CONFIG_SWEET)
#include "../../pexpert/arm/sweet/sweet_early.h"
#if !CONFIG_KERNEL_INTEGRITY || !CONFIG_ENFORCE_SIGNED_CODE || !CONFIG_SECURE_BSD_ROOT || !CONFIG_PMAP_PPL
#error SWEET requires the protected mobile configuration
#endif
#endif''')
pe_entry = '\tPE_init_platform(FALSE, args); /* Get platform expert set up */'
insert(init, pe_entry, '''#if defined(ARM64_BOARD_CONFIG_SWEET)
	if (!sweet_early_tree_ok(args, sweet_original_args_va)) {
		panic("SWEET rejected inconsistent hardware tree");
	}
#endif
''', before=True)
insert(init, 'boot_args const_boot_args __attribute__((section("__DATA, __const")));', '''
#if defined(ARM64_BOARD_CONFIG_SWEET)
extern uint64_t sweet_original_args_va;
uint64_t sweet_original_args_va __attribute__((section("__DATA, __const")));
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

dest = root/"pexpert/arm/sweet"
dest.mkdir()
(dest/"md_api.h").write_text(declarations)
for h in ("binding.h", "ram_guard.h", "board/storage.h", "board/handoff.h",
          "board/boot/sweet_boot.h", "board/irq/sweet_irq.h",
          "board/platform/adt/sweet_adt.h", "board/platform/adt/sweet_early.h"):
    shutil.copyfile(h, dest/Path(h).name)
sources = ("binding.c", "board/handoff.c", "board/boot/sweet_boot.c",
           "board/irq/sweet_irq.c", "board/irq/sweet_irq_el1.c", "board/platform/adt/sweet_adt.c")
with (root/listing).open("a") as table:
    for src in map(Path, sources):
        target = dest/("sweet_binding.c" if src.name == "binding.c" else src.name)
        target.write_text("#if defined(ARM64_BOARD_CONFIG_SWEET)\n"+src.read_text()+"\n#endif\n")
        table.write("\n"+target.relative_to(root).as_posix()+" standard\n")
print("SWEET16 staged six kernel units plus the unchanged mobile profile and checked startup ordering")
print("SWEET16 no flash storage, persistent logger, HFS provider or firmware supplied by this board")
