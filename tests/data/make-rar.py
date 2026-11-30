import struct, zlib, sys
def hdr(htype, flags, body, add=b''):
    size = 7 + len(body)
    raw = struct.pack('<BHH', htype, flags, size) + body
    crc = zlib.crc32(raw) & 0xffff
    return struct.pack('<H', crc) + raw + add
dostime = (46 << 25) | (11 << 21) | (30 << 16) | (12 << 11)
out = b'Rar!\x1a\x07\x00'
out += hdr(0x73, 0, struct.pack('<HI', 0, 0))
def entry(name, data, isdir):
    n = name.encode()
    flags = 0x8000 | (0x00E0 if isdir else 0)
    attr = 0x10 if isdir else 0x20
    body = struct.pack('<IIBIIBBHI', len(data), len(data), 2, zlib.crc32(data) & 0xffffffff, dostime, 20, 0x30, len(n), attr) + n
    return hdr(0x74, flags, body, data)
out += entry('game', b'', True)
out += entry('game\\readme.txt', b'hello from rar\n', False)
out += entry('game\\data\\level1.dat', b'LEVEL-ONE\n', False)
out += hdr(0x7B, 0x4000, b'')
open('test.rar','wb').write(out)
