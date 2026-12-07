/* Clean Audio mod for Dark Tales (package dt.enhancement.audio, plugin
 * dt.audio). Host audio only: nothing here touches guest RAM, registers or
 * the SPU's guest-visible state, so saves and replays are unaffected.
 *
 * Dark Tales streams all its speech and music as XA-ADPCM (4-bit, 37.8 kHz
 * mono). The stock runtime decodes each sector and steps it up to 44.1 kHz
 * with linear interpolation, which mirrors the spectrum above 18.9 kHz back
 * into the audible band (a harsh, gritty edge). Three switches:
 *
 *   clean_xa  play the matching sector of the cleaned pack built from the
 *             player's disc (tools/audio/clean_xa.py: capped spectral hiss
 *             reduction), found by LBA, instead of the decoded ADPCM.
 *   smooth    band-limited 37.8 -> 44.1 kHz conversion (7/6 polyphase,
 *             Kaiser-windowed sinc, 17.5 kHz cut-off), continuous across
 *             sectors.
 *   crisp_sfx cubic instead of Gaussian voice interpolation (brighter sound
 *             effects, but also more aliasing; off by default).
 *   limiter   unsaturated mix + look-ahead peak limiter (framework).
 *
 * The polyphase filter runs DT_T input samples (0.42 ms) behind the stream:
 * each sector's output ends with the previous sector's tail. Output length
 * stays exactly 4704 frames per sector, so the stream never drifts. */
#include "mod_plugins.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DT_AUDIO_PKG "dt.enhancement.audio"
#define DT_SECTOR_IN 4032          /* 37.8 kHz frames per XA sector */
#define DT_SECTOR_OUT 4704         /* x 7/6 = 44.1 kHz frames */
#define DT_T 16                    /* filter half-length, input samples */
#define DT_TAPS (2 * DT_T)
#define DT_PI 3.14159265358979323846

static int s_clean, s_smooth, s_limiter, s_crisp;
static float s_kernel[7][DT_TAPS];          /* [phase][tap] */
static float s_hist[2][DT_TAPS + DT_SECTOR_IN];
static uint32_t *s_idx;                     /* sorted LBAs in the pack */
static uint32_t s_idx_n;
static SDL_IOStream *s_pcm;                 /* UTF-8 paths on every OS */
static char s_pack_dir[1024];
static uint64_t s_sectors, s_from_pack, s_declined;

static void dt_kernel_init(void) {
    const double fc = 17500.0 / 37800.0;     /* cut-off, cycles per input sample */
    const double beta = 8.0, i0b = 2815.716628466254; /* I0(8) */
    for (int ph = 0; ph < 7; ++ph) {
        double sum = 0.0;
        for (int j = 0; j < DT_TAPS; ++j) {
            /* tap j reads input (i - DT_T + 1 + j); the output sits at i + ph/7,
             * ph = (k * 6) % 7 for output frame k */
            const double d = (double)(j - DT_T + 1) - (double)ph / 7.0;
            const double x = 2.0 * fc * d;
            const double sinc = fabs(x) < 1e-12 ? 1.0 : sin(DT_PI * x) / (DT_PI * x);
            const double r = d / (double)DT_T;
            double w = 0.0;
            if (fabs(r) < 1.0) {
                /* I0 by series */
                const double a = beta * sqrt(1.0 - r * r) / 2.0;
                double term = 1.0, i0 = 1.0;
                for (int k = 1; k < 30; ++k) { term *= (a / k) * (a / k); i0 += term; }
                w = i0 / i0b;
            }
            s_kernel[ph][j] = (float)(2.0 * fc * sinc * w);
            sum += s_kernel[ph][j];
        }
        for (int j = 0; j < DT_TAPS; ++j) s_kernel[ph][j] = (float)(s_kernel[ph][j] / sum);
    }
}

static void dt_pack_close(void) {
    if (s_pcm) SDL_CloseIO(s_pcm);
    s_pcm = NULL;
    free(s_idx);
    s_idx = NULL;
    s_idx_n = 0;
}

static int dt_pack_open(const char *dir) {
    char p[1100];
    snprintf(p, sizeof p, "%s/xa_clean.idx", dir);
    SDL_IOStream *f = SDL_IOFromFile(p, "rb");
    if (!f) return 0;
    uint8_t hdr[12];
    uint32_t n = 0;
    if (SDL_ReadIO(f, hdr, 12) == 12 && memcmp(hdr, "DTXA", 4) == 0 &&
        (hdr[4] | hdr[5] << 8 | hdr[6] << 16 | (uint32_t)hdr[7] << 24) == 1u)
        n = hdr[8] | hdr[9] << 8 | hdr[10] << 16 | (uint32_t)hdr[11] << 24;
    if (n == 0 || n > 4000000u) { SDL_CloseIO(f); return 0; }
    s_idx = (uint32_t *)malloc(n * sizeof *s_idx);
    if (!s_idx || SDL_ReadIO(f, s_idx, n * sizeof *s_idx) != n * sizeof *s_idx) {
        SDL_CloseIO(f); dt_pack_close(); return 0;
    }
    SDL_CloseIO(f);   /* little-endian host (Windows/Linux x64) */
    snprintf(p, sizeof p, "%s/xa_clean.pcm", dir);
    s_pcm = SDL_IOFromFile(p, "rb");
    if (!s_pcm) { dt_pack_close(); return 0; }
    if (SDL_GetIOSize(s_pcm) < (Sint64)((uint64_t)n * DT_SECTOR_IN * 2u)) { dt_pack_close(); return 0; }
    s_idx_n = n;
    snprintf(s_pack_dir, sizeof s_pack_dir, "%s", dir);
    return 1;
}

/* Cleaned 37.8 kHz samples for one sector, or 0 when the pack lacks it. */
static int dt_pack_sector(uint32_t lba, int16_t *out) {
    if (!s_pcm || !s_idx_n) return 0;
    uint32_t lo = 0, hi = s_idx_n;
    while (lo < hi) {
        const uint32_t mid = (lo + hi) / 2;
        if (s_idx[mid] < lba) lo = mid + 1; else hi = mid;
    }
    if (lo >= s_idx_n || s_idx[lo] != lba) return 0;
    if (SDL_SeekIO(s_pcm, (Sint64)((uint64_t)lo * DT_SECTOR_IN * 2u), SDL_IO_SEEK_SET) < 0) return 0;
    return SDL_ReadIO(s_pcm, out, DT_SECTOR_IN * 2u) == DT_SECTOR_IN * 2u;
}

static inline int16_t dt_clamp(float v) {
    if (v > 32767.0f) return 32767;
    if (v < -32768.0f) return -32768;
    return (int16_t)lrintf(v);
}

/* Stock-equivalent linear step (used when 'smooth' is off but the pack is on). */
static void dt_linear(const float *in, int16_t *out, int ch, int chans) {
    for (int k = 0; k < DT_SECTOR_OUT; ++k) {
        const int i = (k * 6) / 7, ph = (k * 6) % 7;
        const float a = in[i], b = in[i + 1 < DT_SECTOR_IN ? i + 1 : i];
        out[k * 2 + ch] = dt_clamp(a + (b - a) * (float)ph / 7.0f);
        if (chans == 1) out[k * 2 + 1] = out[k * 2];
    }
}

static int dt_xa_hook(uint32_t lba, uint8_t file, uint8_t channel, uint8_t coding,
                      int fresh, const int16_t *native, int native_frames,
                      int16_t *out, int max_frames) {
    (void)file; (void)channel;
    /* Only 4-bit 37.8 kHz sectors (all Dark Tales uses). */
    if (((coding >> 2) & 3) != 0 || ((coding >> 4) & 3) != 0 ||
        native_frames != DT_SECTOR_IN || max_frames < DT_SECTOR_OUT) {
        s_declined++;
        return -1;
    }
    const int stereo = coding & 1;
    const int chans = stereo ? 2 : 1;
    int16_t clean[DT_SECTOR_IN];
    const int have_clean = !stereo && s_clean && dt_pack_sector(lba, clean);
    if (!have_clean && !s_smooth) { s_declined++; return -1; }
    if (fresh) memset(s_hist, 0, sizeof s_hist);
    s_sectors++;
    if (have_clean) s_from_pack++;

    for (int ch = 0; ch < chans; ++ch) {
        float *h = s_hist[ch];
        memmove(h, h + DT_SECTOR_IN, DT_TAPS * sizeof *h);     /* keep the tail */
        float *cur = h + DT_TAPS;
        for (int i = 0; i < DT_SECTOR_IN; ++i)
            cur[i] = have_clean ? (float)clean[i] : (float)native[i * 2 + ch];
        if (!s_smooth) { dt_linear(cur, out, ch, chans); continue; }
        /* Output k sits at input DT_T + k*6/7 of h (DT_T behind the stream). */
        for (int k = 0; k < DT_SECTOR_OUT; ++k) {
            const int ph = (k * 6) % 7;
            const float *x = h + DT_T + (k * 6) / 7 - DT_T + 1;
            const float *c = s_kernel[ph];
            float acc = 0.0f;
            for (int j = 0; j < DT_TAPS; ++j) acc += x[j] * c[j];
            out[k * 2 + ch] = dt_clamp(acc);
            if (chans == 1) out[k * 2 + 1] = out[k * 2];
        }
    }
    return DT_SECTOR_OUT;
}

static int dt_opt(const char *id, int dflt) {
    char v[16];
    if (!psx_mod_option_value(DT_AUDIO_PKG, "audio", id, v, sizeof v)) return dflt;
    return strcmp(v, "true") == 0;
}

static void dt_audio_activate(void) {
    char dir[1024];
    dt_pack_close();
    s_clean = dt_opt("clean_xa", 1);
    s_smooth = dt_opt("smooth", 1);
    s_limiter = dt_opt("limiter", 1);
    s_crisp = dt_opt("crisp_sfx", 0);
    s_sectors = s_from_pack = s_declined = 0;
    memset(s_hist, 0, sizeof s_hist);
    s_pack_dir[0] = 0;
    if (s_clean) {
        /* A folder picked on the Mods page wins; else <game folder>/dt-audio,
         * where tools/audio/clean_xa.py writes it (a rebuild re-stages the
         * package folder, so the pack does not live there). */
        if (!(psx_mod_current_resource_path("pack", dir, sizeof dir) && dt_pack_open(dir))) {
            const char *base = SDL_GetBasePath();
            if (base) {
                snprintf(dir, sizeof dir, "%sdt-audio", base);
                (void)dt_pack_open(dir);
            }
        }
    }
    psx_mod_set_audio_output_enhance(s_limiter, s_crisp);
    psx_mod_set_xa_pcm_hook((s_clean && s_pcm) || s_smooth ? dt_xa_hook : NULL);
}

/* Debug server: {"cmd":"mod_cmd","name":"dt_audio"} -> plugin state. */
static int dt_audio_cmd(const char *args, char *reply, int cap) {
    (void)args;
    snprintf(reply, (size_t)cap,
             "{\"clean_xa\":%d,\"smooth\":%d,\"limiter\":%d,\"crisp_sfx\":%d,\"pack_sectors\":%u,"
             "\"sectors\":%llu,\"from_pack\":%llu,\"declined\":%llu,\"pack_dir\":\"%s\"}",
             s_clean, s_smooth, s_limiter, s_crisp, s_idx_n,
             (unsigned long long)s_sectors, (unsigned long long)s_from_pack,
             (unsigned long long)s_declined, s_pack_dir);
    return 1;
}

PSX_MOD_CONSTRUCTOR(dt_audio_register) {
    dt_kernel_init();
    (void)psx_mod_register_activation_plugin("dt.audio", dt_audio_activate);
    (void)psx_mod_register_command("dt_audio", dt_audio_cmd);
}
