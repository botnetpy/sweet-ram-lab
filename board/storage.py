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
