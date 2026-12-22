"""Cut the first and last 16 MB of one file inside a .nup (or of a normal file), for a bug report.

  py -3 sample_cut.py "X:\\path\\Game.nup" base/romfs/data.zip
  py -3 sample_cut.py "X:\\path\\some_file.bin"

Writes <name>_head.bin and <name>_tail.bin in the current folder and prints the file's full size.

A whole file from inside a VZIP archive (Star Fox data.zip), unpacked - the path as the scan shows it:

  py -3 sample_cut.py "X:\\path\\Game.nup" base/romfs/data.zip/ea4cf589d4f023cd

writes ea4cf589d4f023cd.bin. Nothing is changed in the .nup. Put this next to ns2dig.py (it uses ns2dig's readers).
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ns2dig

MB16 = 16 << 20


class _Slice:                       # bytes [off, off+size) of a file, read as a stream
    def __init__(self, path, off, size): self.f = open(path, "rb"); self.f.seek(off); self.left = size
    def read(self, n=-1):
        n = self.left if n is None or n < 0 or n > self.left else n
        d = self.f.read(n); self.left -= len(d); return d


def cut_plain(path):
    n = os.path.getsize(path)
    with open(path, "rb") as f:
        head = f.read(MB16)
        f.seek(max(0, n - MB16)); tail = f.read()
    return n, head, tail


def cut_nup(nup, inner):
    arc = ns2dig.NupArchive(nup)
    k = inner.replace("\\", "/").strip("/").lower()
    if k not in arc.files:
        sys.exit("Not in the NUP: %s\n(paths look like base/romfs/data.zip)" % inner)
    rel, size, off, esz, codec = arc.files[k]
    with open(nup, "rb") as f:
        if codec == 0:                                   # stored: read the two ends directly
            f.seek(off); head = f.read(min(MB16, size))
            f.seek(off + max(0, size - MB16)); tail = f.read(min(MB16, size))
            return size, head, tail
        # zstd: decompress as a stream (no temporary file); the tail needs a full pass
        import zstandard
        r = zstandard.ZstdDecompressor().stream_reader(_Slice(nup, off, esz))
        head, tail, done = b"", b"", 0
        print("Decompressing %.1f GB to reach the end (this takes a while)..." % (size / 2 ** 30))
        while True:
            c = r.read(4 << 20)
            if not c: break
            if len(head) < MB16: head += c[:MB16 - len(head)]
            tail = (tail + c)[-MB16:]
            done += len(c)
            if done % (1 << 30) < len(c): print("  %d GB" % (done >> 30))
        return size, head, tail


class _SeekSlice(_Slice):           # seekable: for reading an archive inside the .nup
    def __init__(self, path, off, size): self.f = open(path, "rb"); self.off = off; self.size = size; self.pos = 0
    def read(self, n=-1):
        n = self.size - self.pos if n is None or n < 0 or self.pos + n > self.size else n
        self.f.seek(self.off + self.pos); d = self.f.read(n); self.pos += len(d); return d
    def seek(self, p, w=0): self.pos = p if w == 0 else self.pos + p if w == 1 else self.size + p; return self.pos
    def tell(self): return self.pos


def vzip_member(nup, inner):
    """inner = base/romfs/data.zip/<name>: the member, unpacked"""
    arch, _, name = inner.replace("\\", "/").rstrip("/").rpartition("/")
    if nup: arch = arch.strip("/")
    if nup:
        arc = ns2dig.NupArchive(nup); k = arch.lower()
        if k not in arc.files: sys.exit("Not in the NUP: %s" % arch)
        rel, size, off, esz, codec = arc.files[k]
        if codec != 0: sys.exit("%s is compressed inside the NUP - not supported here" % arch)
        f = _SeekSlice(nup, off, size)
    else:
        size = os.path.getsize(arch); f = open(arch, "rb")
    ents = ns2dig.read_vzip_index(f)
    e = [x for x in ents if x["name"].lower() == name.lower() or (name and x["name"] and all(c in "0123456789abcdefABCDEF" for c in name + x["name"]) and int(x["name"], 16) == int(name, 16))]   # (.388) hex names have no leading zeros
    if not e: sys.exit("%s isn't in %s" % (name, arch))
    e = e[0]
    phys, note = ns2dig.vzip_layout(f, size, ents)
    f.seek(phys(e["offset"])); d = f.read(e["stored"])
    data = ns2dig.vzip_lz4(d, e["size"]) if e["lz4"] else d[:e["size"]]
    out = name + ".bin"
    open(out, "wb").write(data)
    print("Wrote %s (%d bytes) in %s" % (out, len(data), os.getcwd()))


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    inner = sys.argv[-1].replace("\\", "/")
    if ".zip/" in inner.lower():
        vzip_member(sys.argv[1] if len(sys.argv) == 3 else None, inner); sys.exit(0)
    if len(sys.argv) == 3:
        size, head, tail = cut_nup(sys.argv[1], sys.argv[2]); name = sys.argv[2]
    else:
        size, head, tail = cut_plain(sys.argv[1]); name = sys.argv[1]
    base = os.path.basename(name.replace("\\", "/")).replace(".", "_")
    open(base + "_head.bin", "wb").write(head)
    open(base + "_tail.bin", "wb").write(tail)
    print("Size: %d bytes" % size)
    print("Wrote %s_head.bin and %s_tail.bin (%d + %d bytes) in %s" % (base, base, len(head), len(tail), os.getcwd()))
