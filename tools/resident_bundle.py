#!/usr/bin/env python3
"""Pack a source-built RP2350 or RP2040 resident ELF into a reclaimable low-flash block."""
import argparse
import struct
import zlib
from pathlib import Path

XIP = 0x10000000
HIGH = 0x10FC0000
END = 0x11000000
ZERO = HIGH - 4096
SECTOR = 4096
MAGIC = 0x49424843  # CHBI
INSTALLABLE = 1  # header word 14, formerly reserved zero
HEADER = struct.Struct('<16I')
PROFILES = {'m1p2': 1, 'm2p2': 2, 'z0p2': 3, 'PCp2': 4, 'm1p1': 5, 'm2p1': 6, 'PCp1': 7,
            'PC3p2': 8}
P1 = {'m1p1', 'm2p1', 'PCp1'}
HDMI_ONLY = {'PCp2', 'PCp1', 'PC3p2'}
P1_IDS = {PROFILES[p] for p in P1}
BOOT2 = 256
P1_RESET = HIGH + 0x201  # ch_p1_reset, fixed by the resident linker script
P1_VECTORS = HIGH + 0x100
VIDEOS = {'HDMI': 1, 'VGA': 2, 'TV': 3, 'TV-SOFT': 4, 'TFT-ST7789': 5, 'TFT-ILI9341': 6,
          'VGA-HDMI': 7}


def align(n, a=SECTOR):
    return (n + a - 1) & ~(a - 1)


def crc(data):
    return zlib.crc32(data) & 0xffffffff


class Elf:
    """ELF32 ARM executable. Map allocated, file-backed sections by PT_LOAD LMA."""
    def __init__(self, data):
        self.data = data
        if len(data) < 52 or data[:7] != b'\x7fELF\x01\x01\x01':
            raise ValueError('expected ELF32 little-endian')
        typ, machine = struct.unpack_from('<HH', data, 16)
        if (typ, machine) != (2, 40):
            raise ValueError('expected ARM executable ELF')
        phoff, shoff = struct.unpack_from('<II', data, 28)
        phsize, phnum, shsize, shnum, shstr = struct.unpack_from('<5H', data, 42)
        if phsize != 32 or shsize != 40 or not phnum or not shnum or shstr >= shnum:
            raise ValueError('unsupported ELF tables')
        self.slice(phoff, phnum * phsize)
        self.slice(shoff, shnum * shsize)
        self.loads = []
        for i in range(phnum):
            ptype, off, vma, lma, filesz, memsz, _, _ = struct.unpack_from('<8I', data, phoff + i * phsize)
            if ptype == 1 and filesz:
                self.slice(off, filesz)
                if filesz > memsz or max(vma, lma) + memsz > 1 << 32:
                    raise ValueError('invalid PT_LOAD span')
                self.loads.append((off, vma, lma, filesz))
        self.sh = [struct.unpack_from('<10I', data, shoff + i * shsize) for i in range(shnum)]
        self.names = self.slice(*self.sh[shstr][4:6])

    def slice(self, off, size):
        if off > len(self.data) or size > len(self.data) - off:
            raise ValueError('ELF range outside file')
        return self.data[off:off + size]

    @staticmethod
    def string(table, off):
        end = table.find(b'\0', off)
        if end < 0:
            raise ValueError('bad ELF string')
        return table[off:end].decode('ascii')

    def allocated(self):
        for name, typ, flags, vma, off, size, *_ in self.sh:
            if not (flags & 2) or typ == 8 or not size:
                continue
            label = self.string(self.names, name)
            addresses = {lma + off - base for base, va, lma, n in self.loads
                         if base <= off and off + size <= base + n and vma == va + off - base}
            if len(addresses) != 1:
                raise ValueError(f'{label}: missing or ambiguous load address')
            yield label, vma, addresses.pop(), self.slice(off, size)

    def symbols(self):
        result = {}
        for _, typ, _, _, off, size, link, _, _, entsize in self.sh:
            if typ != 2:
                continue
            if entsize != 16 or size % 16 or link >= len(self.sh):
                raise ValueError('bad symbol table')
            table = self.slice(*self.sh[link][4:6])
            for pos in range(off, off + size, 16):
                name, value, _, _, _, index = struct.unpack('<IIIBBH', self.slice(pos, 16))
                if name and index:
                    result[self.string(table, name)] = value
        return result


def boot2_crc(data):
    """RP2040 bootrom: CRC-32/MPEG-2 of the first 252 bytes of BOOT2."""
    crc = 0xffffffff
    for b in data[:BOOT2 - 4]:
        crc ^= b << 24
        for _ in range(8):
            crc = ((crc << 1) ^ 0x04c11db7) & 0xffffffff if crc & 0x80000000 else (crc << 1) & 0xffffffff
    return crc


def boot2_words(data):
    return [struct.unpack_from('<I', data, i)[0] for i in range(0, BOOT2 - 4, 4)]


def validate_p1_boot(boot):
    if len(boot) != 8 + BOOT2:
        raise ValueError('invalid RP2040 boot template size')
    boot2 = boot[8:]
    words = boot2_words(boot2)
    if (boot2_crc(boot2) != struct.unpack_from('<I', boot2, BOOT2 - 4)[0] or
            P1_VECTORS not in words or P1_RESET not in words or
            struct.unpack_from('<I', boot, 4)[0] != P1_RESET):
        raise ValueError('RP2040 resident BOOT2 must vector to the high resident')


def validate_images(high, boot):
    if not 132 <= len(high) <= END - HIGH or not 8 <= len(boot) <= SECTOR:
        raise ValueError('invalid resident image size')
    magic0, magic1, version, size, text_start, text_end = struct.unpack_from('<6I', high)
    if (magic0, magic1, version, size) != (0x524c4843, 0x32494241, 2, 24):
        raise ValueError('missing P2 resident descriptor')
    runtime = struct.unpack_from('<6I', high, 24)
    if runtime != (0x54524843, 1, 108, 1, HIGH, HIGH + len(high)):
        raise ValueError('resident runtime span does not match image')
    msp, reset = struct.unpack_from('<2I', boot)
    if not (0x20000000 < msp <= 0x20082000 and msp % 8 == 0 and reset & 1
            and HIGH + 24 <= text_start <= (reset & ~1) < text_end <= HIGH + len(high)):
        raise ValueError('invalid resident reset vector')


def extract(data):
    high_parts = []
    boot = None
    boot2 = None
    for name, vma, lma, payload in Elf(data).allocated():
        last = lma + len(payload)
        if name == '.xip_hdr' and vma == lma == XIP and last <= XIP + SECTOR:
            if boot is not None:
                raise ValueError('duplicate boot header')
            boot = payload
        elif name == '.boot2' and vma == lma == XIP and len(payload) == BOOT2:
            if boot2 is not None:
                raise ValueError('duplicate BOOT2')
            boot2 = payload
        elif name == '.erase' and vma == lma == ZERO and len(payload) == SECTOR:
            pass  # ZERO_BLOCK is application-specific, never part of the bundle.
        elif HIGH <= lma < last <= END:
            high_parts.append((lma, payload))
        else:
            raise ValueError(f'unexpected resident section {name} at 0x{lma:08x}')
    if boot is not None and boot2 is not None:
        raise ValueError('both RP2350 boot header and RP2040 BOOT2')
    if not high_parts or (boot is None and boot2 is None):
        raise ValueError('missing boot header or resident data')
    high_parts.sort(key=lambda x: x[0])
    if high_parts[0][0] != HIGH:
        raise ValueError('resident image does not begin at high address')
    # Use runtime flash_end, including linker padding at the end of the image.
    first = high_parts[0][1]
    # The runtime descriptor is a separate section; find it explicitly.
    runtime = next((p for a, p in high_parts if a == HIGH + 24), b'')
    if len(first) != 24 or len(runtime) != 108:
        raise ValueError('missing fixed resident descriptors')
    end = struct.unpack_from('<I', runtime, 20)[0]
    if not HIGH + 132 <= end <= END:
        raise ValueError('invalid high image end')
    high = bytearray(b'\xff' * (end - HIGH))
    previous = HIGH
    for addr, payload in high_parts:
        if addr < previous or addr + len(payload) > end:
            raise ValueError('overlapping resident sections or section beyond flash_end')
        high[addr - HIGH:addr - HIGH + len(payload)] = payload
        previous = addr + len(payload)
    if boot2 is not None:
        # P1 template: the resident's initial MSP (its high SDK vector table)
        # and ch_p1_reset, then the BOOT2 that installation writes.
        msp = struct.unpack_from('<I', high, P1_VECTORS - HIGH)[0]
        boot = struct.pack('<2I', msp, P1_RESET) + boot2
        validate_p1_boot(boot)
    validate_images(high, boot)
    return bytes(high), boot, boot2 is not None


def validate_installable_p1_resident(data, high, boot):
    syms = Elf(data).symbols()
    msp, reset = struct.unpack_from('<2I', boot)
    if ((syms.get('ch_p1_reset', 0) & ~1) != (P1_RESET & ~1) or
            (syms.get('ch_resident_installable', 0) & ~1) != (P1_RESET & ~1) or
            syms.get('__vectors') != P1_VECTORS or syms.get('__StackTop') != msp):
        raise ValueError('INSTALLABLE requires the RP2040 resident early reset at 0x10fc0200')


def validate_installable_resident(data, high, boot):
    syms = Elf(data).symbols()
    msp, reset = struct.unpack_from('<2I', boot)
    text_start, text_end = struct.unpack_from('<2I', high, 16)
    stub = syms.get('ch_resident_reset_stub', 0)
    marker = syms.get('ch_resident_installable', 0)
    vectors = syms.get('__vectors', 0)
    irq = syms.get('ch_resident_irq_vectors', 0)
    if (stub != reset or (marker & ~1) != (reset & ~1) or
            syms.get('__StackTop') != msp or
            not text_start <= vectors <= text_end - 8 or vectors % 512 or
            not HIGH <= irq <= HIGH + len(high) - 8 or irq % 512):
        raise ValueError('INSTALLABLE requires the resident reset stub and high vector tables')
    sdk_msp, sdk_reset = struct.unpack_from('<2I', high, vectors - HIGH)
    if sdk_msp != msp or not (sdk_reset & 1 and text_start <= (sdk_reset & ~1) < text_end):
        raise ValueError('invalid resident SDK vector table')


def pack(data, profile, video, hid, flash_kib, installable=False):
    if profile not in PROFILES or video not in VIDEOS or hid not in (0, 1):
        raise ValueError('invalid hardware profile')
    if profile in HDMI_ONLY and video != 'HDMI':
        raise ValueError(f'{profile} requires HDMI')
    if profile == 'z0p2' and video == 'VGA-HDMI':
        raise ValueError('z0p2 has no VGA')
    if flash_kib not in (1024, 2048, 4096, 8192, 16384):
        raise ValueError('unsupported physical flash capacity')
    high, boot, p1 = extract(data)
    if (profile in P1) != p1:
        raise ValueError('profile does not match the resident CPU')
    if installable:
        if profile in P1:
            validate_installable_p1_resident(data, high, boot)
        else:
            validate_installable_resident(data, high, boot)
    boot_off = align(HEADER.size + len(high), 4)
    total = align(boot_off + len(boot))
    prefix = struct.pack('<15I', MAGIC, 1, HEADER.size, total, HIGH, len(high), crc(high),
                         boot_off, len(boot), crc(boot), PROFILES[profile], VIDEOS[video], hid, flash_kib,
                         INSTALLABLE if installable else 0)
    result = prefix + struct.pack('<I', crc(prefix)) + high
    result += b'\xff' * (boot_off - len(result)) + boot
    return result + b'\xff' * (total - len(result))


def parse_bundle(bundle):
    if len(bundle) < HEADER.size:
        raise ValueError('truncated bundle')
    f = HEADER.unpack_from(bundle)
    if (f[:4] != (MAGIC, 1, HEADER.size, len(bundle)) or len(bundle) % SECTOR or
            f[4] != HIGH or f[14] not in (0, INSTALLABLE) or crc(bundle[:60]) != f[15]):
        raise ValueError('invalid bundle header')
    high_size, boot_off, boot_size = f[5], f[7], f[8]
    if (not 132 <= high_size <= END - HIGH or not 8 <= boot_size <= SECTOR or
            boot_off != align(HEADER.size + high_size, 4) or
            len(bundle) != align(boot_off + boot_size) or
            f[10] not in PROFILES.values() or f[11] not in VIDEOS.values() or
            (f[10] in {PROFILES[p] for p in HDMI_ONLY} and f[11] != VIDEOS['HDMI']) or
            (f[10] == PROFILES['z0p2'] and f[11] == VIDEOS['VGA-HDMI']) or
            ((f[10] in P1_IDS) != (boot_size == 8 + BOOT2)) or
            f[12] not in (0, 1) or f[13] not in (1024, 2048, 4096, 8192, 16384)):
        raise ValueError('invalid bundle layout/profile')
    high, boot = bundle[HEADER.size:HEADER.size + high_size], bundle[boot_off:boot_off + boot_size]
    if crc(high) != f[6] or crc(boot) != f[9]:
        raise ValueError('bundle payload CRC mismatch')
    if f[10] in P1_IDS:
        validate_p1_boot(boot)
    validate_images(high, boot)
    return f


def validate_installable_p1_app(low, syms, bundle, fields, start):
    msp, reset = struct.unpack_from('<2I', low, BOOT2)
    resident_msp = struct.unpack_from('<I', bundle, fields[7])[0]
    boot2 = bytes(low[:BOOT2])
    words = boot2_words(boot2)
    if (syms.get('__vectors') != XIP + BOOT2 or syms.get('_reset_handler') != reset or
            msp != resident_msp or not reset & 1 or not XIP <= (reset & ~1) < start):
        raise ValueError('INSTALLABLE requires the application SDK vectors at 0x10000100 and matching MSP')
    if (boot2_crc(boot2) != struct.unpack_from('<I', boot2, BOOT2 - 4)[0] or
            XIP + BOOT2 not in words or any(XIP + 0x200 <= w < END for w in words)):
        raise ValueError('application must have its own SDK BOOT2 vectoring to 0x10000100')
    if boot2 == bundle[fields[7] + 8:fields[7] + 8 + BOOT2]:
        raise ValueError('application BOOT2 equals the resident BOOT2')


def validate_installable_app(sections, syms, bundle, fields, start, stop):
    # Reconstruct the actual first sector as flashed, including erased gaps.
    low = bytearray(b'\xff' * SECTOR)
    for _, _, addr, payload in sections:
        if XIP <= addr < XIP + SECTOR:
            n = min(len(payload), XIP + SECTOR - addr)
            low[addr-XIP:addr-XIP+n] = payload[:n]
    if fields[10] in P1_IDS:
        validate_installable_p1_app(low, syms, bundle, fields, start)
        return
    msp, reset = struct.unpack_from('<2I', low)
    resident_msp = struct.unpack_from('<I', bundle, fields[7])[0]
    if (syms.get('__vectors') != XIP or syms.get('_reset_handler') != reset or
            msp != resident_msp or not reset & 1 or not XIP <= (reset & ~1) < start):
        raise ValueError('INSTALLABLE requires the application SDK low vector boot and matching MSP')
    # Same deliberately narrow SDK IMAGE_DEF contract as resident_activate.h.
    at = next((i for i in range(8, 512, 4)
               if struct.unpack_from('<I', low, i)[0] == 0xffffded3), None)
    if at is None or syms.get('embedded_block') != XIP+at:
        raise ValueError('missing standard SDK application IMAGE_DEF')
    if struct.unpack_from('<I', low, at+4)[0] != 0x10210142:
        raise ValueError('not a standard RP2350 ARM secure IMAGE_DEF')
    p, items = at+8, 1
    if struct.unpack_from('<I', low, p)[0] == 0x00000248:
        p, items = p+8, items+2
    if p > SECTOR-12:
        raise ValueError('truncated application IMAGE_DEF')
    last, delta, marker = struct.unpack_from('<3I', low, p)
    end = XIP + at + delta
    if (last != (items << 8 | 0xff) or marker != 0xab123579 or delta % 4 or
            not stop <= end <= syms.get('__flash_binary_end', 0)-20 or
            syms.get('embedded_end_block') != end):
        raise ValueError('application IMAGE_DEF has unsupported items or end block')
    tail = next((payload[end-addr:end-addr+20] for _, _, addr, payload in sections
                 if addr <= end and end+20 <= addr+len(payload)), b'')
    if tail != struct.pack('<5I', 0xffffded3, 0x000001fe, 0x000001ff,
                            (XIP+at-end) & 0xffffffff, 0xab123579):
        raise ValueError('application must have an unsigned SDK end block')


def verify(app_data, bundle):
    fields = parse_bundle(bundle)
    elf = Elf(app_data)
    sections = list(elf.allocated())
    matches = [(v, a, p) for name, v, a, p in sections if name == '.ch_resident_bundle']
    if len(matches) != 1:
        raise ValueError('application must include ch_resident_bundle.ld')
    vma, start, data = matches[0]
    stop = start + len(data)
    syms = elf.symbols()
    if (vma != start or start % SECTOR or data != bundle or
            syms.get('__ch_resident_bundle_start__') != start or
            syms.get('__ch_resident_bundle_end__') != stop):
        raise ValueError('bundle section or linker bounds mismatch')
    limit = XIP + fields[13] * 1024 - (END - ZERO)
    if start < XIP + SECTOR or stop > limit:
        raise ValueError('bundle overlaps boot or physically reserved high flash')
    for name, _, lma, payload in sections:
        if name == '.ch_resident_bundle':
            continue
        end = lma + len(payload)
        if lma < XIP or end > limit:
            raise ValueError(f'{name}: application load outside allowed low flash')
        if end > start and not (name == '.flash_end' and lma >= stop):
            raise ValueError(f'{name}: permanent data must precede the reclaimable bundle')
    if fields[14] == INSTALLABLE:
        validate_installable_app(sections, syms, bundle, fields, start, stop)
    return start, stop


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='command', required=True)
    p = sub.add_parser('pack')
    p.add_argument('--elf', type=Path, required=True)
    p.add_argument('--bundle', type=Path, required=True)
    p.add_argument('--assembly', type=Path, required=True)
    p.add_argument('--profile', choices=PROFILES, required=True)
    p.add_argument('--video', choices=VIDEOS, required=True)
    p.add_argument('--hid', choices=(0, 1), type=int, required=True)
    p.add_argument('--flash-kib', type=int, required=True)
    p.add_argument('--installable', action='store_true')
    v = sub.add_parser('verify')
    v.add_argument('--elf', type=Path, required=True)
    v.add_argument('--bundle', type=Path, required=True)
    args = parser.parse_args()
    try:
        if args.command == 'pack':
            blob = pack(args.elf.read_bytes(), args.profile, args.video, args.hid, args.flash_kib, args.installable)
            path = args.bundle.resolve().as_posix()
            if any(c in path for c in '\n\r"'):
                raise ValueError('unsupported output path')
            args.bundle.write_bytes(blob)
            args.assembly.write_text('.section .ch_resident_bundle,"a",%progbits\n'
                                     '.balign 4096\n.incbin "' + path + '"\n'
                                     '.section .note.GNU-stack,"",%progbits\n', encoding='ascii')
            print(f'Resident bundle: {len(blob)} bytes')
        else:
            start, stop = verify(args.elf.read_bytes(), args.bundle.read_bytes())
            print(f'Resident bundle in low flash: 0x{start:08x}..0x{stop:08x} ({stop-start} bytes)')
    except (ValueError, OSError, struct.error) as exc:
        parser.exit(1, f'resident_bundle: {exc}\n')


if __name__ == '__main__':
    main()
