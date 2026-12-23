"""Stage SWEET ARM64 modules on the disposable 8796 tree."""
from pathlib import Path
import shutil
from source import ROOT as root, verify
from cache_abi import adapt as cache_abi
from width import adapt as widths
from legacy_io import adapt as adapt_io
from profiling import adapt as profiling
from swap import adapt as memory_only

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
# Clang 16 accepts automatic zero-initialization directly. Keep the active
# initializer and delete only the retired acknowledgement option.
makefile = root/defs
flags = makefile.read_text()
ack = "\t-enable-trivial-auto-var-init-zero-knowing-it-will-be-removed-from-clang \\\n"
active = "\t-ftrivial-auto-var-init=zero \\\n"
if flags.count(ack) != 1 or flags.count(active+ack) != 1:
    raise SystemExit("Unexpected zero-init flags")
makefile.write_text(flags.replace(active+ack, active))
# The generic mobile build exposes two distinct bool padding fields named
# reserved10. Give the Rosetta padding a unique name without moving a bit.
pmap = root/"osfmk/arm/pmap/pmap.h"
body = pmap.read_text()
field = "\tbool reserved10;\n#endif /* defined(CONFIG_ROSETTA) */"
if body.count(field) != 1 or body.count("bool reserved10;") != 2:
    raise SystemExit("Unexpected pmap layout")
pmap.write_text(body.replace(field, field.replace("reserved10", "reserved_rosetta")))
print("SWEET16 retained automatic zero-initialization and disambiguated one pmap padding name")
# These newer Xcode diagnostics stay visible for the imported 8796 source.
# Keep -Werror for all other categories. Do not change runtime CFI flags.
insert(defs, "\nCWARNFLAGS_STD = ", """
ifeq ($(CURRENT_MACHINE_CONFIG),SWEET)
WARNFLAGS_STD := $(WARNFLAGS_STD) -Wno-error=suggest-override -Wno-error=suggest-destructor-override -Wno-error=cast-function-type-strict -Wno-error=unused-but-set-variable -Wno-error=four-char-constants -fno-caret-diagnostics
endif
""", True)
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
#if defined(__arm64__)
#if !defined(__ARM_ARCH) || __ARM_ARCH != 8 || __ARM_ARCH_ISA_A64 != 1 || __ARM_ARCH_PROFILE != 'A'
#error SWEET requires a compiler targeting AArch64 ARMv8-A
#endif
#if defined(__ARM_ARCH__) && __ARM_ARCH__ != __ARM_ARCH
#error SWEET conflicting ARM version
#endif
#ifndef __ARM_ARCH__
#define __ARM_ARCH__ __ARM_ARCH
#endif
#define __ARM_VMSA__ 8
#define __ARM_VFP__ 4
#endif
#endif

""", True)
insert("osfmk/arm64/proc_reg.h", "#elif defined (BCM2837) /* Raspberry Pi 3 */", """#elif defined(ARM64_BOARD_CONFIG_SWEET)
#define MMU_I_CLINE 6
#define MMU_CLINE   6

""", True)

# Preserve mobile protections. No Apple KPC or KPERF counter backend is
# available on this board. Do not invent a hardware counter count.
cache_abi(root, insert)
widths(root)
adapt_io(root)
profiling(root)
memory_only(root)
mobile = (root/"config/MASTER.arm64").read_text()
perf = "#  PERF_DBG_BASE =  [ mach_kdp config_serial_kdp PERFMON_BASE kperf kpc ]"
if mobile.count(perf) != 1:
    raise SystemExit("Unexpected performance configuration")
mobile = mobile.replace(perf, "#  PERF_DBG_BASE =  [ mach_kdp config_serial_kdp ]")
master = (root/"config/MASTER").read_text()
if "CONFIG_ENFORCE_SIGNED_CODE" in master+mobile or "ARM_EXTRAS_BASE =" in master+mobile:
    raise SystemExit("Review upstream mobile options")
mobile = "#  ARM_EXTRAS_BASE = [ nos_arm_pmap nos_arm_asm ]\n" + mobile
mobile += "\noptions CONFIG_ENFORCE_SIGNED_CODE # <config_enforce_signed_code>\n"
# The public release lists two source files for Apple's memory controller
# which are not present in the tree. No AMCC hardware is selected for SWEET.
units = root/"osfmk/conf/files.arm64"
rows = units.read_text().splitlines(True)
absent = {f"osfmk/arm64/amcc_rorgn_{suffix}.c" for suffix in ("ppl","common")}
missing = {r.split()[0] for r in rows if "optional nos_arm_asm" in r
           and not (root/r.split()[0]).exists()}
if missing != absent:
    raise SystemExit(f"Review unavailable ARM64 inputs {sorted(missing)}")
units.write_text("".join(r for r in rows if not r.split() or r.split()[0] not in absent))
print("SWEET16 selected public pmap and ARM assembly, no Apple AMCC sources present")
# The reset-vector ABI for power-gated idle is unavailable. The diagnostic
# stays awake on one CPU. This does not satisfy the protection monitor ABI.
cpu = 'osfmk/arm64/cpu.c'
reg = '#ifdef MONITOR\n\t\tmonitor_call(MONITOR_SET_ENTRY,'
insert(cpu, reg, """#if defined(ARM64_BOARD_CONFIG_SWEET)
		idle_enable = FALSE;
		wfi = 0;
#else
""", True)
insert(cpu, '#error MONITOR undefined, WFI power gating may not operate correctly\n#endif /* MONITOR */', '\n#endif')
print("SWEET16 excludes power-gated idle, with monitor activation still required")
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
print("SWEET16 staged six kernel units and checked startup ordering. No Apple performance counters.")
print("SWEET16 no flash storage, persistent logger, HFS provider or firmware supplied by this board")

# Close the second (per-filesystem) retry loop inside vfs_mountroot as
# well as the outer BSD loop. Never authorize a disk by its name alone.
vfs = "bsd/vfs/vfs_subr.c"
shutil.copyfile("ios16/root_policy.h", dest/"root_policy.h")
insert(vfs, "extern int (*mountroot)(void);", """
#if defined(ARM64_BOARD_CONFIG_SWEET)
#include "../../pexpert/arm/sweet/root_policy.h"
#endif""")
insert(vfs, "\tKDBG_RELEASE(DBG_MOUNTROOT | DBG_FUNC_START);\n", """#if defined(ARM64_BOARD_CONFIG_SWEET)
	if (mountroot != NULL) {
		return ENODEV;
	}
#endif
""")
insert(vfs, '\t\tmp = vfs_rootmountalloc_internal(vfsp, "root_device");', """#if defined(ARM64_BOARD_CONFIG_SWEET)
		if (!sweet16_hfs_provider(vfsp->vfc_name, sizeof(vfsp->vfc_name))) {
			continue;
		}
#endif
""", True)
bound = """#if defined(ARM64_BOARD_CONFIG_SWEET)
		if (!sweet16_mount_bound(bdevvp_rootvp, rootvp, mp->mnt_devvp,
		    mp->mnt_flag & MNT_RDONLY, mp->mnt_flag & MNT_ROOTFS, mp->mnt_vtable == vfsp)) {
			panic("SWEET invalid root binding");
		}
#endif
"""
insert(vfs, '\t\tmp = vfs_rootmountalloc_internal(vfsp, "root_device");\n\t\tmp->mnt_devvp = rootvp;\n', bound)
insert(vfs, '\t\tif (!error) {\n\t\t\tif (bdevvp_rootvp != rootvp) {',
       '\t\tif (!error) {\n'+bound+'\t\t}\n', True)
insert(vfs, '\t\tvfs_rootmountfailed(mp);\n#if CONFIG_MACF\nfail:\n#endif\n',
       '#if defined(ARM64_BOARD_CONFIG_SWEET)\n\t\treturn error ? error : ENODEV;\n#else\n')
insert(vfs, '\t\t\tprintf("%s_mountroot failed: %d\\n", vfsp->vfc_name, error);\n\t\t}\n', '#endif\n')
print("SWEET16 guarded HFS dispatch, read-only vnode identity and inner mount retry")
