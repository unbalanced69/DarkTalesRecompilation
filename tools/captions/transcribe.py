"""Transcribe the decoded clips (Japanese) with Whisper.

  python transcribe.py work/captions/wav work/captions/ja.json [model]

Output: {"<idx>": [{"start": s, "end": s, "text": "..."}...]}. The Japanese
transcript is derived from the game: keep it under work/ (gitignored).
Resumable: clips already in the output are skipped.
"""
import glob, json, os, sys, wave
import numpy as np, torch, whisper

def main(wavdir, out, model_name='turbo'):
    res = json.load(open(out, encoding='utf-8')) if os.path.exists(out) else {}
    model = whisper.load_model(model_name, device='cpu')
    # fp16 weights halve VRAM (shares an 8 GB card with the game). Whisper's
    # LayerNorm runs in fp32 (it casts its input), so its weights stay fp32.
    model.half()
    for m in model.modules():
        if isinstance(m, torch.nn.LayerNorm): m.float()
    model = model.to('cuda')
    for p in sorted(glob.glob(os.path.join(wavdir, '*.wav'))):
        key = os.path.basename(p)[:-4]
        if key in res: continue
        w = wave.open(p)
        a = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(np.float32) / 32768
        r = model.transcribe(a, language='ja', fp16=True, condition_on_previous_text=False,
                             no_speech_threshold=0.5, logprob_threshold=-1.0, temperature=(0.0, 0.2, 0.4))
        res[key] = [{"start": round(s['start'], 2), "end": round(s['end'], 2), "text": s['text'].strip(),
                     "nsp": round(s['no_speech_prob'], 2), "lp": round(s['avg_logprob'], 2)}
                    for s in r['segments'] if s['text'].strip()]
        json.dump(res, open(out, 'w', encoding='utf-8'), ensure_ascii=False, indent=0)
        print(key, len(res[key]), 'segs', flush=True)

if __name__ == '__main__':
    main(*sys.argv[1:])
