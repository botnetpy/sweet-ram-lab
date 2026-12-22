"""Decode XNU 12377.121.6 scalar callback cookies and 32-bit user frames."""


def apply_selectors(root, insert):
    """Add SWEET branches around pinned sites, retaining every upstream line."""
    changed = set()
    guard = '#if defined(ARM64_BOARD_CONFIG_SWEET)\n'

    def branch(path, token, replacement, *, before=0, after=0):
        lines = (root / path).read_text().splitlines()
        matches = [n for n, line in enumerate(lines) if token in line]
        if len(matches) != 1:
            raise ValueError(f'expected one {token!r} in {path}')
        index = matches[0]
        original = '\n'.join(lines[index - before:index + after + 1])
        updated = replacement(original) if callable(replacement) else replacement
        if not updated or updated == original:
            raise ValueError(f'no replacement for {token!r} in {path}')
        anchor = '\n' + original + '\n'
        insert(path, anchor, '\n' + guard + updated + '\n#else', before=True)
        insert(path, '\n#else' + anchor, '#endif\n')
        changed.add(path)

    # timer_call_enter_with_leeway carries the timer flavor in p1. p0 is
    # the actual group pointer. Validate before indexing the flavor arrays.
    branch('osfmk/kern/thread_call.c', 'flavor = (thread_call_flavor_t) p1;',
           '\tif ((uintptr_t)p1 >= TCF_COUNT) {\n'
           '\t\tpanic("SWEET invalid delayed timer flavor");\n'
           '\t}\n'
           '\tthread_call_flavor_t flavor = (thread_call_flavor_t)(uintptr_t)p1;')

    # frag6_save_context stored an ICMP parameter offset in a scratch
    # field. Never emit truncated address bits on an invalid cookie.
    frag = 'bsd/netinet6/frag6.c'
    branch(frag, 'return (int)m->m_pkthdr.pkt_hdr;',
           '\tconst uintptr_t saved_offset = (uintptr_t)m->m_pkthdr.pkt_hdr;\n'
           '\treturn saved_offset <= __INT_MAX__ ? (int)saved_offset : -1;')
    scrub = '\t\t\tfrag6_scrub_context(merr);\n'
    insert(frag, scrub, guard +
           '\t\t\tif (param < 0) {\n'
           '\t\t\t\tm_drop(merr, DROPTAP_FLAG_DIR_IN | DROPTAP_FLAG_L2_MISSING,\n'
           '\t\t\t\t    DROP_REASON_IP_FRAG_NOT_ACCEPTED, NULL, 0);\n'
           '\t\t\t\tcontinue;\n'
           '\t\t\t}\n'
           '#endif\n')

    # F_SETIOTYPE takes a 32-bit flags word in the scalar syscall argument.
    # Keep param_ptr intact for VNOP_IOCTL and preserve all permission checks.
    branch('bsd/kern/kern_descrip.c', 'param = (uint32_t) param_ptr;',
           '\t\t\tparam = (uint32_t)uap->arg;')

    # These selectors come from SYSCTL_PROC registrations. Narrow only
    # within the timer enum or a potentially valid signed performance level.
    branch('bsd/kern/kern_sysctl.c', 'oid = (int)arg1;',
           '\tif ((uintptr_t)arg1 > SCAN_POSTPONES) {\n'
           '\t\treturn EINVAL;\n'
           '\t}\n'
           '\tint oid = (int)(uintptr_t)arg1;')
    branch('bsd/kern/kern_mib.c', 'int perflevel = (int)arg1;',
           '\tint perflevel = -1;\n'
           '\tif ((arg2 & CTLHW_PERFLEVEL) && (uintptr_t)arg1 <= __INT_MAX__) {\n'
           '\t\tperflevel = (int)(uintptr_t)arg1;\n'
           '\t}')

    # The original switch rejects unknown requests and the existing
    # KTPL_MAX check bounds the array index. Retain full width until then.
    perf = 'osfmk/kperf/kperfbsd.c'
    branch(perf, 'type = (enum kperf_request)arg1;',
           '\tconst uintptr_t type = (uintptr_t)arg1;')
    branch(perf, 'limit = (enum kptimer_period_limit)arg1;',
           '\tconst uintptr_t limit = (uintptr_t)arg1;')

    # This is an actual user address, not a selector. After proc_unlock,
    # reject a wrapped or out-of-range frame through the normal bad path.
    # Compute member addresses in user address space without fabricating
    # kernel pointers. Leave sigreturn token creation and copyout intact.
    signal = 'bsd/dev/arm/unix_signal.c'
    frame = 'struct user_sigframe32'
    member = f'&(({frame}*)sp)->'
    branch(signal, '(user32_addr_t)' + member + 'mctx);',
           lambda old: (
               '\t\tif (sp > __UINT32_MAX__ - (sizeof(user_frame.uf32) - 1u) ||\n'
               '\t\t    stack_size > __UINT32_MAX__) {\n'
               '\t\t\tgoto bad;\n'
               '\t\t}\n' +
               old.replace('(user32_addr_t)' + member + 'mctx',
                           f'sp + __builtin_offsetof({frame}, mctx)')),
           before=1)
    branch(signal, '(user_addr_t)' + member + 'uctx;',
           f'\t\tp_uctx = sp + __builtin_offsetof({frame}, uctx);')
    branch(signal, '(user32_addr_t)' + member + 'sinfo,',
           lambda old: old.replace('(user32_addr_t)' + member + 'sinfo',
                                   f'(user32_addr_t)(sp + __builtin_offsetof({frame}, sinfo))'),
           before=1, after=1)

    # Entry cookies have a single flag above the syscall number. Match
    # the uintptr_t conversion used by the other systrace callbacks.
    branch('bsd/dev/dtrace/systrace.c', 'int sysnum = SYSTRACE_SYSNUM(parg);',
           '\tif ((uintptr_t)parg >> (SYSTRACE_SHIFT + 1)) {\n'
           '\t\tdesc->dtargd_ndx = DTRACE_ARGNONE;\n'
           '\t\treturn;\n'
           '\t}\n'
           '\tint sysnum = SYSTRACE_SYSNUM((uintptr_t)parg);')
    return changed
