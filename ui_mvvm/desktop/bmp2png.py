import sys, struct, zlib
def bmp2png(src, dst):
    d = open(src,'rb').read()
    off = struct.unpack_from('<I', d, 10)[0]
    w, h = struct.unpack_from('<ii', d, 18)
    bpp  = struct.unpack_from('<H', d, 28)[0]
    assert bpp == 24, bpp
    row_bytes = ((w*3 + 3)//4)*4
    rows = []
    for y in range(h-1, -1, -1):          # BMP 自下而上
        s = off + y*row_bytes
        line = bytearray(b'\x00')          # PNG filter 0
        for x in range(w):
            b_,g_,r_ = d[s+x*3], d[s+x*3+1], d[s+x*3+2]
            line += bytes((r_,g_,b_))
        rows.append(bytes(line))
    raw = b''.join(rows)
    def chunk(t, data):
        c = t + data
        return struct.pack('>I', len(data)) + c + struct.pack('>I', zlib.crc32(c) & 0xffffffff)
    png = (b'\x89PNG\r\n\x1a\n'
           + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
           + chunk(b'IDAT', zlib.compress(raw, 9))
           + chunk(b'IEND', b''))
    open(dst,'wb').write(png)
    print(f"{dst}  {w}x{h}")
for a in sys.argv[1:]:
    bmp2png(a, a[:-4] + '.png')
