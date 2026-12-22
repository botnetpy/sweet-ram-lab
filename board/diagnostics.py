"""Bound the CI output and keep compiler source snippets on the temporary runner."""
from collections import Counter
from pathlib import Path
import re
import sys

errors = Counter()
failed = Counter()
link_issues = Counter()
symbols = set()
warnings = Counter()
unused = set()
root = str(Path('xnu').resolve()) + '/'
# No context lines, source dumps or object contents in the job log.
with open(sys.argv[1],errors='replace') as stream:
    for line in stream:
        if re.match(r'^(ld(64)?|libtool): ',line) and 'warning:' not in line:
            message = re.sub(r'/\S+/','',line.strip())[:200]
            link_issues[message] += 1
        match = re.match(r'\s*"(_[A-Za-z0-9_$.]+)", referenced from:',line)
        if match:
            symbols.add(match[1])
        if 'error:' in line or 'fatal error:' in line:
            line = line.rsplit(root,1)[-1].strip()
            line = re.sub(r'/Users/runner/[^ :]+/', '', line)
            line = re.sub(r'[\x00-\x1f]', ' ',line)
            errors[line[:295]] += 1
        if 'warning:' in line:
            match = re.search(r'\[(-W[^]]+)\]',line)
            warnings[match[1] if match else 'uncategorized'] += 1
            if 'set but not used' in line or 'unused-but-set-variable' in line:
                unused.add(line.rsplit(root,1)[-1].split('warning:')[0][-105:])
        if '*** [' in line:
            m = re.search(r'\*\*\* \[([^]]+)\] Error [1-9]',line)
            if m:
                failed[Path(m[1]).name[:120]] += 1
print('Distinct compiler diagnostics',len(errors))
for message,n in errors.most_common(120):
    print('SWEET error',n,message)
for word in ('MONITOR undefined','CoreEntitlements/V2/API.h','TrustCache/API.h'):
    print('Diagnostic count',word,sum(n for line,n in errors.items() if word in line))
print('Warning categories',warnings.most_common(15))
print('Unused assignment locations',len(unused))
for path in sorted(unused)[:60]:
    print('Unused assignment',path)
print('Failed prerequisites',len(failed))
for name,n in failed.most_common(90):
    print('Failed target',n,name)
for message,n in link_issues.most_common(20):
    print('Linker diagnostic',n,message)
print('Distinct unresolved names reported',len(symbols))
for name in sorted(symbols,key=lambda name:(not name.startswith('_sweet_'),name))[:300]:
    print('Unresolved symbol',name[:128])
