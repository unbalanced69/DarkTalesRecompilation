"""Print ja.json compactly for translation: <clip>:<seg> [start-end] (flags) text.
  python ja_dump.py work/captions/xa_map.json work/captions/ja.json [first] [last]"""
import json, sys
m = json.load(open(sys.argv[1])); d = json.load(open(sys.argv[2], encoding='utf-8'))
a = int(sys.argv[3]) if len(sys.argv) > 3 else 0; b = int(sys.argv[4]) if len(sys.argv) > 4 else 999
for k in sorted(d):
    if not a <= int(k) <= b: continue
    c = m[int(k)]
    print(f"== {k} {c['name']} ch{c['chan']}")
    for i, s in enumerate(d[k]):
        fl = ('?' if s['lp'] < -0.8 else '') + ('~' if s['nsp'] > 0.5 else '')
        print(f"{k}:{i} [{s['start']:.1f}-{s['end']:.1f}]{fl} {s['text']}")
