"""Map the XA audio streams on a Dark Tales disc image (your own dump).

Walks the ISO9660 filesystem of Track 1, and for every .XA / .STR file groups
the XA audio sectors by (file number, channel) into clips. A clip ends at a
sector with the EOF submode bit or at a gap of > 64 sectors in that channel.

Output (JSON, keep it under work/: it is derived from the disc):
  [{"name": "D1/D101.XA", "lba0": .., "lba1": .., "file": f, "chan": c,
    "coding": x, "sectors": [lba, ...]}, ...]

  python xa_map.py "<Track 1>.bin" work/captions/xa_map.json
"""
import json, struct, sys

def main(binpath, out):
    f = open(binpath, 'rb')
    def raw(l):
        f.seek(l * 2352); return f.read(2352)
    def sec(l):
        return raw(l)[24:24 + 2048]
    files = []
    def walk(lba, size, path):
        data = b''.join(sec(lba + i) for i in range((size + 2047) // 2048))
        o = 0
        while o < len(data):
            n = data[o]
            if n == 0: o = (o // 2048 + 1) * 2048; continue
            rec = data[o:o + n]; o += n
            el = struct.unpack('<I', rec[2:6])[0]; sz = struct.unpack('<I', rec[10:14])[0]
            name = rec[33:33 + rec[32]]
            if name in (b'\0', b'\1'): continue
            name = name.decode('latin1').split(';')[0]
            if rec[25] & 2: walk(el, sz, path + name + '/')
            elif name.upper().endswith(('.XA', '.STR')): files.append((path + name, el, sz))
    pvd = sec(16); root = pvd[156:190]
    walk(struct.unpack('<I', root[2:6])[0], struct.unpack('<I', root[10:14])[0], '')
    clips = []
    for name, lba0, size in sorted(files, key=lambda x: x[1]):
        n = (size + 2047) // 2048
        open_ = {}
        def close(key):
            c = open_.pop(key)
            clips.append(c)
        for l in range(lba0, lba0 + n):
            s = raw(l)
            fn, ch, sm, co = s[16], s[17], s[18], s[19]
            if not (sm & 0x04): continue          # not audio
            key = (fn, ch)
            c = open_.get(key)
            if c and l - c['sectors'][-1] > 64: close(key); c = None
            if not c:
                c = open_[key] = {"name": name, "file": fn, "chan": ch, "coding": co, "sectors": []}
            c['sectors'].append(l)
            if sm & 0x80: close(key)
        for key in list(open_): close(key)
    for c in clips:
        c['lba0'] = c['sectors'][0]; c['lba1'] = c['sectors'][-1]
    clips.sort(key=lambda c: (c['lba0'], c['chan']))
    json.dump(clips, open(out, 'w'))
    from collections import Counter
    per = Counter(c['name'] for c in clips)
    for k, v in per.items(): print(f"{k:16s} {v:4d} clips")
    print(len(clips), "clips total; codings", Counter(c['coding'] for c in clips))

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
