#!/usr/bin/env python3
"""Check the ARM core's public dynamic symbols against Argon's libretro loader."""
import pathlib
import re
import struct
import sys

core = pathlib.Path(sys.argv[1])
data = core.read_bytes()
if data[:6] != b'\x7fELF\x01\x01':
    raise SystemExit('expected a little-endian ELF32 core')
section_offset = struct.unpack_from('<I', data, 32)[0]
section_size, section_count = struct.unpack_from('<HH', data, 46)
sections = [struct.unpack_from('<10I', data, section_offset + i * section_size)
            for i in range(section_count)]
exports = set()
for section in sections:
    if section[1] != 11:  # SHT_DYNSYM
        continue
    strings = sections[section[6]]
    names = data[strings[4]:strings[4] + strings[5]]
    for offset in range(section[4], section[4] + section[5], section[9]):
        name, _, _, info, _, index = struct.unpack_from('<IIIBBH', data, offset)
        if index == 0 or info >> 4 not in (1, 2):  # Undefined or local.
            continue
        end = names.index(0, name)
        exports.add(names[name:end].decode())
loader = pathlib.Path(__file__).resolve().parents[1] / 'src/runner/libretro.zig'
required = set(re.findall(r'"(retro_[a-z_]+)"', loader.read_text()))
missing = required - exports
unexpected = {name for name in exports if not name.startswith('retro_')}
if missing or unexpected:
    raise SystemExit(f'missing: {sorted(missing)}; unexpected exports: {len(unexpected)}')
print(f'{core}: {len(exports)} libretro exports; no internal exports')
