#!/usr/bin/env python3
"""Write src/width_table.blood, the Unicode width table: python3 tools/width.py

Each code point has one byte. Bits 0-1 hold the width, and the other bits hold the class for clusters.
Python gives the categories and the East Asian width. Perl gives the emoji properties.
"""
import os, subprocess, sys, unicodedata as u

EMOJI, REGIONAL, MODIFIER = 4, 8, 16
MAX = 0x110000


def perl(prop):
    code = f'no warnings; for (0..0x10ffff) {{ next if $_ >= 0xd800 && $_ < 0xe000; print "$_\\n" if chr($_) =~ /\\p{{{prop}}}/ }}'
    return {int(x) for x in subprocess.run(['perl', '-e', code], capture_output=True, text=True, check=True).stdout.split()}


emoji = perl('Extended_Pictographic') | (perl('Emoji') - set(range(0x80)))
table = bytearray(MAX)
for c in range(MAX):
    ch = chr(c)
    cat = u.category(ch)
    if c < 32 or 0x7F <= c < 0xA0:
        w = 0
    elif c == 0xAD:
        w = 1
    elif cat in ('Mn', 'Me') or 0x1160 <= c <= 0x11FF or 0xD7B0 <= c <= 0xD7FF or (cat == 'Cf' and not 0x600 <= c <= 0x605 and c != 0x6DD and c != 0x70F and c != 0x8E2):
        w = 0
    elif u.east_asian_width(ch) in 'WF' or 0x1F1E6 <= c <= 0x1F1FF:
        w = 2
    elif cat == 'Cn' and (0x20000 <= c <= 0x2FFFD or 0x30000 <= c <= 0x3FFFD):
        w = 2
    else:
        w = 1
    if c in emoji and w: w |= EMOJI
    if 0x1F1E6 <= c <= 0x1F1FF: w = 2 | REGIONAL
    if 0x1F3FB <= c <= 0x1F3FF: w = 2 | EMOJI | MODIFIER
    table[c] = w

blocks, index = [], []
for p in range(0, MAX, 256):
    b = bytes(table[p:p + 256])
    if b not in blocks: blocks.append(b)
    index.append(blocks.index(b))
assert len(blocks) < 256


def rows(data):
    return '\n'.join('    ' + ', '.join(str(x) for x in data[i:i + 32]) + ',' for i in range(0, len(data), 32))


flat = b''.join(blocks)
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src', 'width_table.blood')
with open(out, 'w') as f:
    f.write(f'''/// The Unicode {u.unidata_version} width table. `tools/width.py` writes this file.
namespace kaiju

priv const WIDTH_PAGES: [u8; {len(index)}] = [
{rows(index)}
]

priv const WIDTH_CLASSES: [u8; {len(flat)}] = [
{rows(flat)}
]

/// The width of a code point in bits 0-1, and its class in the other bits.
@inline
pub fn width_class(cp: u32) -> u8 {{
    if cp >= 0x110000 {{ return 1 }}
    let page = WIDTH_PAGES[(cp >> 8).to_u64()].to_u64()
    WIDTH_CLASSES[page * 256 + (cp & 255).to_u64()]
}}
''')
print(len(blocks), 'blocks', file=sys.stderr)
