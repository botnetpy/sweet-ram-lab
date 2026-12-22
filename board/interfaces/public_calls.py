"""Compile only the public caller declarations. No provider or kernel is linked."""
import os
import re
import subprocess
import sys
from pathlib import Path

if os.environ.get("GITHUB_ACTIONS") != "true" or os.environ.get("RUNNER_OS") != "macOS":
    raise SystemExit("macOS CI only")
xnu = Path('xnu')
def git(*args):
    return subprocess.check_output(['git','-C',str(xnu),*args],text=True).strip()

assert git('rev-parse','HEAD') == 'ac9718fb1af618d5ce8678d0dc6e8a58f252216f'
amfi = 'libkern/libkern/amfi/amfi.h'
pmap = 'osfmk/vm/pmap_cs.h'
img = 'EXTERNAL_HEADERS/img4/firmware.h'
assert not git('diff','HEAD','--',amfi,pmap,img,'EXTERNAL_HEADERS/CoreEntitlements')
source = (xnu/amfi).read_text()
def select(first,last):
    if source.count(first)!=1 or source.count(last)!=1:
        raise ValueError(first)
    a=source.index(first)
    return source[a:source.index(last,a)+len(last)]

tc = select('#define TRUST_CACHE_INTERFACE_VERSION', '} TrustCacheInterface_t;')
ce = select('#define OSENTITLEMENTS_INTERFACE_VERSION', '} OSEntitlementsInterface_t;')
defs = select('struct proc;', 'typedef struct proc* proc_t;')
provider = 'typedef struct _img4_runtime img4_runtime_t;'
assert provider in (xnu/img).read_text()
groups = [('TrustCache', tc, 15), ('OSEntitlements', ce, 9)]
checks = []
for name,group,expected in groups:
    table = name + 'Interface'
    body = group.split('typedef struct _'+table+' {')[1].split('}')[0]
    members = re.findall(r'^\s*(\w+)\s+(\w+);',body,re.M)
    assert members[0] == ('uint32_t','version') and len(members) == expected + 1
    if name == 'TrustCache':
        assert [v for t,v in members[10:12]] == ['queryGetUUID','constructInvalid']
    for typedef,member in members[1:]:
        checks.append('CHECK(sizeof((('+table+'_t *)0)->'+member+') == sizeof('+typedef+'));')
    print('Public callback declarations', name, expected)

# Include the exact by-value member declarations. No complete private layout is inferred.
fields = re.findall(r'^\s*((?:TrustCache_t|CEContext_t)\s+\w+;)',(xnu/pmap).read_text(),re.M)
assert len(fields) == 4
unit = '''
#include <mach/kern_return.h>
#include <TrustCache/API.h>
#include <CoreEntitlements/V2/API.h>
#if !defined(__arm64e__) || !__has_feature(ptrauth_calls)
#error arm64e required
#endif
#ifdef __cplusplus
#define CHECK(x) static_assert(x, #x)
#else
#define CHECK(x) _Static_assert(x, #x)
#endif
''' + provider + '\n' + defs + '\n' + tc + '\n' + ce + '''
CHECK(TRUST_CACHE_INTERFACE_VERSION == 4);
CHECK(OSENTITLEMENTS_INTERFACE_VERSION == 2);
struct sweet_public_fields {
''' + '\n'.join(fields) + '''
};
CHECK(sizeof(struct sweet_public_fields) >= 3 * sizeof(CEContext_t) + sizeof(TrustCache_t));
typedef void (*sweet_init_t)(TrustCacheRuntime_t *, TrustCacheMutableRuntime_t *,
                             bool, bool, bool, const img4_runtime_t *);
sweet_init_t sweet_init_type_check(void) {
    return &trustCacheInitializeRuntime;
}
''' + '\n'.join(checks) + '\n'
dest = Path(sys.argv[1]).resolve()
dest.relative_to(Path(os.environ['RUNNER_TEMP']).resolve())
dest.write_text(unit)
print("Checked 4 public by-value declarations. No binary-layout inference.")
