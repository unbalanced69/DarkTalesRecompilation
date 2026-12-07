/*
 * Dark Tales English captions.
 *
 * The game's speech is XA-ADPCM streamed from the disc (D1..D3/*.XA,
 * XA/D001.XA, and the movies' audio in STR/*.STR), 16 channels interleaved
 * per file. A caption table (the package's captions.txt, or a file the player
 * picks in the Mods page) maps (XA channel, first..last sector) to English
 * text. Each guest VBlank this plugin asks the runtime which XA sector was
 * last decoded to the SPU and shows the matching line; when no line matches
 * it keeps the last one briefly, and when the speech stops it clears.
 *
 * captions.txt, one line per caption (UTF-8, '#' starts a comment):
 *   <first lba> <last lba> <channel> <text>
 * "\n" in <text> forces a line break. Text is drawn in printable ASCII.
 *
 * The same package's "menu-text" feature loads English replacements for the
 * Japanese text the game draws as textures (dt_menu_text_activate).
 *
 * Backs the "dt.enhancement.captions" package
 * (mods/preloaded/packages/dt.enhancement.captions).
 */
#include "mod_plugins.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DT_CAP_PLUGIN   "dt.captions"
#define DT_CAP_HOLD_VBL 45   /* keep a line ~0.75 s past its last sector */
#define DT_CAP_IDLE_VBL 20   /* speech stopped: no new XA sector for ~1/3 s */

typedef struct {
    uint32_t lba0, lba1;
    uint8_t chan;
    char *text;
} DtCaption;

static DtCaption *s_caps;
static int s_ncaps;
static uint64_t s_last_seq;
static int s_idle;          /* vblanks with no new XA sector */
static int s_hold;          /* vblanks the shown line stays without a match */
static int s_shown = -1;    /* index into s_caps, -1 none */
static int s_activated;     /* activations this process (debug) */

static void dt_caps_free(void) {
    for (int i = 0; i < s_ncaps; i++) free(s_caps[i].text);
    free(s_caps);
    s_caps = NULL;
    s_ncaps = 0;
}

static void dt_show(int idx) {
    if (idx == s_shown) return;
    s_shown = idx;
    psx_mod_set_caption(idx >= 0 ? s_caps[idx].text : NULL);
}

/* Fold UTF-8 punctuation a translator may type into the ASCII the OSD font
 * draws; unescape "\n". */
static void dt_clean(char *t) {
    static const struct { const char *u; const char *a; } map[] = {
        {"\xE2\x80\x98", "'"}, {"\xE2\x80\x99", "'"}, {"\xE2\x80\x9C", "\""},
        {"\xE2\x80\x9D", "\""}, {"\xE2\x80\xA6", "..."}, {"\xE2\x80\x94", "--"},
        {"\xE2\x80\x93", "-"},
    };
    char out[1024];
    size_t o = 0;
    for (const char *p = t; *p && o + 4 < sizeof out;) {
        if (p[0] == '\\' && p[1] == 'n') { out[o++] = '\n'; p += 2; continue; }
        int hit = 0;
        for (size_t m = 0; m < sizeof map / sizeof map[0]; m++) {
            const size_t n = strlen(map[m].u);
            if (strncmp(p, map[m].u, n) == 0) {
                for (const char *a = map[m].a; *a; a++) out[o++] = *a;
                p += n; hit = 1; break;
            }
        }
        if (!hit) out[o++] = *p++;
    }
    out[o] = '\0';
    strcpy(t, out);
}

static int dt_caps_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char line[1100];
    int cap = 0;
    while (fgets(line, sizeof line, f)) {
        char *e = line + strlen(line);
        while (e > line && (e[-1] == '\n' || e[-1] == '\r')) *--e = '\0';
        unsigned long a, b, c;
        int used = 0;
        if (line[0] == '#' || sscanf(line, "%lu %lu %lu %n", &a, &b, &c, &used) != 3 ||
            !line[used] || c > 31 || b < a)
            continue;
        if (s_ncaps == cap) {
            cap = cap ? cap * 2 : 512;
            DtCaption *n = (DtCaption *)realloc(s_caps, (size_t)cap * sizeof *n);
            if (!n) break;
            s_caps = n;
        }
        char *text = (char *)malloc(strlen(line + used) + 1);
        if (!text) break;
        strcpy(text, line + used);
        dt_clean(text);
        s_caps[s_ncaps].lba0 = (uint32_t)a;
        s_caps[s_ncaps].lba1 = (uint32_t)b;
        s_caps[s_ncaps].chan = (uint8_t)c;
        s_caps[s_ncaps].text = text;
        s_ncaps++;
    }
    fclose(f);
    return s_ncaps;
}

static int dt_find(uint32_t lba, uint8_t chan) {
    if (s_shown >= 0 && s_caps[s_shown].chan == chan &&
        lba >= s_caps[s_shown].lba0 && lba <= s_caps[s_shown].lba1)
        return s_shown;
    for (int i = 0; i < s_ncaps; i++)
        if (s_caps[i].chan == chan && lba >= s_caps[i].lba0 && lba <= s_caps[i].lba1)
            return i;
    return -1;
}

static void dt_captions_vblank(void) {
    if (!s_ncaps) return;
    uint32_t lba = 0;
    uint8_t file = 0, chan = 0;
    uint64_t seq = 0;
    if (!psx_mod_xa_played(&lba, &file, &chan, &seq)) return;
    if (seq == s_last_seq) {
        if (s_shown >= 0 && ++s_idle > DT_CAP_IDLE_VBL) dt_show(-1);
    } else {
        s_last_seq = seq;
        s_idle = 0;
        const int idx = dt_find(lba, chan);
        if (idx >= 0) {
            s_hold = 0;
            dt_show(idx);
            return;
        }
        if (s_hold == 0) s_hold = 1;  /* first sector past the line */
    }
    /* Count the hold in vblanks, not sectors (a channel delivers ~9 a second). */
    if (s_shown >= 0 && s_hold > 0 && ++s_hold > DT_CAP_HOLD_VBL) dt_show(-1);
}

static void dt_captions_reset(void) {
    s_shown = -1;
    psx_mod_set_caption(NULL);
    dt_caps_free();
}

static void dt_captions_activate(void) {
    char path[1024];
    dt_captions_reset();
    s_activated++;
    if (psx_mod_current_resource_path("captions", path, sizeof path))
        (void)dt_caps_load(path);
    uint64_t seq = 0;
    (void)psx_mod_xa_played(NULL, NULL, NULL, &seq);
    s_last_seq = seq;
}

/* Debug server: {"cmd":"mod_cmd","name":"dt_captions"} -> plugin state. */
static int dt_captions_cmd(const char *args, char *reply, int cap) {
    (void)args;
    uint32_t lba = 0;
    uint8_t file = 0, chan = 0;
    uint64_t seq = 0;
    const int played = psx_mod_xa_played(&lba, &file, &chan, &seq);
    snprintf(reply, (size_t)cap,
             "activated=%d captions=%d shown=%d xa_played=%d lba=%u file=%u chan=%u seq=%llu idle=%d hold=%d text=%s",
             s_activated, s_ncaps, s_shown, played, (unsigned)lba, (unsigned)file, (unsigned)chan,
             (unsigned long long)seq, s_idle, s_hold, s_shown >= 0 ? s_caps[s_shown].text : "");
    return 0;
}

/* "menu-text": the package's English replacements for the Japanese text
 * textures (tools/captions/make_text_pack.py), loaded as an HD texture pack. */
static int s_menu_text_pending;

static void dt_menu_text_activate(void) {
    s_menu_text_pending = 1;
}

/* Applied at the first guest VBlank rather than at activation: activation
 * order between packages is not defined, and the stock HD Texture Packs mod
 * (when also on) would otherwise replace this pack with its own folder. */
static void dt_menu_text_vblank(void) {
    if (!s_menu_text_pending) return;
    s_menu_text_pending = 0;
    (void)psx_mod_set_hd_texture_pack("textures", 1, 0);
}

PSX_MOD_CONSTRUCTOR(dt_register_captions_plugin) {
    (void)psx_mod_register_activation_plugin("dt.menu-text", dt_menu_text_activate);
    (void)psx_mod_register_vblank_plugin("dt.menu-text", dt_menu_text_vblank);
    (void)psx_mod_register_command("dt_captions", dt_captions_cmd);
    (void)psx_mod_register_activation_plugin(DT_CAP_PLUGIN, dt_captions_activate);
    (void)psx_mod_register_session_reset_plugin(DT_CAP_PLUGIN, dt_captions_reset);
    (void)psx_mod_register_vblank_plugin(DT_CAP_PLUGIN, dt_captions_vblank);
}
