"""Decode the XA clips listed by xa_map.py to 16 kHz mono WAVs for Whisper.

  python xa_decode.py "<Track 1>.bin" work/captions/xa_map.json work/captions/wav

Writes <outdir>/<idx>.wav (index into the map). Everything written is derived
from the disc: keep it under work/ (gitignored).
"""
import json, os, sys, wave
import numpy as np
from numba import njit

K0 = np.array([0, 60, 115, 98, 122], np.int32)
K1 = np.array([0, 0, -52, -55, -60], np.int32)

@njit(cache=True)
def decode_sector(data, stereo, eight, hist, out, o):
    # data: 2304 bytes (18 groups x 128). hist: [l1,l2,r1,r2]. returns new o
    for g in range(18):
        grp = data[g * 128:(g + 1) * 128]
        nunits = 4 if eight else 8
        for u in range(nunits):
            p = grp[4 + u]
            shift = p & 0xF; flt = (p >> 4) & 3
            if shift > 12: shift = 9
            ch = (u & 1) if stereo else 0
            h1 = hist[ch * 2]; h2 = hist[ch * 2 + 1]
            for i in range(28):
                if eight:
                    s = np.int32(grp[16 + i * 4 + u])
                    if s >= 128: s -= 256
                    s = s << 8
                else:
                    b = grp[16 + i * 4 + (u >> 1)]
                    nib = (b >> 4) if (u & 1) else (b & 0xF)
                    s = np.int32(nib)
                    if s >= 8: s -= 16
                    s = s << 12
                s = (s >> shift) + ((h1 * K0[flt] + h2 * K1[flt] + 32) >> 6)
                if s > 32767: s = 32767
                if s < -32768: s = -32768
                h2 = h1; h1 = s
                if stereo:
                    out[o + (i * 2 + ch)] = s   # interleave L/R per unit pair
                else:
                    out[o + i] = s
            hist[ch * 2] = h1; hist[ch * 2 + 1] = h2
            if stereo:
                if ch == 1: o += 56
            else:
                o += 28
    return o

def resample16k(x, rate):
    # windowed-sinc low-pass at 7.6 kHz, then linear interpolation to 16 kHz
    fc = 7600 / rate; n = np.arange(-64, 65)
    h = 2 * fc * np.sinc(2 * fc * n) * np.hamming(len(n))
    y = np.convolve(x, h / h.sum(), mode='same')
    t = np.arange(0, len(y) * 16000 // rate) * (rate / 16000)
    return np.interp(t, np.arange(len(y)), y)

def main(binpath, mappath, outdir):
    clips = json.load(open(mappath))
    os.makedirs(outdir, exist_ok=True)
    f = open(binpath, 'rb')
    for idx, c in enumerate(clips):
        dst = os.path.join(outdir, f"{idx:03d}.wav")
        if os.path.exists(dst): continue
        co = c['coding']; stereo = bool(co & 1); rate = 18900 if (co >> 2) & 3 else 37800
        eight = bool((co >> 4) & 3)
        n = len(c['sectors'])
        out = np.zeros(n * 4032 + 64, np.int32); hist = np.zeros(4, np.int32); o = 0
        for l in c['sectors']:
            f.seek(l * 2352 + 24)
            o = decode_sector(np.frombuffer(f.read(2304), np.uint8), stereo, eight, hist, out, o)
        pcm = out[:o].astype(np.float32)
        if stereo: pcm = pcm.reshape(-1, 2).mean(axis=1)
        pcm = resample16k(pcm, rate)
        pcm = np.clip(pcm, -32768, 32767).astype(np.int16)
        with wave.open(dst, 'wb') as w:
            w.setnchannels(1); w.setsampwidth(2); w.setframerate(16000); w.writeframes(pcm.tobytes())
        print(idx, c['name'], 'ch', c['chan'], f"{len(pcm)/16000:.1f}s rms {np.sqrt(np.mean(pcm.astype(float)**2)):.0f}", flush=True)

if __name__ == '__main__':
    main(*sys.argv[1:4])
