"""Independent metadata checks for the Stage 17 synthetic 2x BGGR output."""
from pathlib import Path
import struct
import sys

data = Path(sys.argv[1]).read_bytes()
endian = {b'II': '<', b'MM': '>'}[data[:2]]

def read(fmt, offset):
    return struct.unpack_from(endian + fmt, data, offset)

magic, pos = read('HI', 2)
assert magic == 42
tags = {}
for i in range(read('H', pos)[0]):
    entry = pos + 2 + 12 * i
    tag, kind, n, val = read('HHII', entry)
    if tag not in (256,257,258,259,262,33422,50714,50717,50720,50721,50728,50829):
        continue
    fmt = {1:'B',3:'H',4:'I',5:'II',10:'ii'}[kind] * n
    values = read(fmt, entry+8 if struct.calcsize(endian+fmt)<=4 else val)
    if kind in (5,10):
        values = tuple(a/b for a,b in zip(values[::2], values[1::2]))
    tags[tag] = values
    print(tag, values)
expected = {
    256:(4080,), 257:(3056,), 258:(16,), 259:(7,), 262:(32803,),
    33422:(2,1,1,0), 50714:(66,64,62,60), 50717:(4095,),
    50720:(4080,3056), 50721:(1,0,0,0,1,0,0,0,1),
    50728:(1,1,1), 50829:(0,0,3056,4080)
}
if tags != expected:
    raise ValueError("Unexpected fixture metadata")
print("PASS 12 fixture tags")
