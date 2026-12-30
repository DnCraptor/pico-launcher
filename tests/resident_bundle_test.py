#!/usr/bin/env python3
"""End-to-end test with synthetic ARM ELF files (clang + LLD, no Pico SDK)."""
import importlib.util
import os
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('bundle', ROOT / 'tools/resident_bundle.py')
b = importlib.util.module_from_spec(spec)
spec.loader.exec_module(b)

RESIDENT_ASM = '''.syntax unified
.thumb
.section .vectors,"a",%progbits
.word 0x20082000
.word reset
.word 0x12345678
.section .text,"ax",%progbits
.thumb_func
.global reset
reset: bx lr
.section .data,"aw",%progbits
.word 0x11223344
.section .scratch_x,"aw",%progbits
.word 0x55667788
.section .scratch_y,"aw",%progbits
.word 0x99aabbcc
.section .bss,"aw",%nobits
.space 128
.section .erase,"a",%progbits
.space 4096
'''
RESIDENT_LD = '''ENTRY(reset)
MEMORY {
 BOOT(rx) : ORIGIN = 0x10000000, LENGTH = 4K
 ZERO(rx) : ORIGIN = 0x10fbf000, LENGTH = 4K
 HIGH(rx) : ORIGIN = 0x10fc0000, LENGTH = 256K
 RAM(rwx) : ORIGIN = 0x20000000, LENGTH = 512K
 SX(rwx) : ORIGIN = 0x20080000, LENGTH = 4K
 SY(rwx) : ORIGIN = 0x20081000, LENGTH = 4K
}
SECTIONS {
 .xip_hdr : { *(.vectors) } > BOOT
 .erase : { *(.erase) } > ZERO
 .resident_abi : { LONG(0x524c4843) LONG(0x32494241) LONG(2) LONG(24) LONG(ADDR(.text)) LONG(ADDR(.text)+SIZEOF(.text)) } > HIGH
 .resident_runtime : { LONG(0x54524843) LONG(1) LONG(108) LONG(1) LONG(ORIGIN(HIGH)) LONG(__flash_binary_end) . += 84; } > HIGH
 .text : { *(.text*) . = ALIGN(4); } > HIGH
 .data : { *(.data) } > RAM AT> HIGH
 .bss (NOLOAD) : { *(.bss) } > RAM
 .scratch_x : { *(.scratch_x) } > SX AT> HIGH
 .scratch_y : { *(.scratch_y) } > SY AT> HIGH
 .flash_end : { LONG(0x01020304) __flash_binary_end = .; } > HIGH
}
'''
APP_ASM = '''.syntax unified
.thumb
.section .text,"ax",%progbits
.thumb_func
.global start
start: bx lr
.section .data,"aw",%progbits
.word 0x5678
'''
APP_LD = '''ENTRY(start)
MEMORY {
 FLASH(rx) : ORIGIN = 0x10000000, LENGTH = 3836K
 RAM(rwx) : ORIGIN = 0x20000000, LENGTH = 512K
}
SECTIONS {
 .text : { *(.text*) . = ALIGN(4); } > FLASH
 .data : { *(.data) } > RAM AT> FLASH
 INCLUDE ch_resident_bundle.ld
 .flash_end : { LONG(0x4321) } > FLASH
}
'''

# The CMake path embeds INSTALLABLE residents only: the early reset, the high
# vector tables and the application's SDK boot metadata have to be present.
INSTALLABLE_RESIDENT_ASM = RESIDENT_ASM.replace('reset: bx lr\n', '''.global ch_resident_reset_stub, ch_resident_installable
.thumb_func
ch_resident_reset_stub:
.thumb_func
ch_resident_installable:
.thumb_func
reset: bx lr
.balign 512
.global __vectors
__vectors:
.word 0x20082000
.word reset
.balign 512
.global ch_resident_irq_vectors
ch_resident_irq_vectors:
.word 0x20082000
.word reset
.global __StackTop
.set __StackTop, 0x20082000
''')
INSTALLABLE_APP_ASM = '''.syntax unified
.thumb
.section .text,"ax",%progbits
.global __vectors
__vectors:
.word 0x20082000
.word _reset_handler
.global embedded_block
embedded_block:
.word 0xffffded3, 0x10210142, 0x000001ff
.word embedded_end_block - embedded_block
.word 0xab123579
.global start, _reset_handler
.thumb_func
_reset_handler:
.thumb_func
start: bx lr
.section .data,"aw",%progbits
.word 0x5678
.section .end_block,"a",%progbits
.global embedded_end_block
embedded_end_block:
.word 0xffffded3, 0x000001fe, 0x000001ff
.word embedded_block - embedded_end_block
.word 0xab123579
'''
INSTALLABLE_APP_LD = APP_LD.replace('LONG(0x4321)', 'KEEP(*(.end_block)) __flash_binary_end = .;')


def run(*args, cwd=None, ok=True):
    p = subprocess.run(args, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    assert (p.returncode == 0) == ok, p.stdout
    return p.stdout


def rejected(fn):
    try:
        fn()
    except ValueError:
        return
    raise AssertionError('invalid image accepted')


def main():
    clang = shutil.which('clang')
    lld = shutil.which('ld.lld')
    if not clang or not lld:
        raise SystemExit('test needs clang and ld.lld')
    with tempfile.TemporaryDirectory() as d:
        p = Path(d)
        for name, contents in [('resident.S', RESIDENT_ASM), ('resident.ld', RESIDENT_LD),
                               ('app.S', APP_ASM), ('app.ld', APP_LD)]:
            (p / name).write_text(contents)
        for name in ('resident', 'app'):
            run(clang, '--target=arm-none-eabi', '-mcpu=cortex-m33', '-mthumb', '-c', name+'.S', '-o', name+'.o', cwd=p)
        run(lld, '-T', 'resident.ld', 'resident.o', '-o', 'resident.elf', cwd=p)
        elf = (p/'resident.elf').read_bytes()
        high, boot, _ = b.extract(elf)
        for word in (0x11223344, 0x55667788, 0x99aabbcc, 0x01020304):
            assert struct.pack('<I', word) in high
        assert len(high) < 4096 and len(boot) == 12
        blob = b.pack(elf, 'm2p2', 'HDMI', 1, 4096)
        assert len(blob) == 4096 and b.parse_bundle(blob)[10:14] == (2,1,1,4096)
        for i in (0, 12, 60, 64, b.HEADER.unpack_from(blob)[7]):
            damaged = bytearray(blob); damaged[i] ^= 1
            rejected(lambda: b.parse_bundle(damaged))
        for n in (0, 32, len(blob)-1):
            rejected(lambda: b.parse_bundle(blob[:n]))
        rejected(lambda: b.pack(elf, 'PCp2', 'VGA', 1, 4096))
        rejected(lambda: b.pack(elf, 'PC3p2', 'VGA', 1, 4096))
        assert b.parse_bundle(b.pack(elf, 'PC3p2', 'HDMI', 1, 4096))[10:12] == (8, 1)
        rejected(lambda: b.pack(elf, 'm2p2', 'HDMI', 1, 3072))
        rejected(lambda: b.extract(elf[:60]))
        # CLI + actual application ELF: includes .data LMA before bundle.
        run('python3', str(ROOT/'tools/resident_bundle.py'), 'pack', '--elf', 'resident.elf', '--bundle', 'resident.bundle', '--assembly', 'bundle.S', '--profile', 'm2p2', '--video', 'HDMI', '--hid', '1', '--flash-kib', '4096', cwd=p)
        assert (p/'resident.bundle').read_bytes() == blob
        run(clang, '--target=arm-none-eabi', '-mcpu=cortex-m33', '-mthumb', '-c', 'bundle.S', '-o', 'bundle.o', cwd=p)
        run(lld, '-L', str(ROOT/'cmake'), '-T', 'app.ld', 'app.o', 'bundle.o', '-o', 'app.elf', cwd=p)
        start, stop = b.verify((p/'app.elf').read_bytes(), blob)
        assert (start, stop) == (0x10001000, 0x10002000)
        # An orphan bundle without the explicit linker contract must fail.
        (p/'bad.ld').write_text(APP_LD.replace(' INCLUDE ch_resident_bundle.ld', ''))
        run(lld, '-T', 'bad.ld', 'app.o', 'bundle.o', '-o', 'bad.elf', cwd=p)
        rejected(lambda: b.verify((p/'bad.elf').read_bytes(), blob))
        # Permanent load image following the bundle is rejected.
        (p/'bad.ld').write_text(APP_LD.replace(' .data : { *(.data) } > RAM AT> FLASH\n INCLUDE ch_resident_bundle.ld', ' INCLUDE ch_resident_bundle.ld\n .data : { *(.data) } > RAM AT> FLASH'))
        run(lld, '-L', str(ROOT/'cmake'), '-T', 'bad.ld', 'app.o', 'bundle.o', '-o', 'bad.elf', cwd=p)
        rejected(lambda: b.verify((p/'bad.elf').read_bytes(), blob))
        # Check actual C wire parser against Python-generated bytes.
        cc = os.environ.get('CC', 'cc')
        run(cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT/'src'), str(ROOT/'tests/resident_bundle_test.c'), '-o', 'test', cwd=p)
        run(str(p/'test'), 'resident.bundle', cwd=p)
        # Actual CMake dependency graph, including a rebuild of the resident.
        # The mocked target metadata is the only SDK stand-in; both ELFs are real.
        cmake = shutil.which('cmake')
        if not cmake:
            raise SystemExit('test needs CMake')
        project = p / 'parent with spaces'
        project.mkdir()
        for name, contents in [('resident.S', INSTALLABLE_RESIDENT_ASM), ('resident.ld', RESIDENT_LD),
                               ('app.S', INSTALLABLE_APP_ASM), ('app.ld', INSTALLABLE_APP_LD)]:
            (project/name).write_text(contents)
        (project/'CMakeLists.txt').write_text(f'''cmake_minimum_required(VERSION 3.22)
project(bundle_test ASM)
include("{(ROOT/'cmake/LauncherTargets.cmake').as_posix()}")
add_executable(resident resident.S)
target_link_options(resident PRIVATE -nostdlib -fuse-ld=lld "LINKER:-T,${{CMAKE_CURRENT_SOURCE_DIR}}/resident.ld")
set_target_properties(resident PROPERTIES CH_LAUNCHER_RESIDENT TRUE CH_LAUNCHER_PROFILE m2p2
    CH_LAUNCHER_VIDEO HDMI CH_LAUNCHER_HID ON CH_LAUNCHER_FLASH_KIB 4096
    CH_LAUNCHER_INSTALLABLE TRUE)
add_executable(app app.S)
target_link_options(app PRIVATE -nostdlib -fuse-ld=lld "LINKER:-T,${{CMAKE_CURRENT_SOURCE_DIR}}/app.ld")
ch_launcher_embed_resident(app resident)
''')
        run(cmake, '-S', str(project), '-B', str(project/'build'), '-G', 'Ninja',
            '-DCMAKE_SYSTEM_NAME=Generic', '-DCMAKE_ASM_COMPILER='+clang,
            '-DCMAKE_ASM_FLAGS=--target=arm-none-eabi -mcpu=cortex-m33 -mthumb')
        run(cmake, '--build', str(project/'build'), '--target', 'app')
        path = project/'build/ch_launcher/app/bundle/resident.bundle'
        blob = path.read_bytes()
        assert b.parse_bundle(blob)[14] == b.INSTALLABLE
        app = project/'build/app'
        assert b.verify(app.read_bytes(), blob) == (start, stop)
        (project/'resident.S').write_text(INSTALLABLE_RESIDENT_ASM.replace('0x11223344','0x11223345'))
        run(cmake, '--build', str(project/'build'), '--target', 'app')
        new_blob = path.read_bytes()
        assert new_blob != blob
        assert b.verify(app.read_bytes(), new_blob) == (start, stop)
    print('resident bundle ELF/CRC/layout tests passed')


if __name__ == '__main__':
    main()
