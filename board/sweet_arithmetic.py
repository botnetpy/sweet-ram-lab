"""Keep the original floating-point domains and order of evaluation."""
def apply_arithmetic(root, insert):
    conversions = {
        'libkern/c++/OSNumber.cpp': {
            210: ('fpValue += inValue;', 'fpValue += static_cast<double>(inValue);')
        },
        'bsd/net/classq/classq_fq_codel.c': {
            1166: ('inv_sqrt * interval', 'inv_sqrt * (float)interval'),
            **{n:('fast_inv_sqrt(status->count)', 'fast_inv_sqrt((float)status->count)')
               for n in (1289,1310,1361)}
        },
        'bsd/netinet/tcp_prague.c': {
            113: ('/ tp->t_maxseg;', '/ (float)tp->t_maxseg;'),
            133: ('(elapsed_time -', '((float)elapsed_time -'),
            134: ('* tp->t_maxseg;', '* (float)tp->t_maxseg;'),
            182: ('tp->t_maxseg * alpha_aimd', '(float)tp->t_maxseg * alpha_aimd'),
            307: ('win * cubic_beta', '(float)win * cubic_beta')
        }
    }
    for path,edits in conversions.items():
        lines = (root/path).read_text().splitlines()
        for n,(old,new) in edits.items():
            line = lines[n-1]
            if line.count(old)!=1 or lines.count(line)!=1 or line.endswith('\\'):
                raise ValueError(f"unexpected conversion {path}:{n}")
            branch = '#if defined(ARM64_BOARD_CONFIG_SWEET)\n'+line.replace(old,new)+'\n#else\n'
            insert(path, '\n'+line+'\n', '\n'+branch.rstrip('\n'), before=True)
            insert(path, branch+line+'\n', '#endif\n')
    return set(conversions)
