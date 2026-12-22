"""Width fixes for SWEET on the pinned Apple release. Keep the other targets intact."""


def apply_width(root, insert):
    necp = 'bsd/net/necp.c'
    trie = 'bsd/net/trie_utility.c'
    panic = 'osfmk/arm/model_dep.c'
    stack = 'osfmk/kperf/callstack.c'
    paths = {necp, trie, panic, stack}
    source = {p: (root / p).read_text().splitlines(keepends=True) for p in paths}
    sweet = '#if defined(ARM64_BOARD_CONFIG_SWEET)\n'

    def span(path, key, *, before=0, count=1):
        hits = [i for i, line in enumerate(source[path]) if key in line]
        if len(hits) != 1 or hits[0] < before:
            raise ValueError(f'Unexpected source around {path}: {key}')
        start = hits[0] - before
        lines = source[path][start:start + count]
        if len(lines) != count or not lines[-1].endswith('\n'):
            raise ValueError(f'Incomplete source in {path}')
        return ''.join(lines)

    def alternate(path, old, new):
        if old == new or not new.endswith('\n'):
            raise ValueError(f'Invalid width correction in {path}')
        insert(path, old, sweet + new + '#else\n', before=True)
        insert(path, '#else\n' + old, '#endif\n')

    # Diagnostic identities only. Hash heap addresses with the native XNU
    # routine before formatting. Never log a widened raw kernel pointer.
    for path in (necp, trie):
        insert(path, '#include <sys/malloc.h>\n',
               sweet + '#include <vm/vm_kern.h>\n#endif\n')
    for family in ('4', '6'):
        old = span(necp, '#define NECP_DATA_TRACE_LOG_IP' + family + '(', count=7)
        if old.count('(unsigned int)packet') != 1 or old.count('mbuf %X') != 1:
            raise ValueError('NECP trace macro changed')
        new = old.replace('mbuf %X', 'mbuf %llX').replace(
            '(unsigned int)packet', '(unsigned long long)vm_kernel_addrhash((vm_offset_t)packet)')
        alternate(necp, old, new)

    old = span(trie, 'NET_TRIE - initialized - mem %X', count=6)
    if old.count('%X') != 4:
        raise ValueError('Unexpected trie trace format')
    new = old.replace('%X', '%llX')
    for member in ('memory', 'nodes', 'child_maps', 'bytes'):
        key = '(unsigned int)new_trie->' + member
        if new.count(key) != 1:
            raise ValueError(f'Unexpected trie member {member}')
        new = new.replace(key, '(unsigned long long)vm_kernel_addrhash((vm_offset_t)new_trie->' + member + ')')
    alternate(trie, old, new)

    # A ppnum_t is an integer. Preserve the existing zero sentinel and all
    # physical read and pointer-authentication logic.
    old = span(panic, 'ppn = (ppnum_t)NULL;')
    alternate(panic, old, old.replace('(ppnum_t)NULL', '(ppnum_t)0'))
    for reg in ('lr', 'fp'):
        old = span(panic, reg + ' = ml_phys_read_double_64(((((vm_offset_t)ppn)', before=2, count=3)
        if old.count('ppn != (ppnum_t)NULL') != 1:
            raise ValueError('Unexpected page-number test')
        alternate(panic, old, old.replace('(ppnum_t)NULL', '(ppnum_t)0'))

    # gPanicBase is an integer virtual address. Subtract address values only
    # after proving their order and check against the unsigned region size
    # before narrowing. Match PE_get_offset_into_panic_region's strict limit.
    for assignment in ('unsigned int pi_size = ', 'panicbuf_length = '):
        old = span(panic, assignment + '(unsigned int)(debug_buf_ptr - gPanicBase);')
        indent = old[:len(old) - len(old.lstrip())]
        lines = [
            'const uintptr_t sweet_cursor = (uintptr_t)debug_buf_ptr;',
            'const uintptr_t sweet_base = (uintptr_t)gPanicBase;',
            'if (!sweet_base || sweet_cursor < sweet_base ||',
            '    sweet_cursor - sweet_base >= gPanicSize) {',
            '\treturn;',
            '}',
            assignment + '(unsigned int)(sweet_cursor - sweet_base);',
        ]
        alternate(panic, old, ''.join(indent + line + '\n' for line in lines))

    # This code walks both 64-bit kernel frames and 32-bit user frames.
    # Keep full-width kernel comparisons and the explicit user-address mask.
    for key, before, count in (
        ('if ((uint32_t)fp == 0', 0, 1),
        ('(uint32_t)fp > kernStackMax', 0, 2),
        ('((uint64_t)(uint32_t)fp) & 0x00000000FFFFFFFFULL', 2, 4),
    ):
        old = span(stack, key, before=before, count=count)
        alternate(stack, old, old.replace('(uint32_t)fp', '(uintptr_t)fp'))

    print('SWEET width checks staged for NECP, trie logging, panic data and kperf')
    return paths
