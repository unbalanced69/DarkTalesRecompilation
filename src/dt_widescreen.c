/*
 * Dark Tales widescreen / ultrawide.
 *
 * On PSX widescreen is owned by the title's mod catalog: the runtime keeps the
 * original 4:3 view unless a trusted plugin asks for a wider one. This plugin
 * backs the "dt.enhancement.widescreen" package
 * (mods/preloaded/packages/dt.enhancement.widescreen) and selects the view the
 * player picked in the Mods page:
 *
 *   16:9, 21:9, 32:9  a fixed aspect; the window opens at that shape
 *   fit               follows the window from 4:3 up, with no upper limit
 *
 * The runtime's native-wide renderer draws the extra columns of the 3D story
 * scenes (game.toml [widescreen] gte_game_mode); logos, STR movies and the 2D
 * title/menus keep their 4:3 pillarbox. Applies from the next start.
 *
 * Fog. The story scenes lay a scrolling fog over the 3D view: two 320x240
 * semi-transparent textured quads side by side whose seam moves with the
 * scroll, so together they always cover [s-320, s+320]. That fills a 4:3
 * screen but only part of a wide one, and the uncovered side shows the scene
 * unfogged (a dark band in the darker scenes). While the view is wide, this
 * plugin splices a copy of each fog quad, shifted one pair-width (640 px)
 * outward, into the GPU linked list right after the original, just before the
 * game's libgpu kicks the list DMA (0x800291A4, its linked-list start: $a0 =
 * list head). The copies live in a plugin-owned GPU-DMA arena; the game's own
 * packets are only relinked, and it rebuilds them every frame. Inert at 4:3.
 *
 * Scene classification. gte_game_mode drops a scene to 4:3 after ~0.75 s with
 * no GTE projection, and some story moments keep showing a fogged 3D shot
 * without projecting anything new (the radio close-ups), which pillarboxed
 * them mid-scene. The fog layer is drawn only in the 3D story scenes, so a
 * world-scene predicate reports "fog drawn within the last second" as world.
 * At other moments the game stops drawing and leaves the last frame on screen
 * (no list DMA at all); a retained-scene predicate holds the wide view while
 * nothing has been drawn since the last fogged frame, and releases as soon as
 * a frame is drawn without fog.
 */
#include "cpu_state.h"
#include "mod_plugins.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define DT_WS_PACKAGE "dt.enhancement.widescreen"
#define DT_WS_FEATURE "widescreen"

/* ---- Fog tiles ----------------------------------------------------------- */
#define DT_LL_KICK      0x800291A4u  /* libgpu: start linked-list DMA at $a0 */
#define DT_FOG_W        320          /* one fog quad */
#define DT_FOG_SHIFT    640          /* one pair of quads */
#define DT_FOG_MAX      8            /* copies per list */
#define DT_FOG_SLOTS    4            /* lists in flight before a slot is reused */
#define DT_PKT_WORDS    10           /* tag + 9-word textured quad */
#define DT_LIST_MAX     65536        /* nodes walked per list, a cycle guard */

static uint32_t s_arena;             /* guest address, 0 = none */
static uint32_t s_arena_end;
static unsigned s_slot;
static uint32_t s_fog_seen, s_fog_copies;   /* debug counters */
static uint32_t s_vblanks;                  /* guest VBlanks this session */
static uint32_t s_fog_vblank;               /* VBlank of the last fog layer */
static int      s_fog_any;                  /* a fog layer was seen */
#define DT_FOG_WORLD_VBL 60                 /* fog this recent = 3D story scene */
static uint32_t s_kicks;                    /* list DMAs started (debug) */
static int      s_vbl_kicks, s_vbl_fog;     /* this VBlank: lists started / fog seen */
static int      s_hold;                     /* last drawn frame was fogged, none since */

static int dt_in_arena(uint32_t a24) {
    const uint32_t a = 0x80000000u | a24;
    return s_arena && a >= s_arena && a < s_arena_end;
}

static int16_t dt_vx(uint32_t w) { return (int16_t)(w & 0xFFFFu); }
static int16_t dt_vy(uint32_t w) { return (int16_t)(w >> 16); }

/* A 320-wide, full-height, semi-transparent textured quad: one fog tile. */
static int dt_is_fog(const uint32_t p[DT_PKT_WORDS]) {
    const uint32_t cmd = p[1] >> 24;
    if ((p[0] >> 24) != 9 || (cmd & 0xFC) != 0x2C || !(cmd & 0x02)) return 0;
    const int x0 = dt_vx(p[2]), y0 = dt_vy(p[2]);
    const int x1 = dt_vx(p[4]), y1 = dt_vy(p[4]);
    const int x2 = dt_vx(p[6]), y2 = dt_vy(p[6]);
    const int x3 = dt_vx(p[8]), y3 = dt_vy(p[8]);
    return x1 - x0 == DT_FOG_W && x3 - x2 == DT_FOG_W && x0 == x2 &&
           y0 == y1 && y2 == y3 && y2 - y0 >= 200;
}

/* Pre-hook on the list kick: splice shifted fog copies, then decline so the
 * original starts the DMA unchanged. */
static int dt_fog_list_kick(struct CPUState *cpu) {
    s_kicks++;
    s_vbl_kicks++;
    if (!s_arena || psx_mod_widescreen_x_margin() <= 0) return 0;
    const uint32_t head = cpu->gpr[4];   /* $a0: list head */
    uint32_t slot = s_arena + (s_slot++ % DT_FOG_SLOTS) * (DT_FOG_MAX * DT_PKT_WORDS * 4u);
    int made = 0;
    uint32_t node = head & 0xFFFFFFu;
    for (int guard = 0; guard < DT_LIST_MAX && node != 0xFFFFFFu; guard++) {
        const uint32_t addr = 0x80000000u | node;
        uint32_t tag = psx_mod_read_word(addr);
        if (dt_in_arena(node)) { node = tag & 0xFFFFFFu; continue; }
        /* A tag still pointing at an old copy (packet not re-added): skip the
         * stale copies so they are never drawn or chained twice. */
        uint32_t next = tag & 0xFFFFFFu;
        while (next != 0xFFFFFFu && dt_in_arena(next))
            next = psx_mod_read_word(0x80000000u | next) & 0xFFFFFFu;
        if (next != (tag & 0xFFFFFFu)) {
            tag = (tag & 0xFF000000u) | next;
            psx_mod_write_word(addr, tag);
        }
        if ((tag >> 24) == 9 && made + 2 <= DT_FOG_MAX) {
            uint32_t p[DT_PKT_WORDS];
            for (int i = 0; i < DT_PKT_WORDS; i++) p[i] = psx_mod_read_word(addr + 4u * i);
            if (dt_is_fog(p)) {
                s_fog_seen++;
                s_fog_vblank = s_vblanks;
                s_fog_any = 1;
                s_vbl_fog = 1;
                const int x0 = dt_vx(p[2]);
                for (int dir = -1; dir <= 1; dir += 2) {
                    const int nx = x0 + dir * DT_FOG_SHIFT;
                    if (nx < -1024 || nx + DT_FOG_W > 1023) continue;   /* GPU vertex range */
                    const uint32_t c = slot + (uint32_t)made * DT_PKT_WORDS * 4u;
                    uint32_t q[DT_PKT_WORDS];
                    memcpy(q, p, sizeof q);
                    for (int v = 2; v <= 8; v += 2)
                        q[v] = (q[v] & 0xFFFF0000u) | (uint16_t)(dt_vx(q[v]) + dir * DT_FOG_SHIFT);
                    q[0] = (9u << 24) | (tag & 0xFFFFFFu);
                    for (int i = 0; i < DT_PKT_WORDS; i++) psx_mod_write_word(c + 4u * i, q[i]);
                    tag = (tag & 0xFF000000u) | (c & 0xFFFFFFu);
                    psx_mod_write_word(addr, tag);
                    made++;
                    s_fog_copies++;
                }
            }
        }
        node = next;
    }
    return 0;
}

static void dt_widescreen_vblank(void) {
    s_vblanks++;
    /* A VBlank interval that drew something decides the hold: fogged scene
     * -> hold while it stays up; anything else -> normal classification. */
    if (s_vbl_kicks) s_hold = s_vbl_fog;
    s_vbl_kicks = 0;
    s_vbl_fog = 0;
}

static int dt_retained_scene(void) {
    return (s_hold && s_vbl_kicks == 0) ? PSX_MOD_SCENE_HOLD : PSX_MOD_SCENE_RELEASE;
}

static int dt_fog_world_scene(void) {
    return s_fog_any && s_vblanks - s_fog_vblank <= DT_FOG_WORLD_VBL;
}

static int dt_widescreen_cmd(const char *args, char *reply, int cap) {
    (void)args;
    snprintf(reply, (size_t)cap, "arena=0x%08X margin=%d fog_seen=%u fog_copies=%u world=%d kicks=%u vblanks=%u hold=%d",
             (unsigned)s_arena, (int)psx_mod_widescreen_x_margin(),
             (unsigned)s_fog_seen, (unsigned)s_fog_copies, dt_fog_world_scene(),
             (unsigned)s_kicks, (unsigned)s_vblanks, dt_retained_scene());
    return 0;
}

static void dt_widescreen_activate(void) {
    char aspect[16] = "";
    if (!psx_mod_option_value(DT_WS_PACKAGE, DT_WS_FEATURE, "aspect",
                              aspect, sizeof aspect) || !aspect[0])
        strcpy(aspect, "21:9");

    if (strcmp(aspect, "fit") == 0) {
        /* Open at 16:9, then follow every resize with no upper limit. */
        (void)psx_mod_set_fixed_display_aspect(16, 9);
        (void)psx_mod_set_adaptive_display_aspect(0, 0);
    } else if (strcmp(aspect, "16:9") == 0) {
        (void)psx_mod_set_fixed_display_aspect(16, 9);
    } else if (strcmp(aspect, "32:9") == 0) {
        (void)psx_mod_set_fixed_display_aspect(32, 9);
    } else {
        /* 21:9 and any unknown value; 64:27 panels are close enough for the
         * present scaling to absorb. */
        (void)psx_mod_set_fixed_display_aspect(21, 9);
    }
    s_fog_any = 0;
    s_hold = 0;
    psx_mod_set_world_scene_predicate(dt_fog_world_scene);
    psx_mod_set_retained_scene_predicate(dt_retained_scene);
    if (!s_arena) {
        const uint32_t bytes = DT_FOG_SLOTS * DT_FOG_MAX * DT_PKT_WORDS * 4u;
        s_arena = psx_mod_alloc_gpu_dma_memory(bytes, 8);
        s_arena_end = s_arena ? s_arena + bytes : 0;
    }
}

PSX_MOD_CONSTRUCTOR(dt_register_widescreen_plugin) {
    static const uint32_t kick_words[3] = { 0x3C030400u, 0x3C028006u, 0x8C424710u };
    (void)psx_mod_register_activation_plugin("dt.widescreen", dt_widescreen_activate);
    (void)psx_mod_register_function_override("dt.widescreen:fog", DT_LL_KICK,
                                             dt_fog_list_kick, kick_words, 3, 0);
    (void)psx_mod_register_vblank_plugin("dt.widescreen", dt_widescreen_vblank);
    (void)psx_mod_register_command("dt_widescreen", dt_widescreen_cmd);
}
