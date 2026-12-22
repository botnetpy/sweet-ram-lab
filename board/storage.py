"""Tighten registration at the original dispatch points on SWEET only."""
import re

def restrict_storage(root, insert):
    mem = 'bsd/dev/memdev.c'
    stubs = 'bsd/kern/bsd_stubs.c'
    polled = 'iokit/Kernel/IOPolledInterface.cpp'
    conf = (root/'bsd/dev/arm64/conf.c').read_text()
    table = conf.split('struct bdevsw   bdevsw[] =', 1)[1].split('};', 1)[0]
    entries = re.sub(r'/\*.*?\*/', '', table, flags=re.S).replace('{','').split(',')
    if [s.strip() for s in entries if s.strip()] != ['NO_BDEVICE'] * 24:
        raise ValueError('unexpected static block-device slot')
    insert(mem, 'struct mdev {', '''#if defined(ARM64_BOARD_CONFIG_SWEET)
#ifdef CONFIG_MEMDEV_INSECURE
#error SWEET must not expose insecure memory disks
#endif
#include "../../pexpert/arm/sweet/storage.h"
int sweet_accept_block(int, const struct bdevsw *);
int sweet_accept_char(int, const struct cdevsw *);
int sweet_accept_block(int i, const struct bdevsw *p)
{
	return sweet_block_allowed(i, p, &mdevbdevsw);
}
int sweet_accept_char(int i, const struct cdevsw *p)
{
	return p && sweet_char_allowed(i, p, &mdevcdevsw, p->d_type == D_DISK);
}
#endif

''', before=True)
    # Keep the upstream mdevadd symbol but deny generic requests. Only the
    # checked boot adapter references the private one-shot entry point.
    signature = 'dev_t\nmdevadd(int devid, uint64_t base, unsigned int size, int phys)'
    insert(mem, signature, '''#if defined(ARM64_BOARD_CONFIG_SWEET)
dev_t
mdevadd(int devid, uint64_t base, unsigned int size, int phys)
{
	(void)devid;
	(void)base;
	(void)size;
	(void)phys;
	return (dev_t)-1;
}
dev_t sweet_md0_add(int, uint64_t, unsigned int, int);
dev_t
sweet_md0_add(int devid, uint64_t base, unsigned int size, int phys)
#else
''', before=True)
    # Use the original allocation and its complete checks on the allowed path.
    insert(mem, '#else\n'+signature, '\n#endif')
    insert(mem, signature+'\n#endif\n{\n\tint i;', '''
#if defined(ARM64_BOARD_CONFIG_SWEET)
	static unsigned taken;
	if (!sweet_take_slot(&taken, devid, base, size, phys)) {
		return (dev_t)-1;
	}
#endif''')
    # The monitor keeps the root immutable. Reject changes before any
    # data movement, even if a caller skips the ordinary open path.
    original = (root/mem).read_text()
    def entry(marker):
        lines = [s for s in original.splitlines(keepends=True) if marker in s]
        if len(lines) != 1:
            raise ValueError('Review md0 driver site '+marker)
        return lines[0]
    def guard(read):
        return ('devid != 0 || !sweet_md_readable(devid, mdev[devid].mdFlags & mdInited,\n'
                '\t    mdev[devid].mdFlags & mdRO, mdev[devid].mdFlags & mdPhys, '+read+')')
    def reject_before(marker, read):
        insert(mem,entry(marker),'#if defined(ARM64_BOARD_CONFIG_SWEET)\n'
               '\tif ('+guard(read)+') {\n\t\treturn EROFS;\n\t}\n#endif\n',before=True)
    insert(mem,entry('mdFlags |= mdInited;'),'''#if defined(ARM64_BOARD_CONFIG_SWEET)
	mdev[devid].mdFlags |= mdRO;
#endif
''',before=True)
    reject_before('if ((flags & FWRITE)', '!(flags & FWRITE)')
    reject_before('if (uio->uio_offset < 0)', 'uio->uio_rw == UIO_READ')
    insert(mem,entry('devid = minor(buf_device(bp));'),'''#if defined(ARM64_BOARD_CONFIG_SWEET)
	if ('''+guard('(buf_flags(bp) & B_READ) != 0')+''' ||
	    !sweet_md_block_in_range((uint64_t)buf_blkno(bp), mdev[devid].mdSecsize)) {
		buf_setresid(bp, buf_count(bp));
		buf_seterror(bp, EROFS);
		buf_biodone(bp);
		return;
	}
#endif
''')
    insert(mem,entry('/* This is a write */'),'''#if defined(ARM64_BOARD_CONFIG_SWEET)
		panic("SWEET RAM request changed direction during mapping");
#else
''')
    insert(mem,'\t}\n\t/*\n\t * buf_unmap takes care of all the cases\n','#endif\n',before=True)
    # Return read-only capabilities and never allow an arbitrary sector
    # size. Only RAM geometry changes are possible through SETBLOCKSIZE.
    insert(mem,entry('switch (cmd) {'),'''#if defined(ARM64_BOARD_CONFIG_SWEET)
	if ('''+guard('1')+''') {
		return ENXIO;
	}
	if (cmd == DKIOCISWRITABLE) {
		*f = 0;
		return 0;
	}
	if (cmd == DKIOCGETMAXBLOCKCOUNTWRITE || cmd == DKIOCGETMAXSEGMENTCOUNTWRITE) {
		*o = 0;
		return 0;
	}
	if (cmd == DKIOCSETBLOCKSIZE && !sweet_md_block_in_range(0, *f)) {
		return EINVAL;
	}
#endif
''',before=True)
    print('SWEET md0 read-only gates cover opens, character and block requests and writable queries')
    for letter, param, kind in [('b','bsw','block'), ('c','csw','char')]:
        fn = f'{letter}devsw_add(int index, const struct {letter}devsw * {param})\n{{'
        insert(stubs, fn, f'''
#if defined(ARM64_BOARD_CONFIG_SWEET)
	extern int sweet_accept_{kind}(int, const struct {letter}devsw *);
	if (!sweet_accept_{kind}(index, {param})) {{
		return -1;
	}}
#endif''')
    # Do not compile the polled disk implementation at all on SWEET. Preserve
    # the real signatures and the OSObject metadata above the implementation.
    text = (root/polled).read_text()
    start = 'IOPolledFilePollers *\nIOPolledFilePollers::copyPollers('
    bodies = re.findall(r'^(IOReturn|IOMemoryDescriptor \*|IOPolledFilePollers \*)\n'
                        r'(IOPolledFile(?:Pollers::)?\w+)\(([^;{}]+)\)\n\{',text,re.M)
    expected = {'Pollers::copyPollers','PollersOpen','PollersClose','PollersSetEncryptionKey',
                'GetIOBuffer','Open','Close','PollersSetup','Seek','Write','Flush','Read'}
    if len(bodies) != len(expected) or {name for _,name,_ in bodies} != {'IOPolledFile'+s for s in expected}:
        raise ValueError('polled entry points changed')
    # Preserve the base class virtual method as well as its vtable entry.
    virtual, = re.findall(r'^IOReturn\nIOPolledInterface::setEncryptionKey\([^;{}]+\)\n\{\n'
                          r'\s*return kIOReturnUnsupported;\n\}', text,re.M)
    denial = ['#if defined(ARM64_BOARD_CONFIG_SWEET)', virtual, '']
    for result,name,params in bodies:
        denial.extend([result, name+'('+params+')', '{'])
        args = [re.search(r'(\w+)$',v.strip())[1] for v in params.split(',')]
        for param in args:
            if name == 'IOPolledFileOpen' and param in ('fileVars','imagePath'):
                denial.append(f'\tif ({param}) {{ *{param} = NULL; }}')
            else:
                denial.append(f'\t(void){param};')
        denial.extend(['\treturn '+('NULL' if '*' in result else 'kIOReturnUnsupported')+';', '}', ''])
    denial.append('#else')
    insert(polled,start,'\n'.join(denial)+'\n',before=True)
    with (root/polled).open('a') as out:
        out.write('\n#endif /* ARM64_BOARD_CONFIG_SWEET */\n')
    print('24 empty static block slots. 12 polled entry points deny I/O on SWEET.')
    return {mem, stubs, polled}
