#!/usr/bin/env python3
"""Sanity-check an app image for the RYC-GC4D3 vendor bootloader before it goes to SD or SWD.
The bootloader only checks (reset & 0xFF000000) == 0x08000000 and (sp & 0x2FFE0000) == 0x20000000; we check more."""
import struct, sys
path, off = sys.argv[1], int(sys.argv[2], 0)
d = open(path, 'rb').read()
base = 0x08000000 + off
sp, reset = struct.unpack_from('<II', d, 0)
end = base + len(d)
errs = []
if sp & 0x2FFE0000 != 0x20000000: errs.append(f'initial SP 0x{sp:08x} rejected by bootloader')
if not (base < (reset & ~1) < end): errs.append(f'reset 0x{reset:08x} outside image 0x{base:08x}-0x{end:08x}')
if not reset & 1: errs.append('reset vector is not Thumb')
if off % 0x200: errs.append('offset not VTOR-aligned (0x200)')
if end > 0x0803F000: errs.append(f'image end 0x{end:08x} overlaps grblHAL settings page 0x0803F000')
if end > 0x08032000: print(f'note: image end 0x{end:08x} overwrites the stock settings page 0x08032000 (harmless for grblHAL)')
print(f'{path}: {len(d)} B, 0x{base:08x}-0x{end:08x}, SP 0x{sp:08x}, reset 0x{reset:08x}' + ('' if not errs else '  ERRORS: ' + '; '.join(errs)))
sys.exit(1 if errs else 0)
