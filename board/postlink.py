"""Inspect the SWEET link on the temporary Mac. Nothing here loads the kernel."""
import hashlib
import os
from pathlib import Path
import re
import struct
import subprocess

from export_view import _projection


ROOT = Path('xnu')
BUILD = ROOT / 'BUILD'
NAME = 'kernel.release.sweet'
OBJ = BUILD / 'obj/RELEASE_ARM64_SWEET'
PROVIDERS = {
    '_sweet_vendor_cpu_tunables', '_sweet_vendor_pac_bootstrap',
    '_sweet_vendor_pac_switch', '_sweet_vendor_pac_enable_jop',
    '_sweet_vendor_pac_disable_jop', '_sweet_platform_exchange',
    '_sweet_hfsx_preflight'
}
PUBLIC = {'_pmap_cs_configuration', '_pmap_has_iofilter_protected_write',
          '_pmap_cache_attributes'}


def require(ok, message):
    if not ok:
        raise SystemExit('SWEET postlink rejected ' + message)


def read_image(path):
    require(path.is_file() and not path.is_symlink() and
            path.resolve().is_relative_to(BUILD.resolve()), 'unexpected image path')
    data = path.read_bytes()
    require(len(data) >= 32, 'short Mach header')
    magic, cpu, sub, kind, count, size = struct.unpack_from('<6I', data)
    require((magic, cpu, sub & 0xffffff, kind) == (0xfeedfacf, 0x100000c, 2, 2),
            'expected a thin ARM64e executable')
    offset, end = 32, 32 + size
    require(0 < count <= size // 8 and end <= len(data), 'load command extent')
    segments, entries, tables = [], [], []
    for _ in range(count):
        require(offset + 8 <= end, 'short load command')
        cmd, n = struct.unpack_from('<II', data, offset)
        require(n >= 8 and n % 8 == 0 and offset + n <= end, 'load command size')
        if cmd == 0x19:  # LC_SEGMENT_64
            require(n >= 72, 'short segment')
            va, span, fileoff, length, _, prot, nsects = struct.unpack_from(
                '<4Q3I', data, offset + 24)
            require(n == 72 + nsects * 80 and va + span <= 1 << 64 and
                    fileoff + length <= len(data), 'segment bounds')
            if span:
                segments.append((va, va + span, va + min(span, length), prot))
        elif cmd == 0x2:  # LC_SYMTAB
            require(n == 24, 'symbol table command')
            tables.append(struct.unpack_from('<4I', data, offset + 8))
        elif cmd == 0x5:  # LC_UNIXTHREAD, ARM_THREAD_STATE64.pc after 32 registers
            require(n >= 16, 'thread command')
            flavor, words = struct.unpack_from('<II', data, offset + 8)
            require(flavor == 6 and words == 68 and 16 + 4 * words <= n, 'thread state')
            entries.append(struct.unpack_from('<Q', data, offset + 16 + 32 * 8)[0])
        offset += n
    require(offset == end and segments and len(tables) == 1, 'missing segments or symbol table')
    require(len(entries) == 1, 'expected a single ARM64 kernel entry')
    pc = entries[0]

    def executable(addr):
        return addr % 4 == 0 and any(lo <= addr and addr + 4 <= limit and prot & 4
                                    for lo, _, limit, prot in segments)

    require(executable(pc), 'kernel entry outside file-backed executable code')
    start, total, strings, bytes_ = tables[0]
    require(total > 0 and start + 16 * total <= len(data) and
            strings + bytes_ <= len(data), 'symbol or string extent')
    names = data[strings:strings + bytes_]
    defined, external, missing = {}, set(), set()
    for index, flags, section, desc, value in struct.iter_unpack(
            '<IBBHQ', data[start:start + 16 * total]):
        if flags & 0xe0 or not index:  # debugging records or no name
            continue
        endname = names.find(b'\0', index)
        require(endname >= index, 'symbol name outside string table')
        name = names[index:endname].decode('utf-8', errors='replace')
        symbol_type = flags & 0x0e
        if not name:
            continue
        if symbol_type in (0, 0x0c):  # N_UNDF or N_PBUD
            missing.add(name)
            continue
        if flags & 1 and not flags & 0x10:  # N_EXT excluding private externs
            external.add(name)
        if symbol_type == 0x0e and section and not desc & 0x80:  # strong N_SECT
            defined.setdefault(name, []).append(value)

    # Independent tool check. Keep any private names on the runner.
    unresolved = subprocess.check_output(['xcrun', 'nm', '-uj', path], text=True)
    require(not missing and not unresolved.strip(), 'remaining named imports')
    _, omitted = _projection(ROOT)
    require(PUBLIC <= external and not omitted & external, 'export contract')
    print('SWEET postlink', path.name, 'bytes', len(data), 'SHA256',
          hashlib.sha256(data).hexdigest(), 'segments', len(segments),
          'virtual span', max(s[1] for s in segments) - min(s[0] for s in segments),
          'ARM64e entry in executable code, no named imports, required exports retained')
    return pc, defined, external, executable


def main():
    require(os.getenv('GITHUB_ACTIONS') == 'true' and os.getenv('RUNNER_OS') == 'macOS',
            'expected temporary macOS runner')
    failed = int(os.getenv('SWEET_MAKE_EXIT', '0')) != 0
    raw = OBJ / (NAME + '.unstripped.noctf')
    if failed and not raw.exists():
        print('SWEET postlink unavailable, make failed before producing the raw kernel')
        return
    pc, definitions, exports, executable = read_image(raw)
    bad = sorted(name for name in PROVIDERS if len(definitions.get(name, [])) != 1 or
                 not executable(definitions[name][0]))
    require(not bad, 'missing, ambiguous or non-code providers ' + ' '.join(bad))
    require(not PROVIDERS & exports, 'private board APIs exported to extensions')
    print('SWEET postlink strong private code definitions', *sorted(PROVIDERS))
    if '__start' in definitions:
        require(definitions['__start'] == [pc], 'entry differs from __start')
    if '_LowResetVectorBase' in definitions:
        require(definitions['_LowResetVectorBase'] == [pc & ~0xfff], 'reset vector placement')
    # This narrow scan is supplementary. Generic VFS APIs and an absence of
    # matching driver names cannot establish physical storage isolation.
    indicators = [s for s in definitions if re.search(
        r'^_sweet_?(?:ufs|scsi|nvme|persist(?:ent)?_log|disk_write)', s, re.I)]
    print('SWEET postlink board storage name matches', len(indicators),
          'hardware isolation and monitor availability unverified')
    require(not indicators, 'unexpected board storage path')
    installed = BUILD / 'dst/System/Library/Kernels' / NAME
    stripped = OBJ / NAME
    for label, path in [('stripped', stripped), ('installed', installed)]:
        if not path.exists():
            print('SWEET postlink', label, 'unavailable')
            require(failed, 'missing ' + label + ' output after successful make')
            continue
        new_pc, _, new_exports, _ = read_image(path)
        require(new_pc == pc and new_exports == exports, label + ' entry or export drift')
        print('SWEET postlink', label, 'entry and export set match the raw kernel')
    print('SWEET static inspection only. No hardware, boot, firmware or filesystem verification.')


if __name__ == '__main__':
    main()
