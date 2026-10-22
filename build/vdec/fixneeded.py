# fixneeded.py - zig cc on Windows records a library linked by file path as DT_NEEDED "<full path>" when the library has
# no SONAME (the prebuilt Allwinner cores). Rewrite such entries in place to the bare file name so the device's loader
# finds them through LD_LIBRARY_PATH / rpath.  usage: python fixneeded.py <elf> [<elf>...]
import struct, sys
for path in sys.argv[1:]:
    d = bytearray(open(path, "rb").read())
    shoff = struct.unpack_from("<I", d, 0x20)[0]; shentsize, shnum = struct.unpack_from("<HH", d, 0x2e)
    secs = [struct.unpack_from("<IIIIIIIIII", d, shoff + i * shentsize) for i in range(shnum)]
    dyn = [s for s in secs if s[1] == 6][0]; strtab = secs[dyn[6]]
    fixed = []
    for off in range(dyn[4], dyn[4] + dyn[5], 8):
        tag, val = struct.unpack_from("<II", d, off)
        if tag != 1: continue
        so = strtab[4] + val; eo = d.index(b"\0", so); name = d[so:eo].decode()
        if "/" in name or "\\" in name:
            base = name.replace("\\", "/").rsplit("/", 1)[1].encode()
            d[so:eo] = base + b"\0" * (eo - so - len(base)); fixed.append((name, base.decode()))
    open(path, "wb").write(d)
    print("%s: %s" % (path, ", ".join("%s -> %s" % f for f in fixed) if fixed else "nothing to fix"))
