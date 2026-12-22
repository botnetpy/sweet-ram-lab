"""Synthetic SweetTest metadata. Emit inert fixtures into the sanitizer pipe only."""
import os
from struct import pack
import sys

BLOCK = 4096
PAGE = 16384
BASE = 1 << 32


def payload(with_envelope):
    # Fake content, empty digest slots, no signatures, no runnable code.
    cd = pack('>9I4B', 0xfade0c02, 240, 0x20400, 0 if with_envelope else 2,
              112, 88, 0, 4, PAGE, 32, 2, 0, 12).ljust(88, b'\0')
    cd += b'fixture-only'.ljust(24, b'\0') + bytes(128)
    if with_envelope:
        trailer = pack('>II', 0xfade0b01, 12) + b'TEST'
        envelope = pack('>7I', 0xfade0cc0, 280, 2, 0, 28, 0x10000, 268) + cd + trailer
    else:
        envelope = pack('>5I', 0xfade0cc0, 260, 1, 0, 20) + cd

    def segment(name, vm, size, start, count, access, section=b''):
        return pack('<II16s4Q4I', 25, 72+len(section), name, vm, size, start,
                    count, access, access, int(bool(section)), 0) + section

    section = pack('<16s16sQQ8I', b'__text', b'__TEXT', BASE+1024, 4,
                   1024, 2, 0, 0, 0x80000400, 0, 0, 0)
    buf = pack('<8I', 0xfeedfacf, 0x0100000c, 0, 2, 5, 600, 1, 0)
    buf += segment(b'__PAGEZERO', 0, BASE, 0, 0, 0)
    buf += segment(b'__TEXT', BASE, PAGE, 0, PAGE, 5, section)
    buf += segment(b'__LINKEDIT', BASE+PAGE, PAGE, PAGE, len(envelope), 1)
    buf += pack('<4I256xQ8x', 5, 288, 6, 68, BASE+1024)
    buf += pack('<4I', 29, 16, PAGE, len(envelope))
    assert len(buf) == 632
    return (buf.ljust(1024, b'\0') + b'TEST').ljust(PAGE, b'\0') + envelope


def node(kind, height, records):
    b = pack('>8xbBHH', kind, height, len(records), 0)
    offsets = [len(b)]
    for r in records:
        b += r
        offsets.insert(0, len(b))
    return b.ljust(BLOCK-2*len(offsets), b'\0') + b''.join(pack('>H', x) for x in offsets)


def tree(records):
    root = int(bool(records))
    head = pack('>H4I2H2IHIBBI64x', root, root, len(records), root, root, BLOCK,
                516 if root else 10, 4, 3-root, 0, 4*BLOCK, 0, 188 if root else 0,
                6 if root else 2)
    bitmap = bytes([192 if root else 128]) + bytes(BLOCK-257)
    return node(1, 0, [head, bytes(128), bitmap]) + (node(-1, 1, records) if root else b'')


def extent(start, size, clump=0):
    blocks = (size+BLOCK-1)//BLOCK
    return pack('>QIIII56x', size, clump, blocks, start, blocks)


def volume(data):
    records = {}
    stamp = 1234
    for parent, name, cnid, children in [
            (1, 'SweetTest', 2, 2), (2, 'dev', 16, 0), (2, 'sbin', 17, 1),
            (17, 'launchd', 18, 0)]:
        file = cnid == 18
        metadata = pack('>HHII4I14xH40xI', 2 if file else 1, 2 if file else 16,
                        children, cnid, *([stamp]*4), 0o100755 if file else 0o40755,
                        2 if cnid == 2 else 0)
        if file:
            metadata += extent(10, len(data)) + bytes(80)
        records[parent, name] = metadata
        records[cnid, ''] = pack('>HHIH', 4 if file else 3, 0, parent, len(name)) + name.encode('utf-16-be')
    catalog = []
    for (parent, name), value in sorted(records.items()):
        key = pack('>IH', parent, len(name)) + name.encode('utf-16-be')
        catalog.append(pack('>H', len(key)) + key + value)

    head = pack('>2sHI4sI4I', b'HX', 5, 256, b'SwT1', 0, stamp, stamp, 0, 0)
    head += pack('>10IQ', 1, 2, BLOCK, BLOCK, 4080, 15, BLOCK, BLOCK, 19, 1, 1)
    head += bytes(32) + extent(1, BLOCK, BLOCK)
    head += extent(2, PAGE, PAGE) + extent(6, PAGE, PAGE) + bytes(160)
    assert len(head) == 512 and 4*BLOCK < len(data) <= 5*BLOCK
    b = bytearray(16 << 20)
    b[1024:1536] = b[-1024:-512] = head
    b[BLOCK:BLOCK+2] = b'\xff\xfe'
    b[BLOCK+511] = 1
    b[2*BLOCK:3*BLOCK] = tree([])
    b[6*BLOCK:8*BLOCK] = tree(catalog)
    b[10*BLOCK:10*BLOCK+len(data)] = data
    return b


if __name__ == '__main__':
    if os.environ.get('GITHUB_ACTIONS') != 'true' or sys.stdout.isatty():
        raise SystemExit('Use the temporary runner test pipe')
    for status in (False, True):
        sys.stdout.buffer.write(volume(payload(status)))
