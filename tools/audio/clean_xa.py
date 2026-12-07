"""Build the Clean Audio pack for the dt.enhancement.audio mod from YOUR disc.

Decodes every XA speech/music stream on the disc (the 4-bit ADPCM the game
streams), reduces the ADPCM hiss with a spectral noise reducer whose
attenuation is capped (so voices never turn hollow), and writes it back out
sector by sector, still at 37.8 kHz, so the mod can swap it in for exactly the
sector the drive is playing. The mod then resamples it to 44.1 kHz with a
band-limited filter.

  python clean_xa.py "<Track 1>.bin" xa_map.json <out dir>
  python clean_xa.py "<Track 1>.bin" xa_map.json <out dir> --sample 12,190,250

xa_map.json comes from tools/captions/xa_map.py. Output (all derived from the
disc: keep it out of git; the mod reads it from <exe dir>/dt-audio/):
  xa_clean.idx  "DTXA" u32 version, u32 count, then count sorted u32 LBAs
  xa_clean.pcm  count x 4032 int16 mono samples, in the same LBA order
--sample writes before/after 44.1 kHz WAVs of those clips instead (to listen).

Needs numpy, numba and torch (CUDA if present, else CPU).
"""
import json, os, struct, sys, wave
import numpy as np
import torch

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'captions'))
from xa_decode import decode_sector  # noqa: E402  (same ADPCM decoder as the captions tools)

RATE = 37800
SECTOR_FRAMES = 4032
DEV = 'cuda' if torch.cuda.is_available() else 'cpu'

# Noise reducer settings (see denoise()).
N_FFT, HOP = 1024, 256
FLOOR_PCT = 0.10       # per-bin noise floor = this quantile of the clip's power
OVERSUB = 1.6          # subtract a little more than the estimated floor
MAX_ATTEN_DB = 12.0    # never cut a bin by more than this
SMOOTH = 0.7           # decision-directed smoothing of the gain over time


def decode_clip(f, clip):
    co = clip['coding']; stereo = bool(co & 1); eight = bool((co >> 4) & 3)
    n = len(clip['sectors'])
    out = np.zeros(n * SECTOR_FRAMES * 2 + 64, np.int32); hist = np.zeros(4, np.int32); o = 0
    for l in clip['sectors']:
        f.seek(l * 2352 + 24)
        o = decode_sector(np.frombuffer(f.read(2304), np.uint8), stereo, eight, hist, out, o)
    if stereo or (co >> 2) & 3:
        raise SystemExit(f"{clip['name']}: only mono 37.8 kHz XA is handled (Dark Tales uses only that)")
    return out[:o].astype(np.float32)


def denoise(x):
    """Capped spectral subtraction. The ADPCM floor is estimated per clip and
    per frequency bin from its quietest frames, so it follows each stream's
    own noise instead of a fixed profile."""
    if len(x) < N_FFT * 2:
        return x.copy()
    t = torch.from_numpy(x).to(DEV)
    win = torch.hann_window(N_FFT, device=DEV)
    S = torch.stft(t, N_FFT, HOP, window=win, return_complex=True)        # [bins, frames]
    P = S.abs() ** 2
    noise = torch.quantile(P, FLOOR_PCT, dim=1, keepdim=True) + 1e-3
    gmin = 10 ** (-MAX_ATTEN_DB / 20)
    g_raw = torch.clamp(1 - OVERSUB * noise / (P + 1e-9), min=0.0).sqrt()
    g = torch.empty_like(g_raw)
    prev = torch.ones(g_raw.shape[0], device=DEV)
    for i in range(g_raw.shape[1]):             # smooth over time: no musical-noise chirps
        prev = SMOOTH * prev + (1 - SMOOTH) * g_raw[:, i]
        g[:, i] = prev
    g = torch.clamp(g, min=gmin)
    y = torch.istft(S * g, N_FFT, HOP, window=win, length=len(x))
    return y.cpu().numpy()


def resample_44k(x):
    """37.8 kHz -> 44.1 kHz (x7/6), windowed-sinc low-pass at 18 kHz."""
    up = np.zeros(len(x) * 7, np.float64); up[::7] = x
    n = np.arange(-7 * 32, 7 * 32 + 1)
    fc = 18000 / (RATE * 7)
    h = 2 * fc * np.sinc(2 * fc * n) * np.kaiser(len(n), 8.0)
    h *= 7 / h.sum()
    return np.convolve(up, h, mode='same')[::6]


def linear_44k(x):
    """The runtime's stock XA path (linear interpolation), for the 'before' sample."""
    t = np.arange(len(x) * 7 // 6) * (6 / 7)
    return np.interp(t, np.arange(len(x)), x)


def write_wav(path, x, rate):
    pcm = np.clip(np.round(x), -32768, 32767).astype(np.int16)
    with wave.open(path, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate); w.writeframes(pcm.tobytes())


def main(binpath, mappath, outdir, sample=None):
    clips = json.load(open(mappath))
    os.makedirs(outdir, exist_ok=True)
    f = open(binpath, 'rb')
    if sample is not None:
        for idx in sample:
            c = clips[idx]; x = decode_clip(f, c)
            write_wav(os.path.join(outdir, f'{idx:03d}_before.wav'), linear_44k(x), 44100)
            write_wav(os.path.join(outdir, f'{idx:03d}_after.wav'), resample_44k(denoise(x)), 44100)
            print(idx, c['name'], 'ch', c['chan'], f'{len(x) / RATE:.1f}s', flush=True)
        return
    lba_pcm = {}
    for idx, c in enumerate(clips):
        x = denoise(decode_clip(f, c))
        y = np.clip(np.round(x), -32768, 32767).astype(np.int16)
        for k, l in enumerate(c['sectors']):
            lba_pcm[l] = y[k * SECTOR_FRAMES:(k + 1) * SECTOR_FRAMES]
        print(idx, c['name'], 'ch', c['chan'], f'{len(x) / RATE:.1f}s', flush=True)
    lbas = sorted(lba_pcm)
    with open(os.path.join(outdir, 'xa_clean.pcm'), 'wb') as p:
        for l in lbas:
            s = lba_pcm[l]
            if len(s) < SECTOR_FRAMES:
                s = np.concatenate([s, np.zeros(SECTOR_FRAMES - len(s), np.int16)])
            p.write(s.astype('<i2').tobytes())
    with open(os.path.join(outdir, 'xa_clean.idx'), 'wb') as i:
        i.write(b'DTXA' + struct.pack('<II', 1, len(lbas)) + struct.pack(f'<{len(lbas)}I', *lbas))
    print('sectors', len(lbas))


if __name__ == '__main__':
    a = sys.argv[1:]
    smp = None
    if '--sample' in a:
        k = a.index('--sample'); smp = [int(v) for v in a[k + 1].split(',')]; del a[k:k + 2]
    main(a[0], a[1], a[2], smp)
