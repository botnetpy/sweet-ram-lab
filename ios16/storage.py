"""Stage the SWEET read-only md0 policy on the pinned XNU 8796 source.

This is a source transformation and audit only. The caller stages the board
headers, checked handoff and trusted loader independently. No image is made.
"""
from collections import Counter
from pathlib import Path
import importlib.util
import os
import re
import subprocess
import tempfile

REV = '1b191cb58250d0705d8a51287127505aa4bc0789'
MEM = 'bsd/dev/memdev.c'
STUBS = 'bsd/kern/bsd_stubs.c'
POLLED = 'iokit/Kernel/IOPolledInterface.cpp'
CONF = 'bsd/dev/arm64/conf.c'
IO = 'iokit/bsddev/IOKitBSDInit.cpp'
BSD = 'bsd/kern/bsd_init.c'
PINS = {
    MEM: '3e6bffa8c48e2b8aad082a5f874c45935d4d23fb',
    STUBS: 'fb05d211acec05ff7298244d34866926adcc1290',
    POLLED: '61c970d67863e1315946510de15dda5f35a036f4',
    CONF: '9dece7927cdedce86df0d552962ed315746fad38',
    IO: '5219fb0d9ed6a4704c6e9a7ecf9944a9df9abc3e',
    BSD: '4df41ba1f61b57d3ed6033f63af707b7b63800ea',
    'bsd/dev/mem.c': 'c64e6360139348c0b9ca3daf079297e586080623',
    'pexpert/pexpert/arm64/boot.h': '2c2186ffbca5b4784b4614afb663a0ff0a6c79ed',
}
CHANGED = {MEM, STUBS, POLLED, IO, BSD}
BOARD = Path('board')
GUARD = '#if defined(ARM64_BOARD_CONFIG_SWEET)\n'
POLLED_API = re.compile(r'^(IOReturn|IOMemoryDescriptor \*|IOPolledFilePollers \*)\n'
                        r'(IOPolledFile(?:Pollers::)?\w+)\(([^;{}]+)\)\n\{', re.M)


def require(ok, message):
    if not ok:
        raise ValueError(message)


def splice(text, anchor, extra, before=False):
    require(text.count(anchor) == 1, 'Nonunique 8796 storage insertion site')
    pos = text.index(anchor) + (0 if before else len(anchor))
    return text[:pos] + extra + text[pos:]


def ordered(text, *parts):
    pos = 0
    for part in parts:
        pos = text.index(part, pos) + len(part)


def guarded(body):
    return GUARD + body.rstrip() + '\n#endif\n'


def apply_devices(work):
    """Adapt the common 12-entry policy to both 8796 Open overloads.

    The OSSharedPtr overload delegates only to the raw variant. Keep its
    original checked signature in both branches. In the SWEET branch clear
    both outputs directly, including the reference-counted smart pointer.
    """
    original = (work/POLLED).read_text()
    methods = POLLED_API.findall(original)
    opens = [params for _, name, params in methods if name == 'IOPolledFileOpen']
    require(len(methods) == 13 and len(opens) == 2 and
            'OSData ** imagePath' in opens[0] and
            opens[1] == opens[0].replace('OSData ** imagePath', 'OSSharedPtr<OSData>& imagePath'),
            'Unknown polled storage API')
    signature = 'IOReturn\nIOPolledFileOpen(' + opens[1] + ')\n{\n'
    begin = original.index(signature)
    end = original.index('\n}\n', begin) + 3
    # Only the scratch view used by the common generator lacks the overload.
    # Preserve every original byte below the new conditional branch.
    (work/POLLED).write_text(original[:begin] + original[end:])

    def insert(name, anchor, extra, before=False):
        target = work/name
        target.write_text(splice(target.read_text(), anchor, extra, before))

    spec = importlib.util.spec_from_file_location('sweet_storage_common', BOARD/'storage.py')
    common = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(common)
    require(common.restrict_storage(work, insert) == {MEM, STUBS, POLLED}, 'Policy scope changed')

    start = original.index('IOPolledFilePollers *\nIOPolledFilePollers::copyPollers(')
    staged = (work/POLLED).read_text()
    branch, separator, _ = staged[start:].partition('#else\n')
    require(separator and branch.startswith(GUARD) and staged[:start] == original[:start],
            'Unexpected generated polled branch')
    branch += signature + '''\t(void)filename;
\t(void)flags;
\t(void)setFileSize;
\t(void)fsFreeSize;
\t(void)write_file_addr;
\t(void)write_file_len;
\t(void)volumeCryptKey;
\t(void)keySize;
\tif (fileVars) { *fileVars = NULL; }
\timagePath.reset();
\treturn kIOReturnUnsupported;
}
'''
    require(Counter(POLLED_API.findall(branch)) == Counter(methods) and
            branch.count('return kIOReturnUnsupported;') == 12 and
            branch.count('return NULL;') == 2 and
            branch.count('*fileVars = NULL;') == 2 and '*imagePath = NULL;' in branch and
            'imagePath.reset();' in branch and
            not re.search(r'for_direct_io|VNOP_|vnode_|->startIO|->write', branch),
            'Incomplete 8796 polled I/O guard')
    (work/POLLED).write_text(original[:start]+branch+'#else\n'+original[start:]+
                             '\n#endif /* ARM64_BOARD_CONFIG_SWEET */\n')

    # ARM64 has a static character memory device at slot 3. Leave null and
    # zero support intact, but require its upstream kernel-memory denial.
    ordered((work/CONF).read_text(), 'struct cdevsw cdevsw[]', '[3] = {', 'mmread, mmwrite,',
            'mmmmap, eno_strat, eno_getc, eno_putc, D_DISK')
    ordered((work/'bsd/dev/mem.c').read_text(), 'switch (minor(dev))', 'case 0:',
            'return ENODEV;', 'case 1:', '#if !CONFIG_DEV_KMEM', 'return ENODEV;')
    insert(MEM, '#ifdef CONFIG_MEMDEV_INSECURE\n#error SWEET',
           '#if CONFIG_DEV_KMEM\n#error SWEET requires kernel memory device access disabled\n#endif\n', True)
    # Limit the character read offset before the original base calculation.
    line, = [s for s in (work/MEM).read_text().splitlines(True) if 'mdata = ((addr64_t)' in s]
    insert(MEM, line, guarded('''\tif ((uint64_t)uio->uio_offset > SWEET_LAB_DISK_BYTES) {
\t\treturn EINVAL;
\t}'''), True)

    mem = (work/MEM).read_text()
    ordered(mem, 'mdevopen(dev_t', 'sweet_md_readable(', '!(flags & FWRITE)', 'return EROFS;',
            'mdevrw(dev_t', 'uio->uio_rw == UIO_READ', 'return EROFS;', 'uio_offset > SWEET_LAB_DISK_BYTES',
            'mdata = ((addr64_t)', 'uiomove64(', 'mdevstrategy(struct buf *bp)',
            '(buf_flags(bp) & B_READ) != 0', '!sweet_md_block_in_range(', 'buf_seterror(bp, EROFS);',
            'buf_biodone(bp);', 'blkoff = buf_blkno(bp)', 'buf_map(bp,', '/* This is a write */',
            GUARD, 'panic("SWEET RAM request changed direction during mapping");', '#else',
            'bcopy((void *)vaddr', '#endif', 'DKIOCISWRITABLE)', '*f = 0;', 'return 0;',
            'DKIOCGETMAXSEGMENTCOUNTWRITE)', '*o = 0;', 'DKIOCSETBLOCKSIZE && !sweet_md_block_in_range',
            'switch (cmd)', 'dev_t\nmdevadd(', 'return (dev_t)-1;', 'dev_t\nsweet_md0_add(',
            'sweet_take_slot(', 'bdevsw_add(-1, &mdevbdevsw)', 'cdevsw_add_with_bdev(-1, &mdevcdevsw,',
            'mdFlags |= mdRO;', 'mdFlags |= mdInited;')
    ordered((work/STUBS).read_text(), 'bdevsw_add(int index,', 'if (!sweet_accept_block(index, bsw))',
            'return -1;', 'bdevsw[index] = *bsw;', 'cdevsw_add(int index,',
            'if (!sweet_accept_char(index, csw))', 'return -1;', 'cdevsw[index] = *csw;',
            'cdevsw_add_with_bdev(int index,', 'index = cdevsw_add(index, csw);')
    print('SWEET 8796 verified 24 empty static block slots, read-only md0 and 13 polled denials including both Open overloads.')


def apply_root(work):
    io = (work/IO).read_text()
    # This is a diagnostic with no persistent recovery state. The only
    # supported response to a recovery request is a reported failure.
    recovery = 'IOSetRecoveryBoot(bsd_bootfail_mode_t mode, uuid_t volume_uuid, boolean_t reboot)\n{\n'
    boundary = '\treturn true;\n}\n\nkern_return_t\nIOFindBSDRoot('
    require(io.count(boundary) == 1 and io.count(recovery) == 1, 'Unknown recovery helper')
    end = io.index(boundary)+len('\treturn true;\n')
    io = io[:end]+'#endif\n'+io[end:]
    io = splice(io, recovery, GUARD+'''	(void)mode;
	(void)volume_uuid;
	(void)reboot;
	return false;
#else
''')
    ordered(io, recovery, GUARD, 'return false;', '#else', 'PEWriteNVRAMProperty(',
            'nvram->sync();', 'PEHaltRestart(', 'return true;\n#endif\n}', 'IOFindBSDRoot(')
    io = splice(io, '#include <pexpert/pexpert.h>\n', guarded('''#include <arm/machine_routines.h>
#include "../../pexpert/arm/sweet/handoff.h"
extern uint64_t sweet_original_args_va;
extern vm_offset_t end_kern;
static uint64_t sweet_to_virtual(uint64_t p) { return ml_static_ptovirt(p); }
static uint64_t sweet_to_physical(uint64_t v) { return ml_static_vtop(v); }'''))
    root = (BOARD/'root.inc').read_text()
    require(GUARD in root and root.rstrip().endswith('#endif'), 'Unexpected root guard')
    io = splice(io, '\tif ((regEntry = IORegistryEntry::fromPath( "/chosen", gIODTPlane ))) {',
                root+'\n', True)
    lookup, = [s for s in io.splitlines(True) if '*root = mdevlookup(xchar);' in s]
    io = splice(io, lookup, guarded('''\t\t\tif (xchar != 0 || *root != sweet_root) {
\t\t\t\tpanic("SWEET changed memory device");
\t\t\t}'''))
    io = splice(io, '\tif ((!matching) && rdBootVar[0]) {',
                guarded('\tpanic("SWEET refuses media fallback");'), True)
    io = splice(io, '\tmatching = IOService::serviceMatching("IOPlatformExpert");\n',
                guarded('\tif (!matching || !functionName || !rootName || strcmp(rootName, "md0")) {\n'
                        '\t\tpanic("SWEET secure-root lookup failed");\n\t}'))
    io = splice(io, '\tassert(pe);\n\t// Returns kIOReturnNotPrivileged is the root device is not secure.\n',
                guarded('\tif (!pe) { panic("SWEET missing secure-root provider"); }'))
    io = splice(io, '\tif (result == kIOReturnNotPrivileged) {\n\t\tmdevremoveall();\n\t}\n',
                guarded('''\tif (result != kIOReturnSuccess) {
\t\tpanic("SWEET requires affirmative secure-root validation");
\t}'''))
    ordered(io, 'extern "C" {', '#include "../../pexpert/arm/sweet/handoff.h"',
            'IOFindBSDRoot( char *', 'if (mountAttempts++)', '#if !CONFIG_SECURE_BSD_ROOT',
            'mountAttempts != 1', 'strcmp(rdBootVar, "md0")', '!sweet_register_root(',
            'didRam = 1;', 'di_root_ramfile(regEntry);', 'if (!didRam)', 'mdevlookup(xchar);',
            'xchar != 0 || *root != sweet_root', 'goto iofrootx;', 'SWEET refuses media fallback',
            'if ((!matching) && rdBootVar[0])', 'IOSecureBSDRoot(const char *', 'callPlatformFunction(',
            'mdevremoveall();', 'if (result != kIOReturnSuccess)', 'SWEET requires affirmative')
    (work/IO).write_text(io)

    bsd = (work/BSD).read_text()
    bsd = splice(bsd, '\terr = IOFindBSDRoot(rootdevice, sizeof(rootdevice), &rootdev, &flags);\n',
                 guarded('''\tif (err || flags || rootdev == NODEV || strcmp(rootdevice, "md0") != 0) {
\t\tpanic("SWEET rejected root selection");
\t}'''))
    bsd = splice(bsd, '\t\tif (0 == (err = vfs_mountroot())) {\n\t\t\tbreak;\n\t\t}\n',
                 guarded('\t\tpanic("SWEET RAM root mount failed (%d)", err);'))
    bsd = splice(bsd, '\tIOSecureBSDRoot(rootdevice);\n', guarded('''\tif (!mountlist.tqh_first || !(mountlist.tqh_first->mnt_flag & MNT_RDONLY)) {
\t\tpanic("SWEET requires a read-only mount");
\t}'''))
    # XNU normally skips this check for a RAM disk. Require the filesystem
    # to authenticate the mounted root as well as the platform response.
    bsd = splice(bsd, '\tif (!bsd_rooted_ramdisk()) {\n\t\tboolean_t require_rootauth = FALSE;',
                 guarded('''\tif (!bsd_rooted_ramdisk() || rootvnode == NULLVP ||
\t    VNOP_IOCTL(rootvnode, FSIOC_KERNEL_ROOTAUTH, NULL, 0, vfs_context_kernel()) != 0) {
\t\tpanic("SWEET RAM root authentication failed");
\t}'''), True)
    bsd = splice(bsd, '\timageboot_type_t imageboot_type = imageboot_needed();\n',
                 guarded('\tif (imageboot_type) { panic("SWEET rejects image root replacement"); }'))
    bsd = splice(bsd, '\tif (bsdmgroot_bootable()) {\n',
                 guarded('\t\tpanic("SWEET rejects base system media");'))
    ordered(bsd, 'if (0 == (err = vfs_mountroot()))', 'SWEET RAM root mount failed',
            'rootdevice[0] =', 'IOSecureBSDRoot(rootdevice);', 'mnt_flag & MNT_RDONLY',
            'VFS_ROOT(mountlist.tqh_first', 'FSIOC_KERNEL_ROOTAUTH', 'SWEET RAM root authentication failed',
            'boolean_t require_rootauth = FALSE;', 'FSIOC_KERNEL_ROOTAUTH',
            'SWEET rejects image root replacement', 'imageboot_setup(imageboot_type);',
            'SWEET rejects base system media', 'bsd_find_basesystem_dmg(dmgpath,',
            'err = IOFindBSDRoot(', 'SWEET rejected root selection', 'strlcpy(rootdevice, "sd0a"')
    (work/BSD).write_text(bsd)
    print('SWEET16 recovery NVRAM writes excluded and RAM filesystem authentication required')
    print('SWEET 8796 staged validated md0 handoff, single read-only mount and mandatory secure-root response.')


def main():
    root = Path('xnu')
    require(os.environ.get('GITHUB_ACTIONS') == 'true' and os.environ.get('RUNNER_OS') == 'macOS'
            and os.environ.get('GITHUB_REPOSITORY') == 'botnetpy/sweet-ram-lab'
            and os.environ.get('GITHUB_WORKSPACE') and
            Path(os.environ['GITHUB_WORKSPACE']).resolve() == Path.cwd().resolve()
            and not root.is_symlink() and (root/'.git').is_dir(),
            'Storage staging requires the isolated SWEET macOS checkout')

    def git(*args):
        return subprocess.check_output(['git','-C',str(root),*args],text=True).strip()

    require(git('rev-parse','HEAD') == REV and not git('status','--porcelain'),
            'Expected pristine pinned XNU 8796')
    with tempfile.TemporaryDirectory(dir=os.environ['RUNNER_TEMP'], prefix='sweet-8796-') as name:
        work = Path(name)
        for filename, digest in PINS.items():
            source = root/filename
            require(source.is_file() and not source.is_symlink() and
                    git('hash-object','--no-filters','--',filename) == digest,
                    'Unexpected source input '+filename)
            (work/filename).parent.mkdir(parents=True, exist_ok=True)
            (work/filename).write_bytes(source.read_bytes())
        apply_devices(work)
        apply_root(work)
        for filename in sorted(CHANGED):
            (root/filename).write_bytes((work/filename).read_bytes())

    require(set(git('diff','--name-only').splitlines()) == CHANGED, 'Unexpected modified file set')
    for row in git('diff','--numstat').splitlines():
        add, remove, filename = row.split('\t')
        require(filename in CHANGED and int(add)>0 and int(remove)==0,
                'Expected additive SWEET guards only')
    git('diff','--check')
    print('SWEET 8796 storage coverage checked on five source files. No mount, VFS provider or hardware validation.')


if __name__ == '__main__':
    main()
