import pathlib, struct, sys
d=pathlib.Path(sys.argv[1])
src=bytearray((d/'synthetic.asvs').read_bytes())
nv=struct.unpack_from('<I',src,12)[0]
# Move all vertices right, without changing texture layers or material IDs.
for i in range(nv):
    off=32+i*48
    x=struct.unpack_from('<f',src,off)[0]
    struct.pack_into('<f',src,off,x+.18)
(d/'moved.asvs').write_bytes(src)
(d/'sequence.txt').write_text('synthetic.asvk synthetic.asvs\nsynthetic.asvk synthetic.asvs\nsynthetic.asvk moved.asvs\nsynthetic.asvk moved.asvs\n')
(d/'moved-only.txt').write_text('synthetic.asvk moved.asvs\n')
