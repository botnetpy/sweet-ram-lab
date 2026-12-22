"""SWEET has no Apple peripheral kexts. Keep every live kernel import mandatory."""
import hashlib
import os
from pathlib import Path
import plistlib
import re
import shutil
import subprocess


_MANIFEST = 'Private.arm64.exports'
_SHA256 = 'd9b0627edae96148126d5aa14f1c349ccb1197e88214de22a2ecd2a898627e13'
# Exact, one-based lines in the pinned ARM64 private ABI. No prefix filtering.
# 93-108 are the private IOMMU client API, 110-138 NVMe, SART and DART,
# 143 UAT. Keep pmap_cache_attributes (109) and the generic Private.exports.
_C_LINES = {*range(93, 109), *range(110, 139), 143}
# The unavailable Apple UAT class is separate from the C descriptor.
# Keep the four adjacent buffer/guard-page methods, which XNU implements.
_UAT_LINES = set(range(150,169))
_LINES = _C_LINES | _UAT_LINES
_QUERIES = {'_pmap_has_iofilter_protected_write', '_pmap_cs_configuration'}


def _projection(root):
    source = root / 'config' / _MANIFEST
    data = source.read_bytes()
    if source.is_symlink() or hashlib.sha256(data).hexdigest() != _SHA256:
        raise ValueError('Unexpected upstream ARM64 private ABI')
    lines = dict(enumerate(data.splitlines(keepends=True), 1))
    c = {lines[n].decode('ascii').strip() for n in _C_LINES}
    uat = {lines[n].decode('ascii').strip() for n in _UAT_LINES}
    if len(c) != 46 or not all(re.fullmatch(r'_[a-z0-9_]+', n) for n in c):
        raise ValueError('Unexpected private peripheral declarations')
    if len(uat)!=19 or not all(re.fullmatch(r'__Z(?:N|TV)26IOUnifiedAddressTranslator[A-Za-z0-9_]*',n) for n in uat):
        raise ValueError('Unexpected private UAT declarations')
    omitted = c | uat
    return b''.join(value for n, value in lines.items() if n not in _LINES), omitted


def stage_view(root, insert):
    """Redirect only the SWEET config submake, including its VPATH prerequisites."""
    root = Path(root)
    projected, omitted = _projection(root)
    # Source hits can be comments, inactive conditionals or declarations.
    # Always check actual object imports independently in audit().
    terms = sorted(n[1:] for n in omitted if not n.startswith('__Z')) + ['IOUnifiedAddressTranslator']
    pattern = r'(^|[^[:alnum:]_])_?(' + '|'.join(terms) + r')([^[:alnum:]_]|$)'
    hits = subprocess.run(
        ['git', '-C', str(root), 'grep', '-IlE', pattern, '--',
         '*.c', '*.cpp', '*.cc', '*.h', '*.hpp', '*.s', '*.S', '*.inc'],
        stdout=subprocess.PIPE, text=True)
    if hits.returncode not in (0, 1):
        hits.check_returncode()
    print('SWEET peripheral identifiers in tracked source files', hits.stdout.splitlines())
    view = root / 'sweet-kpi'
    shutil.copytree(root / 'config', view, symlinks=True)
    (view / _MANIFEST).write_bytes(projected)
    # MakeInc.dir passes SOURCE on the command line. Match the exact original
    # path and leave the parent, other components and other machines alone.
    defs = 'makedefs/MakeInc.def'
    # XNU probes SDKROOT and KDKROOT for the matching archive and private
    # exports. The signed KDK has a separate SDK payload on this builder.
    # Keep XNU's normal lookup authoritative. Never load the library twice.
    insert(defs, '  endif # TIGHTBEAM_IN_SDK\nendif\n', '''
ifeq ($(CURRENT_MACHINE_CONFIG),SWEET)
ifneq ($(SWEET_TIGHTBEAM_DIR),)
ifneq ($(XNU_CONFIG_TIGHTBEAM),1)
    XNU_CONFIG_TIGHTBEAM := 1
    LD_KERNEL_ARCHIVES += -Wl,-force_load,$(SWEET_TIGHTBEAM_DIR)/libTightbeam.a
    TIGHTBEAM_EXPORTS := $(SWEET_TIGHTBEAM_DIR)/libTightbeam.exports
endif
endif
endif
''')
    insert(defs, 'export VPATH = .:$(SOURCE)\n', '''ifeq ($(CURRENT_MACHINE_CONFIG),SWEET)
ifeq ($(abspath $(SOURCE)),$(abspath $(SRCROOT)/config))
override SOURCE := $(SRCROOT)/sweet-kpi/
endif
endif
''', before=True)
    print('SWEET private extension ABI excludes', len(omitted), 'unavailable peripheral names')
    return {defs}


def _imports(paths, omitted):
    """Inspect the relocatable inputs, including each archive member, before dead stripping."""
    observed = set()
    for i in range(0, len(paths), 48):
        group = paths[i:i + 48]
        if any(not p.is_file() or not p.stat().st_size for p in group):
            raise ValueError('Incomplete input to SWEET symbol audit')
        result = subprocess.run(['xcrun', 'nm', '-uj', *group], text=True,
                                capture_output=True, check=True)
        # Feature-disabled translation units can legitimately have no symbols.
        for line in result.stderr.splitlines():
            if line.strip() and not line.rstrip().endswith(': no symbols'):
                raise ValueError('Incomplete nm inspection: ' + line)
        names = set(result.stdout.split())
        if names & omitted or any('26IOUnifiedAddressTranslator' in s for s in names):
            raise ValueError(f'Live import of unavailable peripheral API {sorted(names & omitted)} '
                             f'in {[p.name for p in group]}')
        observed.update(names)
    return observed


def compiled_inputs(paths):
    # XNU osfmk/conf/Makefile.template emits genassym.o with -S.
    # Confirm it is the offsets source consumed by sed, never assume a
    # failed nm means an arbitrary .o is safe to ignore.
    for p in paths:
        if p.name == 'genassym.o' and p.parts[-3:-1] == ('osfmk','RELEASE'):
            source = p.read_text(encoding='utf-8')
            if '\0' in source or not re.search(r'^\s*DEFINITION__define__\w+:',source,re.M):
                raise ValueError('Review genassym offsets source')
            print('SWEET verified genassym.o is generated assembly text')
        else:
            yield p


def audit(root, build, archive):
    """Validate the generated extension ABI and reject even weak peripheral imports."""
    root, build, archive = Path(root), Path(build), Path(archive)
    projected, omitted = _projection(root)
    view = root / 'sweet-kpi'
    if (view / _MANIFEST).read_bytes() != projected:
        raise ValueError('Unexpected SWEET ARM64 manifest')
    for original in (root / 'config').glob('*.exports'):
        if original.name != _MANIFEST and (view / original.name).read_bytes() != original.read_bytes():
            raise ValueError('Unexpected change to ' + original.name)

    files = [p for p in build.rglob('*')
             if 'SWEET' in str(p.relative_to(build)).upper() and p.is_file()]
    objects = sorted(compiled_inputs(p for p in files if p.suffix in ('.o', '.cpo', '.a')))
    seen = _imports(objects, omitted)
    _imports([archive], omitted)
    defined = set()
    for k in range(0,len(objects),48):
        defs = subprocess.check_output(['xcrun','nm','-gUj',*objects[k:k+48]],
                                       text=True,stderr=subprocess.DEVNULL)
        defined.update(defs.split())
    board_defs = set(subprocess.check_output(['xcrun','nm','-gUj',archive],text=True).split())
    required_drivers = {'_sweet_platform_exchange','_sweet_vendor_cpu_tunables',
                        '_sweet_vendor_pac_bootstrap','_sweet_vendor_pac_switch',
                        '_sweet_vendor_pac_disable_jop','_sweet_vendor_pac_enable_jop'}
    if required_drivers - (board_defs & seen):
        raise ValueError('Missing SWEET client import or archive definition')
    print('SWEET verified all six reference and definition pairs before final linkage')
    if any('26IOUnifiedAddressTranslator' in n for n in (defined | board_defs)):
        raise ValueError('Unexpected Apple UAT definition, review the board ABI')
    print('SWEET absent UAT class checked against 19 C++ declarations, definitions and imports')
    tb = Path(os.environ['SWEET_TIGHTBEAM_DIR'])/'libTightbeam.a'
    deps = subprocess.check_output(['xcrun','nm','-arch','arm64e','-uj',tb],text=True)
    if omitted & set(deps.split()):
        raise ValueError('Unexpected peripheral import in Tightbeam')
    # Positive controls ensure nm saw the actual kernel calls, even on a failed link.
    needed = {'_sweet_gate_entry', '_sweet_gate_lock', '_sweet_gate_root'}
    if needed - seen:
        raise ValueError(f'Incomplete SWEET import audit, missing {sorted(needed - seen)}')
    print('SWEET checked', len(objects), 'compiled inputs and', archive.name,
          'for all', len(omitted), 'unavailable peripheral imports')

    # Apple generates these before the final link. Check both consumers,
    # including alias targets and intact private protection queries.
    lists = [p for p in files if p.name == 'all-kpi.exp']
    if len(lists) != 1:
        raise ValueError(f'Expected one SWEET linker export list, found {len(lists)}')
    kpi = lists[0]
    exports = set(kpi.read_text().splitlines())
    aliases = set(kpi.with_name('all-alias.exp').read_text().split())
    candidates = sorted(n for n in exports if n.startswith('__Z') and
                        '*' not in n and n not in defined | board_defs | aliases)
    print('SWEET C++ export candidates outside board and kernel inputs', len(candidates))
    for n in candidates[:36]:
        print('SWEET external C++ candidate',n[:142])
    records = plistlib.loads((kpi.parent / 'config/Private.symbolset.plist').read_bytes())['Symbols']
    private = {value if key != 'SymbolPrefix' else value + '*'
               for record in records for key, value in record.items()}
    tb_symbols = set(tb.with_suffix('.exports').read_text().replace(':','\n').splitlines())
    tb_symbols = {s for s in tb_symbols if s.startswith('_')}
    if not tb_symbols or tb_symbols - (private & exports):
        raise ValueError('Missing Tightbeam symbols in XNU generated metadata')
    print('Tightbeam paired exports validated in linker list and private manifest')
    required = _QUERIES | set(projected.decode('ascii').replace(':', '\n').splitlines())
    if omitted & (exports | aliases | private):
        raise ValueError('Unavailable SWEET peripheral ABI advertised in generated metadata')
    missing = required - (exports & private)
    if missing:
        raise ValueError(f'SWEET lost required private exports {sorted(missing)}')
    print('SWEET linker and private symbol set validated, both pmap protection queries retained')
