#!/usr/bin/env python3
"""Report the RP2350 launcher runtime footprint from a linked ELF (no SDK needed)."""
import argparse
import struct
from pathlib import Path

FIELDS = ("magic version size flags flash_start flash_end api_address api_size "
          "ram_start ram_static_end heap_start heap_limit data_start data_end data_load "
          "bss_start bss_end scratch_x_start scratch_x_end scratch_x_load "
          "stack1_bottom stack1_top scratch_y_start scratch_y_end scratch_y_load "
          "stack0_bottom stack0_top").split()


def sections(blob):
    if len(blob) < 52 or blob[:7] != b"\x7fELF\x01\x01\x01":
        raise ValueError("expected ELF32 little-endian")
    if struct.unpack_from("<H", blob, 18)[0] != 40:
        raise ValueError("expected ARM ELF")
    offset = struct.unpack_from("<I", blob, 32)[0]
    entsize, count, names_index = struct.unpack_from("<HHH", blob, 46)
    if entsize != 40 or not count or names_index >= count or offset + count * entsize > len(blob):
        raise ValueError("invalid or unsupported ELF section table")
    entries = [struct.unpack_from("<10I", blob, offset + i * entsize) for i in range(count)]
    names_off, names_size = entries[names_index][4:6]
    if names_off + names_size > len(blob):
        raise ValueError("invalid section names")
    names = blob[names_off:names_off + names_size]
    for entry in entries:
        n, kind, _, address, off, size, *_ = entry
        end = names.find(b"\0", n)
        if end < 0:
            raise ValueError("invalid section name")
        if kind != 8:  # SHT_NOBITS has no file payload
            if off + size > len(blob):
                raise ValueError("section outside ELF")
            yield names[n:end].decode("ascii"), address, blob[off:off + size]


def decode(blob):
    secs = {name: (addr, data) for name, addr, data in sections(blob)}
    addr, data = secs[".resident_runtime"]
    if addr != 0x10FC0018 or len(data) != 108:
        raise ValueError("invalid runtime descriptor address/size")
    p = dict(zip(FIELDS, struct.unpack("<27I", data)))
    if (p["magic"], p["version"], p["size"], p["flags"]) != (0x54524843, 1, 108, 1):
        raise ValueError("unsupported runtime descriptor")
    api_addr, api_data = secs[".resident_service_api"]
    if (api_addr, len(api_data)) != (p["api_address"], p["api_size"]) or api_addr != addr + 108:
        raise ValueError("service table does not match descriptor")
    if len(api_data) != 48 or struct.unpack_from("<4I", api_data) != (0x56534843, 1, 48, 1):
        raise ValueError("unsupported service table")
    if ".resident_video_layout" in secs:
        video_addr, video_data = secs[".resident_video_layout"]
        if video_addr != 0x10FC00B4 or len(video_data) != 48:
            raise ValueError("invalid fallback layout address/size")
        words = struct.unpack("<12I", video_data)
        if words[:4] != (0x44564843, 1, 48, 1):
            raise ValueError("unsupported fallback layout")
        for i, name in enumerate(("data", "bss", "scratch_x", "scratch_y")):
            first, last = words[4+2*i:6+2*i]
            if not p[name+"_start"] <= first <= last <= p[name+"_end"]:
                raise ValueError("fallback range outside " + name)
            p["fallback_"+name+"_start"] = first
            p["fallback_"+name+"_end"] = last
    return p


def report(p):
    def span(label, start, end):
        a, b = p[start], p[end]
        if b < a:
            raise ValueError(f"inverted range: {label}")
        print(f"{label:26} 0x{a:08x}..0x{b:08x}  {b-a:7d} B")
        return b - a

    print("Classic Handhelds resident runtime v1 (local CRT only)")
    span("High flash image", "flash_start", "flash_end")
    total = span("Main SRAM static span", "ram_start", "ram_static_end")
    span("  initialized data/code", "data_start", "data_end")
    span("  BSS/TBSS", "bss_start", "bss_end")
    total += span("Scratch X static", "scratch_x_start", "scratch_x_end")
    total += span("Scratch Y static", "scratch_y_start", "scratch_y_end")
    print(f"Static reserved span total: {total} B (includes fallback video and alignment)")
    if "fallback_data_start" in p:
        fallback = 0
        for name in ("data", "bss", "scratch_x", "scratch_y"):
            fallback += span("  fallback " + name, "fallback_"+name+"_start", "fallback_"+name+"_end")
        print(f"Fallback object subranges: {fallback} B (still in local CRT)")
        print("Not included: lazy framebuffer, driver heap allocations, shared SDK dependencies.")
    span("Standalone core1 stack", "stack1_bottom", "stack1_top")
    span("Standalone core0 stack", "stack0_bottom", "stack0_top")
    span("Standalone heap limits", "heap_start", "heap_limit")
    print("Heap/stack limits are descriptive; do not reserve the entire heap in an emulator.")
    print("Cross-image calls are NOT enabled.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    args = parser.parse_args()
    try:
        report(decode(args.elf.read_bytes()))
    except (OSError, ValueError, KeyError, struct.error) as exc:
        parser.exit(1, f"resident_layout: {exc}\n")
